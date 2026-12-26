#include "search-v2/search_result.hpp"

#include "search-v2/search_context.hpp"

#include "indexer/postcodes_matcher.hpp"

#include "geometry/distance_on_sphere.hpp"

#include "base/assert.hpp"
#include "base/buffer_vector.hpp"
#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <bit>
#include <initializer_list>

namespace search::v2
{

void SearchResult::Item::SetDistanceTo(PointT const & pt)
{
  m_distance = ms::DistanceOnEarth(m_center.y, m_center.x, pt.y, pt.x);
}

bool SearchResult::Iterator::IsEnd() const
{
  bool isEnd = true;
  base::for_each_in_tuple_const(m_parent.m_results, [&](size_t i, auto const & v)
  {
    if (m_ind[i] < v.size())
      isEnd = false;
  });
  return isEnd;
}

SearchResult::Item const & SearchResult::Iterator::Next()
{
  Item const * result = nullptr;
  size_t index = 0;
  base::for_each_in_tuple_const(m_parent.m_results, [&](size_t i, auto const & v)
  {
    if (m_ind[i] < v.size() && (!result || result->Compare(v[m_ind[i]]) > 0))
    {
      result = &v[m_ind[i]];
      index = i;
    }
  });
  ASSERT(result, ());
  ++m_ind[index];
  m_type = Type(index);
  return *result;
}

namespace
{
// The states of a parse with places tell where the place is: "Springfield" is the name of "springfield illinois".
PredicateT GetPlaceNamePredicate(SearchResult::Parse const & parse)
{
  return std::find(parse.begin(), parse.end(), PredicateT::PLACE) != parse.end() ? PredicateT::PLACE
                                                                                 : PredicateT::STATE;
}

/// @param[in] named  The parse names a POI or a street, @see SearchResult::GetUnconsumedSize.
/// @return true for a word of the query which a parse may go without: a stop word, an article, a word which announces
/// the house number of the parse ("дом 2"), a street type of a name, the start of a stop word in process, a letter.
bool IsFreeWord(SearchContext const & ctx, SearchResult::Parse const & parse, size_t i, bool named)
{
  auto const & tokenizer = ctx.m_tokenizer;
  auto const & settings = ctx.m_settings;
  auto const & token = tokenizer.GetToken(i);
  bool const houseWord = i + 1 < parse.size() && parse[i + 1] == PredicateT::HOUSE && settings.IsHouseWord(token);
  if (i > 0 && parse[i - 1] == PredicateT::HOUSE && tokenizer.IsHouseLetter(i))
    return false;
  return settings.IsStopWord(token) || settings.IsArticle(token) || houseWord || (named && IsStreetSynonym(token)) ||
         (tokenizer.IsPrefix(i) && settings.IsStopWordPrefix(token)) ||
         (token.size() == 1 && (token[0] < '0' || token[0] > '9'));
}
}  // namespace

SearchResult::Roles SearchResult::GetRoles(Parse const & parse, Type type)
{
  Roles roles;
  auto const name = GetNameTokens(parse, type);
  for (size_t i = 0; i < parse.size(); ++i)
  {
    if ((name >> i & 1) != 0)
    {
      ++roles.m_name;
      continue;
    }
    switch (parse[i])
    {
    case PredicateT::CATEGORY: ++roles.m_category; break;
    case PredicateT::PLACE:
    case PredicateT::STATE: ++roles.m_place; break;
    case PredicateT::STREET: ++roles.m_street; break;
    case PredicateT::HOUSE: ++roles.m_house; break;
    case PredicateT::POSTCODE: ++roles.m_postcode; break;
    default: break;
    }
  }
  // A token which the parse leaves out breaks a run. The places of the result, a place and its state, in a row are
  // one run: "springfield il". The name of the result is a run of its own, also the one of a place, whose reading
  // tells its places as states: "мир минск" of the neighbourhood "Мир" of Minsk is a name and a place, like the one
  // of the cinema "Мир" there.
  auto const kind = [&parse, name](size_t i)
  {
    int constexpr kName = -1;
    return (name >> i & 1) != 0 ? kName
                                : static_cast<int>(parse[i] == PredicateT::PLACE ? PredicateT::STATE : parse[i]);
  };
  size_t run = 0;
  for (size_t i = 0; i <= parse.size(); ++i)
  {
    if (i < parse.size() && parse[i] != PredicateT::COUNT && run > 0 && kind(i) == kind(i - 1))
    {
      ++run;
      continue;
    }
    roles.m_runs += static_cast<uint8_t>(run * run);
    run = i < parse.size() && parse[i] != PredicateT::COUNT ? 1 : 0;
  }
  // A house number next to its street, also with the left out words between them: "ленина дом 5" is "ленина 5".
  auto const isStreet = [&parse](size_t i, bool after)
  {
    if (after)
    {
      for (size_t j = i + 1; j < parse.size(); ++j)
        if (parse[j] != PredicateT::COUNT)
          return parse[j] == PredicateT::STREET;
    }
    else
    {
      for (size_t j = i; j-- > 0;)
        if (parse[j] != PredicateT::COUNT)
          return parse[j] == PredicateT::STREET;
    }
    return false;
  };
  for (size_t i = 0; i < parse.size(); ++i)
    if (parse[i] == PredicateT::HOUSE && (isStreet(i, false) || isStreet(i, true)))
      roles.m_houseByStreet = true;
  return roles;
}

uint32_t SearchResult::GetNameTokens(Parse const & parse, Type type)
{
  auto const place = GetPlaceNamePredicate(parse);
  uint32_t mask = 0;
  for (size_t i = 0; i < parse.size(); ++i)
  {
    bool name = false;
    switch (type)
    {
    case Type::POI: name = parse[i] == PredicateT::POI; break;
    case Type::STREET: name = parse[i] == PredicateT::STREET; break;
    case Type::PLACE: name = parse[i] == place; break;
    }
    if (name)
      mask |= uint32_t{1} << i;
  }
  return mask;
}

SearchResult::Parse SearchResult::GetPlaceReading(SearchContext const & ctx, CommonID id, Parse parse)
{
  Tokenizer::TokensMask run = 0;
  for (size_t i = 0; i < parse.size(); ++i)
    if (parse[i] == PredicateT::PLACE)
      run |= Tokenizer::TokensMask{1} << i;
  if (std::popcount(run) < 2)
    return parse;

  // The tokens which a name of the place has, with typos like the match of the place.
  Tokenizer::TokensMask named = 0;
  ctx.ForEachName(Type::PLACE, id, [&](std::string const & name, SearchContext::NameKind)
  {
    Tokens const tokens(ctx.m_settings, name);
    for (size_t i = 0; i < parse.size(); ++i)
    {
      auto const token = Tokenizer::TokensMask{1} << i;
      if ((run & token) != 0 && (named & token) == 0 &&
          ctx.m_tokenizer.GetMatchedCount(tokens, ctx.GetDFACache(), token) != 0)
        named |= token;
    }
  });
  if (named == 0 || named == run)
    return parse;
  for (size_t i = 0; i < parse.size(); ++i)
    if ((run >> i & 1) != 0 && (named >> i & 1) == 0)
      parse[i] = PredicateT::STATE;
  return parse;
}

uint8_t SearchResult::GetNameCategoryTokens(Parse const & parse, Type type, uint32_t categoryTokens)
{
  auto const name = GetNameTokens(parse, type);
  return name != 0 && (name & ~categoryTokens) == 0 ? static_cast<uint8_t>(std::popcount(name)) : 0;
}

bool SearchResult::IsComplete(Item const & item) const
{
  auto const & parse = GetParse(item);
  return !item.m_matchErrors.IsHouseNeighbour() &&
         std::find(parse.begin(), parse.end(), PredicateT::COUNT) == parse.end();
}

SearchResult::NamePart SearchResult::GetNamePart(SearchContext const & ctx, Type type, std::string const & name,
                                                 uint32_t mask)
{
  return GetNamePart(ctx, type, name, Tokens(ctx.m_settings, name), mask);
}

SearchResult::NamePart SearchResult::GetNamePart(SearchContext const & ctx, Type type, std::string const & name,
                                                 Tokens const & tokens, uint32_t mask)
{
  // The tokens of a name have no stop words, like the query: "gässle" has the whole "Im Gässle". A street type of a
  // street goes with the name.
  size_t words = tokens.GetCount();
  if (type == Type::STREET)
    for (size_t i = 0; i < tokens.GetCount(); ++i)
      words -= ctx.m_settings.IsStreetType(tokens.GetToken(i)) ? 1 : 0;
  if (words == 0)
    return {};
  auto const & query = ctx.m_tokenizer;
  // The words which follow the word in process are still to come: "alpha" of "Alpha Beta" while it is typed, "heide
  // park" of "Heide Park Resort".
  auto const last = query.GetCount() - 1;
  if (query.IsPrefix(last) && (mask >> last & 1) != 0 && query.GetNameStart(name, mask) != NameStart::No)
    return {words, words};
  return {std::min(words, query.GetMatchedCount(tokens, ctx.GetDFACache(), mask)), words};
}

size_t SearchResult::GetUnconsumedSize(SearchContext const & ctx, Parse const & parse)
{
  auto const & tokenizer = ctx.m_tokenizer;
  // A street type goes with the name of a POI or a street: "avenida santa fe street" is the bus stop "Avenida Santa
  // Fe". A place has none: "canarsie lane brooklyn" is no neighbourhood Canarsie, and a category with a street type
  // is not complete.
  bool const named = base::AnyOf(parse, [](PredicateT p) { return p == PredicateT::POI || p == PredicateT::STREET; });

  size_t size = tokenizer.GetCutTokensSize();
  for (size_t i = 0; i < parse.size(); ++i)
    if (parse[i] == PredicateT::COUNT && !IsFreeWord(ctx, parse, i, named))
      size += tokenizer.GetToken(i).size();
  return size;
}

bool SearchResult::IsWithoutPostcode(SearchContext const & ctx, Parse const & parse, uint32_t cutTokens)
{
  // The shortest postcode. A shorter one in process is a house number for now: "37" of "10 линия 37".
  size_t constexpr kMinPostcodeSize = 3;

  auto const & tokenizer = ctx.m_tokenizer;
  auto const & cut = tokenizer.GetCutTokens();
  bool const named = base::AnyOf(parse, [](PredicateT p) { return p == PredicateT::POI || p == PredicateT::STREET; });

  // The left out words in a row, "1012 LG": every such row is a postcode.
  std::string row;
  bool isPrefix = false;
  bool found = false;
  for (size_t i = 0; i <= parse.size() + cut.size(); ++i)
  {
    strings::UniString const * word = nullptr;
    if (i < parse.size())
    {
      if (parse[i] == PredicateT::COUNT && !IsFreeWord(ctx, parse, i, named))
        word = &tokenizer.GetToken(i);
    }
    else if (size_t const k = i - parse.size(); k < cut.size() && (cutTokens >> k & 1) == 0)
    {
      word = &cut[k];
    }

    if (word)
    {
      // The letters before a number may be the state: "VA" of "VA 20190".
      if (row.empty() && base::AllOf(*word, [](strings::UniChar c) { return !strings::IsASCIIDigit(c); }))
        return false;
      if (!row.empty())
        row += ' ';
      row += strings::ToUtf8(*word);
      isPrefix = i < parse.size() ? tokenizer.IsPrefix(i) : tokenizer.IsCutPrefix(i - parse.size());
    }
    else if (!row.empty())
    {
      if ((i < parse.size() && parse[i] == PredicateT::HOUSE) || row.size() < kMinPostcodeSize ||
          !LooksLikePostcode(row, isPrefix))
      {
        return false;
      }
      row.clear();
      found = true;
    }
  }
  return found;
}

void SearchResult::Clear()
{
  m_isTerminated = false;
  m_parses.clear();
  base::for_each_in_tuple(m_results, [](size_t, auto & v) { v.clear(); });
}

double SearchResult::PreResult::GetCutScore() const
{
  return GetBest().m_preScore + RankingSignals::GetFullNameScore(m_fullName.value_or(FullName::No));
}

void SearchResult::PreResult::Merge(PreResult const & rhs)
{
  ASSERT_EQUAL(m_id, rhs.m_id, ());
  // A total order: the kept readings and the best of them do not depend on the order of the merges, which an
  // unstable sort of the candidates of one id gives, @see PreResultAggregator::Unique.
  auto const better = [](Match const & a, Match const & b)
  { return a.m_preScore != b.m_preScore ? a.m_preScore > b.m_preScore : a.m_parse < b.m_parse; };
  auto const best = GetBest().m_parse;
  // A reading which the candidate had not.
  bool added = false;
  for (uint8_t i = 0; i < rhs.m_matchesCount; ++i)
  {
    auto const & match = rhs.m_matches[i];
    auto const end = m_matches.begin() + m_matchesCount;
    auto it = std::find_if(m_matches.begin(), end, [&match](Match const & m) { return m.m_parse == match.m_parse; });
    bool const isNew = it == end;
    if (isNew && m_matchesCount < kMaxMatches)
      ++m_matchesCount;
    else if (isNew)
      it = end - 1;
    // The same reading of another sample keeps its best errors, and a new one takes the place of a worse one.
    if (it == end || better(match, *it))
    {
      *it = match;
      added = added || isNew;
    }
    std::sort(m_matches.begin(), m_matches.begin() + m_matchesCount, better);
  }
  if (GetBest().m_parse != best)
    m_cellDistance = rhs.m_cellDistance;
  // The full name is of the readings: another one may name the candidate, so the cut asks again.
  if (added)
    m_fullName.reset();
  else if (!m_fullName)
    m_fullName = rhs.m_fullName;
}

bool SearchResult::PreResult::Compare(PreResult const & rhs) const
{
  auto const score = GetCutScore();
  auto const rhsScore = rhs.GetCutScore();
  if (score != rhsScore)
    return score > rhsScore;
  if (m_cellDistance != rhs.m_cellDistance)
    return m_cellDistance < rhs.m_cellDistance;
  // A total order: an unstable sort of equal candidates decides which of them the cut keeps, and it differs between
  // the standard libraries.
  return m_id < rhs.m_id;
}

int SearchResult::Item::Compare(Item const & rhs) const
{
  if (m_relevance != rhs.m_relevance)
    return (m_relevance > rhs.m_relevance) ? -1 : 1;
  // The results of an equal rank keep one order on every platform.
  if (m_distance != rhs.m_distance)
    return (m_distance < rhs.m_distance) ? -1 : 1;
  if (m_id != rhs.m_id)
    return (m_id < rhs.m_id) ? -1 : 1;
  return 0;
}

namespace
{

/// The name tokens of the query in a parse of a result: they name it in full when they are a whole name, in its order.
struct NameTokens
{
  NameTokens(SearchContext const & ctx, Type type, SearchResult::Parse const & nameParse)
    : m_ctx(ctx)
    , m_mask(SearchResult::GetNameTokens(nameParse, type))
    , m_count(std::popcount(m_mask))
  {
    // The whole query but an optional letter which the parse leaves out, @see Tokenizer::IsOptional.
    for (size_t i = 0; i < nameParse.size(); ++i)
      if (nameParse[i] == PredicateT::COUNT && ctx.m_tokenizer.IsOptional(i))
        ++m_leftOut;
  }

  /// @return true if the name tokens are the whole query, @see FullName::OfQuery.
  bool IsQuery() const { return m_count > 0 && m_count + m_leftOut == m_ctx.m_tokenizer.GetCount(); }

  /// @param[in] name  The tokens of a name of the result.
  SearchResult::FullName GetFullName(Tokens const & name) const
  {
    using FullName = SearchResult::FullName;
    if (m_count == 0 || name.GetCount() != m_count ||
        !m_ctx.m_tokenizer.MatchesInOrder(name, m_ctx.GetDFACache(), m_mask))
      return FullName::No;
    return IsQuery() ? FullName::OfQuery : FullName::OfParse;
  }

  /// @param[in] name    The tokens of a name of the result, @see RankingSignals::m_queryInName.
  /// @param[in] places  The place tokens of the parse which name places of the result in full, @see OwnPlaces: the
  /// words of the run with the name tokens.
  QueryInName GetQueryInName(Tokens const & name, Tokenizer::TokensMask places = 0) const
  {
    ASSERT_EQUAL(m_mask & places, 0, ());
    size_t const count = m_count + std::popcount(places);
    if (m_count == 0 || count + m_leftOut != m_ctx.m_tokenizer.GetCount() || name.GetCount() <= count ||
        !m_ctx.m_tokenizer.MatchesRun(name, m_ctx.GetDFACache(), m_mask | places))
    {
      return QueryInName::No;
    }
    return count > 1 ? QueryInName::Run : QueryInName::Word;
  }

  SearchContext const & m_ctx;
  uint32_t const m_mask;
  size_t const m_count;
  size_t m_leftOut = 0;
};

/// The places of a result which the query names in full: their tokens, and the most of their ranks.
struct OwnPlaces
{
  Tokenizer::TokensMask m_tokens = 0;
  uint8_t m_population = 0;
  uint8_t m_popularity = 0;
  /// The tokens which name the nearest place of the result: the first one of its address.
  Tokenizer::TokensMask m_nearest = 0;
};

/// @return The place tokens of the parse which name places of the result in full, each place by all the words of a
/// name of it: "szank beke" is "Béke utca" of Szank, "block 10 bayan" names the block "Block 10" and the area "Bayan".
/// A place which they name in part tells nothing: "province" is no province. The size of the named places goes to the
/// result: the airports of Istanbul.
OwnPlaces GetOwnPlaceTokens(SearchContext const & ctx, Type type, SearchResult::CommonID id,
                            SearchResult::Parse const & nameParse)
{
  auto const & query = ctx.m_tokenizer;
  auto const name = SearchResult::GetNameTokens(nameParse, type);
  Tokenizer::TokensMask places = 0;
  for (size_t i = 0; i < nameParse.size(); ++i)
    if ((nameParse[i] == PredicateT::PLACE || nameParse[i] == PredicateT::STATE) && (name >> i & 1) == 0)
      places |= Tokenizer::TokensMask{1} << i;
  OwnPlaces res;
  if (places == 0)
    return res;

  // The places which hold the result: its holders by the links, and the ones which the query names without the links
  // of the map to them, the states and the borrowed places of World.
  struct Holder
  {
    std::vector<std::string> m_names;
    uint32_t m_rank;
    uint8_t m_popularity;
    bool m_nearest = false;
  };
  buffer_vector<Holder, 8> holders;
  // The holders by the links go from the nearest one.
  auto const linked = ctx.GetHolderPlaces(type, id);
  for (size_t i = 0; i < linked.size(); ++i)
  {
    auto const place = linked[i];
    // A holder which no place token names has no name to read: New York with hundreds of them.
    if (!ctx.MayNamePlace(places, place))
      continue;
    holders.push_back({{}, ctx.GetRank(Type::PLACE, place), ctx.GetPopularity(Type::PLACE, place), i == 0});
    auto & holder = holders.back();
    ctx.ForEachName(Type::PLACE, place, [&holder](std::string const & placeName, SearchContext::NameKind kind)
    {
      if (kind != SearchContext::NameKind::Old)
        holder.m_names.push_back(placeName);
    }, false /* aliases */);
  }
  ctx.ForEachQueryPlace(type, id, [&holders](std::vector<std::string> const & names, uint32_t rank, uint8_t popularity)
  { holders.push_back({names, rank, popularity}); });

  for (auto const & holder : holders)
  {
    bool full = false;
    Tokenizer::TokensMask covered = 0;
    for (auto const & placeName : holder.m_names)
    {
      Tokens const tokens(ctx.m_settings, placeName);
      // Like the place sets of the tokens find the place: a typo of its name names it too, and the typo is an error
      // of the match. "Instanbul airport" is the airports of Istanbul.
      auto const naming = query.GetNamingTokens(tokens, ctx.GetDFACache(), places);
      if (naming == 0)
        continue;
      covered |= naming;
      full = true;
    }
    if (!full)
      continue;
    res.m_tokens |= covered;
    res.m_population = std::max(res.m_population, static_cast<uint8_t>(std::min<uint32_t>(holder.m_rank, 255)));
    res.m_popularity = std::max(res.m_popularity, holder.m_popularity);
    if (holder.m_nearest)
      res.m_nearest = covered;
  }
  return res;
}

/// @return The words of a name but its street types, empty when it has no street type or no other word but numbers:
/// "Avenida Santa Fe" is "santa fe", while a number goes with its type, "14 Street" and "Street 14" are two streets of
/// Kuwait, and so does an ordinal, "34th Avenue" and "34th Street" of New York, @see MoveStreetTypes.
std::string GetWithoutStreetTypes(SettingsHandle const & settings, Tokens const & tokens)
{
  auto const isNumber = [&settings](strings::UniString const & token)
  {
    return strings::IsASCIINumeric(token) ||
           (token.size() > 2 && settings.IsOrdinal(strings::UniString(token.begin(), token.end() - 2), token));
  };
  std::string res;
  size_t words = 0;
  bool named = false;
  for (size_t i = 0; i < tokens.GetCount(); ++i)
  {
    auto const & token = tokens.GetToken(i);
    if (!settings.IsStreetType(token))
    {
      res += strings::ToUtf8(token) + ' ';
      ++words;
      named = named || !isNumber(token);
    }
  }
  return named && words < tokens.GetCount() ? res : std::string();
}

/// @return true if the query names a street with its street type: a name token of the parse is a street type, or a
/// token which the parse leaves out is. "улица ленина 5" is not the house of "проспект Ленина", "rue de vaugirard 36"
/// not the one of "Boulevard de Vaugirard".
bool HasStreetType(SearchContext const & ctx, Tokenizer::TokensMask nameMask, SearchResult::Parse const & nameParse)
{
  for (size_t i = 0; i < ctx.m_tokenizer.GetCount(); ++i)
  {
    bool const nameOrLeftOut = (nameMask >> i & 1) != 0 || (i < nameParse.size() && nameParse[i] == PredicateT::COUNT);
    if (nameOrLeftOut && ctx.m_settings.IsStreetType(ctx.m_tokenizer.GetToken(i)))
      return true;
  }
  return false;
}

/// @return The name of a street with its street types at the other end, empty when it has them in the middle or
/// has no other words: a language puts the type before or after the name, "улица Центральная" is "Центральная улица".
std::string MoveStreetTypes(SettingsHandle const & settings, Tokens const & tokens)
{
  size_t const count = tokens.GetCount();
  size_t front = 0;
  while (front < count && settings.IsStreetType(tokens.GetToken(front)))
    ++front;
  size_t back = 0;
  while (back < count - front && settings.IsStreetType(tokens.GetToken(count - 1 - back)))
    ++back;
  if (front == count || (front == 0) == (back == 0))
    return {};
  // A number goes with its type in its order: "14 Street" and "Street 14" are two streets of Kuwait.
  for (size_t i = front; i < count - back; ++i)
    if (strings::IsASCIINumeric(tokens.GetToken(i)))
      return {};
  // The types of the start go to the end, the ones of the end to the start.
  size_t const types = front + back;
  std::string res;
  auto const add = [&](size_t i) { res += strings::ToUtf8(tokens.GetToken(i)) + ' '; };
  if (front > 0)
  {
    for (size_t i = front; i < count; ++i)
      add(i);
    for (size_t i = 0; i < front; ++i)
      add(i);
  }
  else
  {
    for (size_t i = count - types; i < count; ++i)
      add(i);
    for (size_t i = 0; i < count - types; ++i)
      add(i);
  }
  return res;
}

/// @return The category tokens of the query which the reading takes for the name with another word of it, not an
/// article or a stop word: "hotel" of "hotel malher" is a word of "Grand Hôtel Malher", while "hotel" alone is in the
/// name of every "Hotel ..." and "crémerie" of "la crémerie" is no matched word of the restaurant "La Crèmerie", so
/// the dairies go first. Such a reading is a name all the same, not one of category words, @see
/// SearchResult::GetNameCategoryTokens.
Tokenizer::TokensMask GetCategoryWordsOfName(SearchContext const & ctx, Type type, Tokenizer::TokensMask name)
{
  auto const category = ctx.GetCategoryTokens(type);
  for (size_t i = 0; i < ctx.m_tokenizer.GetCount(); ++i)
  {
    auto const & token = ctx.m_tokenizer.GetToken(i);
    if ((name >> i & 1) != 0 && (category >> i & 1) == 0 && !ctx.m_settings.IsStopWord(token) &&
        !ctx.m_settings.IsArticle(token))
    {
      return category & name;
    }
  }
  return 0;
}

struct NameMatch
{
  size_t m_matched = 0;
  SearchResult::FullName m_fullName = SearchResult::FullName::No;
  NameStart m_nameStart = NameStart::No;
  // The place tokens which name places of the feature in full, and their size, @see GetOwnPlaceTokens: all of them,
  // and the ones of its nearest place, the first one of its address.
  uint8_t m_placeFull = 0;
  uint8_t m_placePopulation = 0;
  uint8_t m_placePopularity = 0;
  uint8_t m_placeNearest = 0;
  // The part of the name of the feature which the query has, @see RankingSignals::Part.
  RankingSignals::Part m_namePart;
  // The query tokens which the words of the names (but the old ones) and of the address match without typos, @see
  // IsQueryInResult.
  Tokenizer::WordsTokens m_words;
  QueryInName m_queryInName = QueryInName::No;
  // The name of the full name or of the start of a name is an alt name, @see RankingSignals::m_altName.
  bool m_altName = false;
  // A name of another language than the ones of the user names the feature more than its other names do, @see
  // RankingSignals::m_foreignName.
  bool m_foreignName = false;
  // The full name or the start of a name is the name of a street without its street type, @see
  // RankingSignals::m_nameWithoutType.
  bool m_nameWithoutType = false;
};

/// Sets the signals of a name match: of the names of the result and of its places.
void SetNameMatchSignals(NameMatch const & m, RankingSignals & s)
{
  s.m_matchedTokens = static_cast<uint8_t>(m.m_matched);
  s.m_fullName = m.m_fullName;
  s.m_nameStart = m.m_nameStart;
  s.m_placeFull = m.m_placeFull;
  s.m_placePopulation = m.m_placePopulation;
  s.m_placePopularity = m.m_placePopularity;
  s.m_namePart = m.m_namePart;
  s.m_queryInName = m.m_queryInName;
  s.m_altName = m.m_altName;
  s.m_foreignName = m.m_foreignName;
  s.m_nameWithoutType = m.m_nameWithoutType;
}

/// @param[in] nameParse  The parse of the result: its name tokens are the query of the full-name signal.
/// @param[in] address    The house number and the street of a POI: their tokens match with a name.
/// @param[in] exact      The query tokens which match without errors only.
/// @return Best matched tokens count across all names of the feature + whether
/// the name tokens of the query cover some name completely, and how their words begin a name. The
/// full-name signal must be TYPE-AGNOSTIC: a bar named "Willow" must not outrank the hamlet Willow.
NameMatch GetBestNameMatch(SearchContext const & ctx, Type type, SearchResult::CommonID id,
                           SearchResult::Parse const & nameParse,
                           std::initializer_list<std::string const *> address = {}, Tokenizer::TokensMask exact = 0)
{
  NameTokens const nameTokens(ctx, type, nameParse);
  auto const places = GetOwnPlaceTokens(ctx, type, id, nameParse);
  // The whole category words of the query in a name tell its kind and match no token, @see
  // SearchContext::GetCategoryTokens. The ones which the reading takes for the name with another word are words of
  // the name, which has them without errors: "poste" of "poste reuilly" is no typo of "Porte de Reuilly".
  auto const categoryWords = GetCategoryWordsOfName(ctx, type, nameTokens.m_mask);
  auto const categoryTokens = ctx.GetCategoryTokens(type) & ~categoryWords;
  exact |= categoryWords;
  // A street goes without its street type when the query has none: "santa fe" names "Avenida Santa Fe".
  bool const typeless =
      type == Type::STREET && nameTokens.m_count > 0 && !HasStreetType(ctx, nameTokens.m_mask, nameParse);

  // Take the best matched count across all name variants - the result could be
  // matched via a different language than the display name.
  NameMatch res;
  // The names of the feature name it, and so do its alt names, which are the names of today too: "Notre-Dame de Paris"
  // of the cathedral "Cathédrale Notre-Dame de Paris". An old name matches the query only: "$1 Pizza" with the old
  // name "Subway" is no Subway.
  NameMatch alt;
  // A name of another language than the ones of the user is a name too: the names are matched in every language.
  // Its match waits for the words of the other names, @see below.
  struct ForeignName
  {
    std::vector<Tokenizer::TString> m_words;
    NameMatch m_match;
  };
  std::vector<ForeignName> foreignNames;
  std::vector<Tokenizer::TString> ownWords;
  // The part of a name which the name tokens have: of the names but the old ones, the one which the query has the
  // biggest share of, @see SearchResult::GetNamePart.
  SearchResult::NamePart namePart;
  ctx.ForEachName(type, id, [&](std::string const & name, SearchContext::NameKind kind)
  {
    Tokens tokens(ctx.m_settings, name);
    ForeignName * foreignName = kind == SearchContext::NameKind::Foreign ? &foreignNames.emplace_back() : nullptr;
    if (kind != SearchContext::NameKind::Old)
    {
      // The run of the query in the name, also with the tokens which the parse takes for the places of the result:
      // the query has these words of the name too.
      auto const queryInName = nameTokens.GetQueryInName(tokens, places.m_tokens);
      if (nameTokens.m_count > 0)
      {
        auto const mask = queryInName != QueryInName::No ? nameTokens.m_mask | places.m_tokens : nameTokens.m_mask;
        auto const part = SearchResult::GetNamePart(ctx, type, name, tokens, mask);
        if (namePart.m_words == 0 || part.IsBetter(namePart))
          namePart = part;
      }

      auto & words = foreignName ? foreignName->m_words : ownWords;
      for (size_t i = 0; i < tokens.GetCount(); ++i)
        words.push_back(tokens.GetToken(i));

      auto & m = kind == SearchContext::NameKind::Alt ? alt : foreignName ? foreignName->m_match : res;
      m.m_fullName = std::max(m.m_fullName, nameTokens.GetFullName(tokens));
      m.m_nameStart = std::max(m.m_nameStart, ctx.m_tokenizer.GetNameStart(name, nameTokens.m_mask));
      m.m_queryInName = std::max(m.m_queryInName, queryInName);
      if (type == Type::STREET)
      {
        if (auto const moved = MoveStreetTypes(ctx.m_settings, tokens); !moved.empty())
        {
          Tokens const movedTokens(ctx.m_settings, moved);
          m.m_fullName = std::max(m.m_fullName, nameTokens.GetFullName(movedTokens));
          m.m_nameStart = std::max(m.m_nameStart, ctx.m_tokenizer.GetNameStart(moved, nameTokens.m_mask));
        }
        if (auto const stripped = typeless ? GetWithoutStreetTypes(ctx.m_settings, tokens) : std::string();
            !stripped.empty())
        {
          auto const fullName = nameTokens.GetFullName(Tokens(ctx.m_settings, stripped));
          auto const nameStart = ctx.m_tokenizer.GetNameStart(stripped, nameTokens.m_mask);
          if (std::pair(fullName, nameStart) > std::pair(m.m_fullName, m.m_nameStart))
          {
            m.m_fullName = std::max(m.m_fullName, fullName);
            m.m_nameStart = std::max(m.m_nameStart, nameStart);
            m.m_nameWithoutType = true;
          }
        }
      }
    }

    for (auto const * part : address)
      tokens.Append(ctx.m_settings, *part);
    if (kind != SearchContext::NameKind::Old)
      ctx.m_tokenizer.AddExactWords(tokens, ctx.GetDFACache(), Tokenizer::kAllTokens, res.m_words);
    auto & matched = foreignName ? foreignName->m_match.m_matched : res.m_matched;
    matched = std::max(matched, ctx.m_tokenizer.GetMatchedCount(tokens, ctx.GetDFACache(), ~categoryTokens, exact));
  });
  // The default name of a place of several languages joins its local names, "Piran / Pirano", "Bolzano - Bozen": a
  // name whose words are all words of the names and the alt names of the feature is one of them, not a foreign one.
  NameMatch foreign;
  for (auto const & name : foreignNames)
  {
    bool const local = !name.m_words.empty() &&
                       base::AllOf(name.m_words, [&](auto const & word) { return base::IsExist(ownWords, word); });
    auto & m = local ? res : foreign;
    m.m_matched = std::max(m.m_matched, name.m_match.m_matched);
    if (std::pair(name.m_match.m_fullName, name.m_match.m_nameStart) > std::pair(m.m_fullName, m.m_nameStart))
      m.m_nameWithoutType = name.m_match.m_nameWithoutType;
    m.m_fullName = std::max(m.m_fullName, name.m_match.m_fullName);
    m.m_nameStart = std::max(m.m_nameStart, name.m_match.m_nameStart);
    m.m_queryInName = std::max(m.m_queryInName, name.m_match.m_queryInName);
  }
  // An alt name which names the feature more than its names do goes with a gap of its own.
  if (std::pair(alt.m_fullName, alt.m_nameStart) > std::pair(res.m_fullName, res.m_nameStart))
  {
    res.m_fullName = alt.m_fullName;
    res.m_nameStart = alt.m_nameStart;
    res.m_altName = true;
    res.m_nameWithoutType = alt.m_nameWithoutType;
  }
  res.m_queryInName = std::max(res.m_queryInName, alt.m_queryInName);
  // So does a foreign name, which tells that the user hardly means the feature: the query is "ut", and only the
  // Indonesian name "Korea Utara" of North Korea has it. It counts when it gives the signals more than the other
  // names do: "Sucre" has many longer names, and its own one is the whole query.
  using FullName = SearchResult::FullName;
  res.m_foreignName = foreign.m_matched > res.m_matched ||
                      (foreign.m_fullName != FullName::No && res.m_fullName == FullName::No) ||
                      (foreign.m_nameStart != NameStart::No && res.m_nameStart == NameStart::No) ||
                      (foreign.m_queryInName > res.m_queryInName && res.m_fullName != FullName::OfQuery);
  res.m_matched = std::max(res.m_matched, foreign.m_matched);
  if (std::pair(foreign.m_fullName, foreign.m_nameStart) > std::pair(res.m_fullName, res.m_nameStart))
    res.m_nameWithoutType = foreign.m_nameWithoutType;
  res.m_fullName = std::max(res.m_fullName, foreign.m_fullName);
  res.m_nameStart = std::max(res.m_nameStart, foreign.m_nameStart);
  res.m_queryInName = std::max(res.m_queryInName, foreign.m_queryInName);
  res.m_placeFull = static_cast<uint8_t>(std::popcount(places.m_tokens));
  res.m_placePopulation = places.m_population;
  res.m_placePopularity = places.m_popularity;
  res.m_placeNearest = static_cast<uint8_t>(std::popcount(places.m_nearest));
  if (nameTokens.m_count > 0)
    res.m_namePart.Add(namePart.m_matched, namePart.m_words);
  return res;
}

/// @return true if the street tokens of the parse name the street in full when its name goes without its street
/// types: "ленина 5" is the house of "улица Ленина". A query with a street type names the street with it, also when
/// the parse leaves the type out: "улица ленина 5" is not the house of "проспект Ленина", "rue de vaugirard 36" not the
/// one of "Boulevard de Vaugirard".
bool IsStreetNamedWithoutType(SearchContext const & ctx, StreetID id, SearchResult::Parse const & nameParse)
{
  NameTokens const nameTokens(ctx, Type::STREET, nameParse);
  if (nameTokens.m_count == 0 || HasStreetType(ctx, nameTokens.m_mask, nameParse))
    return false;

  bool res = false;
  ctx.ForEachName(Type::STREET, id, [&](std::string const & name, SearchContext::NameKind kind)
  {
    if (res || kind == SearchContext::NameKind::Old)
      return;
    auto const stripped = GetWithoutStreetTypes(ctx.m_settings, Tokens(ctx.m_settings, name));
    res = !stripped.empty() && nameTokens.GetFullName(Tokens(ctx.m_settings, stripped)) != SearchResult::FullName::No;
  }, false /* aliases */);
  return res;
}

/// @param[in] found   The query tokens which the words of the names and of the address of the result match, @see
/// NameMatch::m_words.
/// @param[in] street  The street of a POI: all its names are words of the result, not the default one only.
/// @return true if the words of the result have every word of the query without typos, like the string of the result
/// which the user sees has them: its names, its address, the names of the places which hold it, @see
/// RankingSignals::m_queryInResult. The category tokens and the postcode tokens of the parse are the kind and the
/// postcode of the result, and a word which a parse may go without needs no word. "belgrano 800 moreno" is the
/// house 800 of "General Manuel Belgrano" in Moreno, not the one of "Avenida Belgrano" in Avellaneda, whose
/// neighbourhood "Barrio Mariano Moreno" around it holds its street by the geometry only.
bool IsQueryInResult(SearchContext const & ctx, Type type, SearchResult::CommonID id, SearchResult::Parse const & parse,
                     Tokenizer::WordsTokens found, StreetID street = kInvalidStreetID)
{
  // A street type of the query is a word of the result too: "29 avenue romain rolland" is not the house of "Rue
  // Romain Rolland".
  Tokenizer::TokensMask words = 0;
  for (size_t i = 0; i < parse.size(); ++i)
  {
    if (parse[i] != PredicateT::CATEGORY && parse[i] != PredicateT::POSTCODE &&
        !IsFreeWord(ctx, parse, i, false /* named */))
    {
      words |= Tokenizer::TokensMask{1} << i;
    }
  }
  auto const & query = ctx.m_tokenizer;
  if (Tokenizer::HasOwnWords(found, words))
    return true;
  // The names of the result are read already: the other words are read for the tokens which they do not have, or
  // for all of them when a token wants another word of its own.
  Tokenizer::TokensMask covered = 0;
  for (auto const word : found)
    covered |= word;
  auto const rest = (words & ~covered) != 0 ? words & ~covered : words;
  auto const take = [&](std::string const & name)
  { query.AddExactWords(Tokens(ctx.m_settings, name), ctx.GetDFACache(), words, found); };
  auto const takeName = [&](std::string const & name, SearchContext::NameKind kind)
  {
    if (kind != SearchContext::NameKind::Old)
      take(name);
  };
  // "street 18 12" names the house 12 of the street "شارع 18" by its English name.
  if (street != kInvalidStreetID)
  {
    ctx.ForEachName(Type::STREET, street, takeName);
    if (Tokenizer::HasOwnWords(found, words))
      return true;
  }
  // The places which hold the result, the ones which a word of the query may name.
  for (auto const place : ctx.GetHolderPlaces(type, id))
    if (ctx.MayNamePlace(rest, place))
      ctx.ForEachName(Type::PLACE, place, takeName, false /* aliases */);
  if (Tokenizer::HasOwnWords(found, words))
    return true;
  ctx.ForEachQueryPlace(type, id, [&](std::vector<std::string> const & names, uint32_t, uint8_t)
  {
    for (auto const & name : names)
      take(name);
  });
  return Tokenizer::HasOwnWords(found, words);
}

}  // namespace

bool SearchResult::HasRepeatedNameTokens(SearchContext const & ctx, Parse const & parse, Type type)
{
  auto const mask = GetNameTokens(parse, type);
  auto const & tokenizer = ctx.m_tokenizer;
  for (size_t i = 0; i < parse.size(); ++i)
    for (size_t j = i + 1; j < parse.size(); ++j)
      if ((mask >> i & 1) != 0 && (mask >> j & 1) != 0 && tokenizer.GetToken(i) == tokenizer.GetToken(j))
        return true;
  return false;
}

bool SearchResult::HasNameTokens(SearchContext const & ctx, Type type, CommonID id, Parse const & nameParse)
{
  NameTokens const nameTokens(ctx, type, nameParse);
  bool res = false;
  ctx.ForEachName(type, id, [&](std::string const & name, SearchContext::NameKind)
  {
    if (res)
      return;
    Tokens const tokens(ctx.m_settings, name);
    res = ctx.m_tokenizer.GetMatchedCount(tokens, ctx.GetDFACache(), nameTokens.m_mask) == nameTokens.m_count;
  });
  return res;
}

SearchResult::FullName SearchResult::GetFullName(SearchContext const & ctx, Type type, CommonID id,
                                                 Parse const & nameParse, bool withoutTypes)
{
  NameTokens const nameTokens(ctx, type, nameParse);
  auto res = FullName::No;
  if (nameTokens.m_count == 0)
    return res;

  bool const typeless = withoutTypes && type == Type::STREET && !HasStreetType(ctx, nameTokens.m_mask, nameParse);
  ctx.ForEachName(type, id, [&](std::string const & name, SearchContext::NameKind kind)
  {
    if (kind == SearchContext::NameKind::Old)
      return;
    Tokens const tokens(ctx.m_settings, name);
    res = std::max(res, nameTokens.GetFullName(tokens));
    if (auto const stripped = typeless ? GetWithoutStreetTypes(ctx.m_settings, tokens) : std::string();
        !stripped.empty())
    {
      res = std::max(res, nameTokens.GetFullName(Tokens(ctx.m_settings, stripped)));
    }
  }, false /* aliases */);
  return res;
}

QueryInName SearchResult::GetQueryInName(SearchContext const & ctx, Type type, Parse const & nameParse,
                                         std::string const & name)
{
  return NameTokens(ctx, type, nameParse).GetQueryInName(Tokens(ctx.m_settings, name));
}

SearchResult::FullName SearchResult::GetFullName(SearchContext const & ctx, Type type, Parse const & nameParse,
                                                 std::string const & name)
{
  return NameTokens(ctx, type, nameParse).GetFullName(Tokens(ctx.m_settings, name));
}

void SearchResult::Poi::Calc(PreResult::Match const & match, Parse const & nameParse, SearchContext const & ctx)
{
  std::string const * hnHint = nullptr;
  if (match.m_hnIndex >= 0)
    hnHint = &ctx.m_tokenizer.GetTokenUtf8(match.m_hnIndex);

  m_houseNum = ctx.GetPoiHN(m_id);
  // The caller has set the street of a house which is matched as the house of a street nearby, @see
  // Search::GetNearbyStreet.
  if (m_streetID == kInvalidStreetID)
    m_streetID = ctx.GetPoiStreet(m_id);
  // The item may be a copy of another reading of the result, with its street.
  m_streetName = m_streetID != kInvalidStreetID ? ctx.GetName(Type::STREET, m_streetID) : std::string();

  // An interpolation which the core takes for the house number of the query has it: the range "1102:1200" is the
  // house "1176". The core counts its weaker evidence as a structural error.
  bool const interpolation = hnHint && ctx.IsAddressInterpolation(m_id);
  auto const & houseNum = interpolation ? *hnHint : m_houseNum;
  // A token of the place, the postcode or the category matches the names and the address without errors only, as its
  // feature matches it: "food" of "subway food" is the category of a Subway, not a typo of its "Wood Avenue", while
  // "sellier" of a place is the word of "Rue Henri Sellier".
  Tokenizer::TokensMask others = 0;
  for (size_t i = 0; i < nameParse.size(); ++i)
  {
    auto const p = nameParse[i];
    if (p == PredicateT::STATE || p == PredicateT::PLACE || p == PredicateT::POSTCODE || p == PredicateT::CATEGORY)
      others |= Tokenizer::TokensMask{1} << i;
  }
  auto const m = GetBestNameMatch(ctx, Type::POI, m_id, nameParse, {&houseNum, &m_streetName}, others);

  SetNameMatchSignals(m, m_signals);
  auto const roles = GetRoles(nameParse, Type::POI);
  m_signals.m_categoryPlace = roles.m_category > 0 && roles.m_place > 0 && roles.m_place == m.m_placeFull &&
                              roles.m_name + roles.m_street + roles.m_house + roles.m_postcode == 0;
  // The street of the address: "Landstrasse 8" is not the house of "Alte Landstrasse", "ленина 5" is the house of
  // "улица Ленина".
  if (m_streetID != kInvalidStreetID &&
      std::find(nameParse.begin(), nameParse.end(), PredicateT::STREET) != nameParse.end())
  {
    m_signals.m_streetFull = GetFullName(ctx, Type::STREET, m_streetID, nameParse) != FullName::No;
    m_signals.m_streetWithoutType = !m_signals.m_streetFull && IsStreetNamedWithoutType(ctx, m_streetID, nameParse);
  }
  Tokenizer::TokensMask house = 0;
  for (size_t i = 0; i < nameParse.size(); ++i)
    if (nameParse[i] == PredicateT::HOUSE)
      house |= Tokenizer::TokensMask{1} << i;
  m_signals.m_exactHouseNumber = ctx.m_tokenizer.IsHouseNumber(houseNum, house);
  // A house without a street has the address of its place: "Dąbie 14" is the house 14 of the village Dąbie, and the
  // tokens of the place match its address like the ones of a street.
  bool const placeAddress =
      house != 0 && !m_houseNum.empty() && m_streetID == kInvalidStreetID && m.m_placeNearest != 0;
  if (placeAddress)
  {
    m_signals.m_matchedTokens = static_cast<uint8_t>(
        std::min<size_t>(m_signals.m_matchedTokens + m.m_placeNearest, ctx.m_tokenizer.GetCount()));
  }
  // The address of the house in full: its street, or its place when it has no street, and its number.
  m_signals.m_addressFull =
      m_signals.m_exactHouseNumber && (m_signals.m_streetFull || m_signals.m_streetWithoutType || placeAddress);
  m_signals.m_queryInResult = IsQueryInResult(ctx, Type::POI, m_id, nameParse, m.m_words, m_streetID);
}

void SearchResult::Street::Calc(PreResult::Match const &, Parse const & nameParse, SearchContext const & ctx)
{
  auto const m = GetBestNameMatch(ctx, Type::STREET, m_id, nameParse);
  SetNameMatchSignals(m, m_signals);
  m_signals.m_queryInResult = IsQueryInResult(ctx, Type::STREET, m_id, nameParse, m.m_words);
}

void SearchResult::Place::Calc(PreResult::Match const &, Parse const & nameParse, SearchContext const & ctx)
{
  auto const m = GetBestNameMatch(ctx, Type::PLACE, m_id, nameParse);
  SetNameMatchSignals(m, m_signals);
  m_signals.m_queryInResult = IsQueryInResult(ctx, Type::PLACE, m_id, nameParse, m.m_words);
}

}  // namespace search::v2
