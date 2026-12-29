#include "search-v2/tokenizer.hpp"

#include "search-v2/house_number_parts.hpp"
#include "search-v2/name_search_index.hpp"
#include "search-v2/street_utils.hpp"

#include "indexer/search_delimiters.hpp"
#include "indexer/search_string_utils.hpp"

#include "base/dfa_helpers.hpp"
#include "base/levenshtein_dfa.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <limits>
#include <string_view>

namespace search::v2
{

void Tokens::Append(SettingsHandle const & settings, std::string_view str)
{
  // Skip the same stopwords as Tokenizer::Set(). The checks of a street named by a letter only go for a name with a
  // stop word, which few names have.
  size_t const first = m_tokens.size();
  SplitUniStringWithAbbreviations(NormalizeAndSimplifyString(str),
                                  [this](TString && s) { m_tokens.push_back(std::move(s)); });
  buffer_vector<uint8_t, 32> stopWords;
  size_t count = 0;
  for (size_t i = first; i < m_tokens.size(); ++i)
  {
    stopWords.push_back(IsStopWord(settings, m_tokens[i]));
    count += stopWords.back();
  }
  if (count == 0 || count == stopWords.size() || settings.IsStreetLetterName(m_tokens.begin() + first, m_tokens.end()))
    return;
  size_t kept = first;
  for (size_t i = first; i < m_tokens.size(); ++i)
    if (!stopWords[i - first])
      m_tokens[kept++] = std::move(m_tokens[i]);
  m_tokens.resize(kept);
}

bool Tokens::IsStopWord(SettingsHandle const & settings, TString const & token)
{
  return settings.IsStopWord(token) && settings.GetQuerySynonyms(token).empty();
}

void Tokenizer::Clear()
{
  m_tokens.clear();
  m_streetOrdinals.clear();
  m_optional.clear();
  m_tokenWords.clear();
  m_dfas.clear();
  m_streetKeys.clear();
  m_synonyms.clear();
  m_numbers.clear();
  m_tokensUtf8.clear();
  m_prefix.clear();
  m_words.clear();
  m_lastWordPrefix = false;

  m_lastHNSeparator = false;
  m_size = 0;
  m_cutSize = 0;
  m_cutTokens.clear();
  m_cutPrefix = false;
  m_route.reset();
}

strings::UniChar Tokenizer::Tokenize(std::string const & str)
{
  strings::UniString uniQuery = NormalizeAndSimplifyString(str);
  // The abbreviations of two parts, like the v1 search takes them: "м-н" is "микрорайон", "пр-т" is "проспект".
  PreprocessBeforeTokenization(uniQuery);

  SplitUniStringWithAbbreviations(uniQuery, [this](strings::UniString && s) { m_tokens.push_back(std::move(s)); });
  m_streetOrdinals.resize(m_tokens.size(), 0);

  return uniQuery.empty() ? 0 : uniQuery.back();
}

void Tokenizer::MarkStreetOrdinals(std::string const & query)
{
  // Preserve explicit ordinal endings before normalization turns й into the stopword и.
  // Keep the indexed numeric token unchanged: only its HOUSE interpretation is excluded.
  using Iter = utf8::unchecked::iterator<std::string::const_iterator>;
  strings::TokenizeIterator<Delimiters, Iter> token(query.begin(), query.end(), Delimiters());
  std::string_view previous;
  for (; token; ++token)
  {
    std::string_view const current = *token;
    auto const suffix = strings::MakeLowerCase(std::string(current));
    bool const ordinal = base::IsExist(kOrdinalEndings, suffix);
    if (ordinal && !previous.empty() && base::AllOf(previous, strings::IsASCIIDigit<char>))
    {
      auto const * end = previous.data() + previous.size();
      bool const adjacent = std::all_of(end, current.data(), [](char c) { return c == '-' || c == ' ' || c == '\t'; });
      // Spaced я/е can be house-number letters; their ordinal forms need a hyphen.
      bool const ordinalSeparator =
          suffix == "й" || suffix == "ы" || std::find(end, current.data(), '-') != current.data();
      if (adjacent && ordinalSeparator)
      {
        // Count with the same normalizer/splitter as the complete query: Unicode expansion,
        // punctuation and possessives can change the number of preceding tokens.
        size_t count = 0;
        auto prefix = NormalizeAndSimplifyString(std::string_view(query.data(), end - query.data()));
        // Like Tokenize(): an abbreviation of two parts is one token.
        PreprocessBeforeTokenization(prefix);
        SplitUniStringWithAbbreviations(prefix, [&](auto const &) { ++count; });
        if (count > m_streetOrdinals.size())
          return;
        ASSERT_GREATER(count, 0, (query));
        m_streetOrdinals[count - 1] = 1;
      }
    }
    previous = current;
  }
}

void Tokenizer::FindRoute()
{
  size_t const count = m_tokens.size();
  auto const is = [&](size_t i, std::string_view word) { return i < count && m_tokensUtf8[i] == word; };
  // The types which stand for each other in the names of a route: "State Route 19" is "State Highway 19". A road
  // names no route without the word of its system: "road 5" is a street.
  auto const isType = [this](TString const & token, bool withRoad)
  {
    return base::AnyOf(m_settings.GetStreetKeys(token), [withRoad](TString const & key)
    { return key.IsEqualAscii("route") || key.IsEqualAscii("highway") || (withRoad && key.IsEqualAscii("road")); });
  };
  // "19", "12e".
  auto const isNumber = [](std::string_view token)
  {
    return strings::IsASCIIDigit(token.front()) &&
           base::AllOf(token.substr(0, std::max(token.size() - 1, size_t{1})), strings::IsASCIIDigit<char>);
  };

  for (size_t first = 0; first < count; ++first)
  {
    using street::RouteSystem;
    RouteSystem system;
    size_t type = first + 1;
    if (is(first, "state"))
      system = RouteSystem::State;
    else if (is(first, "county") || is(first, "co"))
      system = RouteSystem::County;
    else if (is(first, "us"))
      system = RouteSystem::US;
    else if (is(first, "u") && is(first + 1, "s"))
    {
      system = RouteSystem::US;
      ++type;
    }
    else if (isType(m_tokens[first], false /* withRoad */))
    {
      // A route without the word of its system is of any of them: "route 9" is "US 9", "NY 9" or "CR 9".
      system = RouteSystem::Any;
      type = first;
    }
    else
      continue;

    size_t number = type;
    while (number < count && isType(m_tokens[number], number != first /* withRoad */))
      ++number;
    if (number == type || number == count || !isNumber(m_tokensUtf8[number]))
      continue;

    Route route;
    route.m_key = street::GetRouteKey(system, m_tokensUtf8[number]);
    for (size_t i = first; i <= number; ++i)
      route.m_tokens |= TokensMask{1} << i;

    auto const isDirection = [this](TString const & token)
    { return m_settings.IsStreetLike(token) && !m_settings.IsStreetType(token); };
    auto const getName = [this](size_t begin, size_t end)
    { return strings::JoinStrings(m_tokensUtf8.begin() + begin, m_tokensUtf8.begin() + end, ' '); };
    size_t begin = first;
    while (begin > 0 && isDirection(m_tokens[begin - 1]))
      --begin;
    size_t end = number + 1;
    while (end < count && isDirection(m_tokens[end]))
      ++end;
    route.m_names.push_back(getName(first, number + 1));
    if (begin != first || end != number + 1)
      route.m_names.push_back(getName(begin, end));
    m_route = std::move(route);
    return;
  }
}

bool Tokenizer::Set(std::string const & query)
{
  Clear();

  auto const lastChar = Tokenize(query);
  if (m_tokens.empty())
    return false;
  bool lastPrefix = !Delimiters()(lastChar);
  m_words.assign(m_tokens.begin(), m_tokens.end());
  m_lastWordPrefix = lastPrefix;
  m_lastHNSeparator = (lastChar == '-' || lastChar == '/' || lastChar == '\\');

  if (m_tokens.size() > kMaxWords)
  {
    for (size_t i = kMaxWords; i < m_tokens.size(); ++i)
      if (!IsStopWord(m_tokens[i]))
        m_cutSize += m_tokens[i].size();
    m_tokens.resize(kMaxWords);
    m_streetOrdinals.resize(kMaxWords);
    lastPrefix = false;
  }
  MarkStreetOrdinals(query);

  // Store last prefix.
  uint8_t prefixOrdinal = 0;
  if (lastPrefix)
  {
    m_prefix = m_tokens.back();
    m_tokens.pop_back();
    prefixOrdinal = m_streetOrdinals.back();
    m_streetOrdinals.pop_back();
  }

  // Remove stopwords and return prefix back, if needed.
  // Cases when query's prefix is a stopword's prefix is handled in SamplesGenerator
  // A query of stop words only keeps them: a name may be made of them, like the town "Die".
  bool const stopWordsOnly =
      m_prefix.empty() && base::AllOf(m_tokens, [this](TString const & s) { return IsStopWord(s); });
  // A letter next to a street type or a direction may be the name of the street, @see IsOptional. The prefix is
  // the token after the last one.
  size_t const count = m_tokens.size();
  buffer_vector<uint8_t, 32> streetLike;
  streetLike.resize(count + 1, 0);
  for (size_t i = 0; i < count; ++i)
    streetLike[i] = m_settings.IsStreetLike(m_tokens[i]);
  streetLike[count] = !m_prefix.empty() && m_settings.IsStreetLike(m_prefix);
  auto const isStreetLetter = [&](TString const & token, size_t i)
  { return m_settings.IsStreetLetter(token) && ((i > 0 && streetLike[i - 1]) || streetLike[i + 1]); };
  // A stop word which is a direction alias, "s" of "south", is the direction of a street where an address has it:
  // at the start of a query or after its house number, "s fairfax st", "100 s fairfax st". After a word it is
  // dropped like the other stop words, "joe s pizza".
  buffer_vector<uint8_t, 32> direction;
  direction.resize(count, 0);
  for (size_t i = 0; i < count; ++i)
    direction[i] = (i == 0 || strings::IsASCIINumeric(m_tokens[i - 1])) && IsStopWord(m_tokens[i]) &&
                   !m_settings.GetDirectionWords(m_tokens[i]).empty();

  // A letter after a number is the one of the house at the end of a query, and the one of its building before another
  // number: "Ленина 10 а", "16 к 2". Before a word it is a stop word: "Ленина 10 в Москве".
  buffer_vector<uint8_t, 32> houseLetter;
  houseLetter.resize(count, 0);
  for (size_t i = 1; i < count; ++i)
  {
    bool const beforeNumber =
        i + 1 < count ? IsNumber(i + 1) : m_prefix.empty() || strings::IsASCIIDigit(m_prefix.front());
    houseLetter[i] = m_tokens[i].size() == 1 && IsNumber(i - 1) && beforeNumber;
  }

  // The apartment or the suite of an address is no part of the house: "730 Howard St Apt 4", "720 Olive Way, Suite
  // 103". A unit word after the first token with its number (not a postcode: "Apt 84400" is the town) goes away like
  // the stop words, and one before the house number too: "Unit 5/120 Collins St".
  auto const isUnitNumber = [](TString const & token)
  { return !token.empty() && token.size() <= 4 && strings::IsASCIIDigit(token[0]); };
  bool dropPrefix = false;
  std::vector<bool> unit(count, false);
  size_t numbers = 0;
  for (size_t i = 0; i < count; ++i)
  {
    size_t const numbersBefore = numbers;
    numbers += IsNumber(i);
    if (!m_settings.IsUnitWord(m_tokens[i]))
      continue;
    bool const beforeHouse = i + 2 < count && IsNumber(i + 1) && IsNumber(i + 2);
    bool const hasHouse = beforeHouse || numbersBefore > 0;
    // "unit" is a building too, a house itself or a part of its number: "Leigh Place Unit 1", "Leigh Place 1 Unit 3".
    // It is an apartment of the house number apart from it: "200 Broadway Unit 5".
    bool const isBuilding =
        hn::IsBuildingPart(m_settings, m_tokens[i]) && (numbersBefore == 0 || (numbersBefore == 1 && IsNumber(i - 1)));
    if (!beforeHouse && (i == 0 || isBuilding))
      continue;
    // "кв." also abbreviates квартал. Only treat it as an apartment after a house number.
    if (m_settings.IsStreetType(m_tokens[i]) && (i == 0 || !strings::IsASCIIDigit(m_tokens[i - 1].front())))
      continue;
    // The letter of an apartment is told by its house only: "Suite B" is a name.
    auto const isUnit = [&](TString const & token) { return isUnitNumber(token) || (hasHouse && token.size() == 1); };
    if (i + 1 < count && isUnit(m_tokens[i + 1]))
      unit[i] = unit[i + 1] = true;
    else if (i + 1 == count && !m_prefix.empty() && isUnit(m_prefix))
      unit[i] = dropPrefix = true;
  }

  m_optional.clear();
  m_optional.resize(count, 0);
  m_tokenWords.resize(count, 0);
  size_t kept = 0;
  for (size_t i = 0; i < count; ++i)
  {
    if (unit[i])
      continue;
    bool optional = false;
    if (!stopWordsOnly && IsStopWord(m_tokens[i]))
    {
      if (!isStreetLetter(m_tokens[i], i) && !direction[i] && !houseLetter[i])
        continue;
      optional = true;
    }
    if (kept != i)
      m_tokens[kept] = std::move(m_tokens[i]);
    m_optional[kept] = optional;
    m_tokenWords[kept] = static_cast<uint8_t>(i);
    m_streetOrdinals[kept++] = m_streetOrdinals[i];
  }
  m_tokens.resize(kept);
  m_streetOrdinals.resize(kept);
  m_optional.resize(kept);
  m_tokenWords.resize(kept);
  if (dropPrefix)
    m_prefix.clear();
  if (!m_prefix.empty())
  {
    m_tokens.push_back(m_prefix);
    m_streetOrdinals.push_back(prefixOrdinal);
    // The prefix has a token before it only.
    m_optional.push_back(IsStopWord(m_prefix) && m_settings.IsStreetLetter(m_prefix) && count > 0 &&
                         streetLike[count - 1]);
    m_tokenWords.push_back(static_cast<uint8_t>(count));
  }

  if (m_tokens.size() > kMaxTokens)
  {
    for (size_t i = kMaxTokens; i < m_tokens.size(); ++i)
      m_cutSize += m_tokens[i].size();
    m_cutTokens.assign(m_tokens.begin() + kMaxTokens, m_tokens.end());
    m_cutPrefix = !m_prefix.empty();
    m_tokens.resize(kMaxTokens);
    m_streetOrdinals.resize(kMaxTokens);
    m_optional.resize(kMaxTokens);
    m_tokenWords.resize(kMaxTokens);
    // The last kept token is followed by the cut ones, so it is a complete token.
    m_prefix.clear();
    m_lastHNSeparator = false;
  }

  // Fill UTF-8 tokens container.
  m_tokensUtf8.reserve(m_tokens.size());
  m_size = m_cutSize;
  for (auto const & e : m_tokens)
  {
    m_tokensUtf8.push_back(strings::ToUtf8(e));
    m_size += e.size();
  }
  FindRoute();

  return !m_tokens.empty();
}

NameStart Tokenizer::GetNameStart(std::string_view name, TokensMask mask) const
{
  // A query which is not set has no words.
  if (m_words.empty())
    return NameStart::No;
  ASSERT_EQUAL(m_tokenWords.size(), m_tokens.size(), ());
  // The words of the tokens of the mask: from the stop words before the first token to the last token.
  size_t constexpr kNone = std::numeric_limits<size_t>::max();
  size_t first = kNone;
  size_t last = 0;
  for (size_t i = 0; i < m_tokens.size(); ++i)
  {
    if ((mask >> i & 1) == 0)
      continue;
    if (first == kNone)
      first = i == 0 ? 0 : m_tokenWords[i - 1] + size_t{1};
    last = m_tokenWords[i];
  }
  if (first == kNone)
    return NameStart::No;
  // A token of another role among them.
  for (size_t i = 0; i < m_tokens.size(); ++i)
    if ((mask >> i & 1) == 0 && m_tokenWords[i] >= first && m_tokenWords[i] <= last)
      return NameStart::No;
  bool const prefix = m_lastWordPrefix && last + 1 == m_words.size();

  // A street type and its abbreviation are one word: "santa fe st" is "Santa Fe Street" word for word, like a word
  // in process which is the whole word of the name. So are a number and its ordinal: "23 road" is "23rd Road", and
  // an abbreviation with the words which it stands for: "st wendel" is "Sankt Wendel".
  auto const same = [this](TString const & word, TString const & queryWord)
  {
    return m_settings.IsSameStreetWord(word, queryWord) ||
           base::BinarySearch(m_settings.GetQuerySynonyms(queryWord), word);
  };

  size_t i = first;
  bool equal = true;
  bool longer = false;
  SplitUniStringWithAbbreviations(NormalizeAndSimplifyString(name), [&](strings::UniString const & word)
  {
    if (!equal || longer)
      return;
    if (i > last)
    {
      longer = true;
      return;
    }
    // The last word in process which a word of the name only starts makes the start of the name, not the whole:
    // "tisza" begins "Tiszaalpár", and the river "Tisza" is the name.
    if (prefix && i == last && !same(word, m_words[i]))
    {
      equal = strings::StartsWith(word, m_words[i]);
      longer = equal;
    }
    else
      equal = same(word, m_words[i]);
    ++i;
  });
  if (!equal || i <= last)
    return NameStart::No;
  return longer ? NameStart::Start : NameStart::Whole;
}

void Tokenizer::PrepareDFAs(LevenshteinDFACache & dfaCache) const
{
  // Reuse query automata across all candidate names.
  m_dfas.reserve(m_tokens.size());
  while (m_dfas.size() < m_tokens.size())
  {
    auto const & token = m_tokens[m_dfas.size()];
    m_dfas.push_back(dfaCache.Get(token, static_cast<uint8_t>(index::NamesSearchIndex::GetErrorsCount(token))));
    m_streetKeys.push_back(m_settings.GetStreetKeys(token));
    m_synonyms.push_back(m_settings.GetQuerySynonyms(token));
    // A direction alias is the words of its direction in a name, as the street lookup takes them: "s" is "South",
    // "nw" is "North" and "West".
    if (auto words = m_settings.GetDirectionWords(token); !words.empty())
    {
      auto & synonyms = m_synonyms.back();
      synonyms.insert(synonyms.end(), words.begin(), words.end());
      base::SortUnique(synonyms);
    }
    m_numbers.push_back(m_settings.GetNumber(token));
  }
}

std::optional<size_t> Tokenizer::MatchToken(size_t i, TString const & token, bool whole) const
{
  // A street type matches its synonyms in any word of the query, as the street lookup takes them: "str" is
  // "Straße", "ave" is "Avenue".
  if (!m_streetKeys[i].empty())
    for (auto const & key : m_settings.GetStreetKeys(token))
      if (base::BinarySearch(m_streetKeys[i], key))
        return 0;
  // An abbreviation of the query matches the words which it stands for, as the name lookup takes them: "ntra sra"
  // is "Nuestra Señora".
  if (base::BinarySearch(m_synonyms[i], token))
    return 0;
  // A number, its ordinal and its ordinal word are one word both ways: "23 road" is "23rd Road", "129th street" is
  // "East 129 Street", "first street" is "1st Street", @see SettingsHandle::IsSameStreetWord. The street types of it
  // are matched above.
  if (m_numbers[i] && m_numbers[i] == m_settings.GetNumber(token))
    return 0;

  auto state = m_dfas[i]->Begin();
  if (!IsPrefix(i) || whole)
  {
    strings::DFAMove(state, token.begin(), token.end());
    if (!state.Accepts())
      return {};
    return state.ErrorsMade();
  }

  // A token which is being typed matches a start of the name, like in the trie of the index: with the fewest
  // errors of the starts which the automaton accepts, not the first chars of the name by the length of the token.
  // "bahnof" is "Bahnhof" with a missed letter, while its first six letters "bahnho" are two errors away.
  std::optional<size_t> errors;
  for (auto const c : token)
  {
    state.Move(c);
    if (state.Rejects())
      break;
    if (state.Accepts() && (!errors || state.ErrorsMade() < *errors))
      errors = state.ErrorsMade();
  }
  return errors;
}

bool Tokenizer::MatchesInOrder(Tokens const & src, LevenshteinDFACache & dfaCache, TokensMask mask) const
{
  PrepareDFAs(dfaCache);
  size_t j = 0;
  for (size_t i = 0; i < m_tokens.size(); ++i)
  {
    if ((mask >> i & 1) == 0)
      continue;
    if (j == src.m_tokens.size() || !MatchToken(i, src.m_tokens[j], true /* whole */))
      return false;
    ++j;
  }
  return j > 0 && j == src.m_tokens.size();
}

namespace
{
// The pairs of a word of a name with a token of its own, the most of them: a word takes a free token of the ones
// which match it, or the token of a word which takes another one (the augmenting paths of a bipartite matching).
// The count does not depend on the order of the words: "baker bader" are both words of "Baker Bakes" and of
// "Bakes Baker".
class WordsMatching
{
public:
  using TokensMask = Tokenizer::TokensMask;

  /// @param[in] tokens  The tokens which match the next word.
  /// @return false when the word gets no token.
  bool Add(TokensMask tokens)
  {
    m_words.push_back(tokens);
    TokensMask visited = 0;
    if (!Take(m_words.size() - 1, visited))
      return false;
    ++m_count;
    return true;
  }

  size_t GetCount() const { return m_count; }

private:
  bool Take(size_t word, TokensMask & visited)
  {
    for (TokensMask free = m_words[word] & ~visited; free != 0; free = m_words[word] & ~visited)
    {
      size_t const token = std::countr_zero(free);
      visited |= TokensMask{1} << token;
      if (m_owners[token] == kNoWord || Take(m_owners[token], visited))
      {
        m_owners[token] = word;
        return true;
      }
    }
    return false;
  }

  static size_t constexpr kNoWord = std::numeric_limits<size_t>::max();
  static std::array<size_t, Tokenizer::kMaxTokens> MakeOwners()
  {
    std::array<size_t, Tokenizer::kMaxTokens> owners;
    owners.fill(kNoWord);
    return owners;
  }

  // The tokens which match a word, and the word of a token.
  buffer_vector<TokensMask, 16> m_words;
  std::array<size_t, Tokenizer::kMaxTokens> m_owners = MakeOwners();
  size_t m_count = 0;
};
}  // namespace

void Tokenizer::AddExactWords(Tokens const & src, LevenshteinDFACache & dfaCache, TokensMask mask,
                              WordsTokens & words) const
{
  PrepareDFAs(dfaCache);
  for (auto const & token : src.m_tokens)
  {
    TokensMask matched = 0;
    for (size_t i = 0; i < m_tokens.size(); ++i)
      if ((mask >> i & 1) != 0)
        if (auto const errors = MatchToken(i, token); errors && *errors == 0)
          matched |= TokensMask{1} << i;
    if (matched != 0)
      words.push_back(matched);
  }
}

// static
bool Tokenizer::HasOwnWords(WordsTokens const & words, TokensMask mask)
{
  WordsMatching matching;
  for (auto const word : words)
    if ((word & mask) != 0)
      matching.Add(word & mask);
  return matching.GetCount() == static_cast<size_t>(std::popcount(mask));
}

bool Tokenizer::MatchesRun(Tokens const & src, LevenshteinDFACache & dfaCache, TokensMask mask) const
{
  PrepareDFAs(dfaCache);
  buffer_vector<size_t, kMaxTokens> tokens;
  for (size_t i = 0; i < m_tokens.size(); ++i)
    if ((mask >> i & 1) != 0)
      tokens.push_back(i);
  if (tokens.empty() || tokens.size() > src.m_tokens.size())
    return false;
  for (size_t start = 0; start + tokens.size() <= src.m_tokens.size(); ++start)
  {
    size_t k = 0;
    while (k < tokens.size() && MatchToken(tokens[k], src.m_tokens[start + k]))
      ++k;
    if (k == tokens.size())
      return true;
  }
  return false;
}

size_t Tokenizer::GetMatchedCount(Tokens const & src, LevenshteinDFACache & dfaCache, TokensMask mask,
                                  TokensMask exact) const
{
  size_t const count = m_tokens.size();
  ASSERT_LESS_OR_EQUAL(count, kMaxTokens, ());
  PrepareDFAs(dfaCache);
  size_t const toMatch = std::popcount(mask & ((TokensMask{1} << count) - 1));
  if (toMatch == 0)
    return 0;

  WordsMatching matching;
  for (auto const & word : src.m_tokens)
  {
    TokensMask matched = 0;
    for (size_t i = 0; i < count; ++i)
    {
      if ((mask >> i & 1) == 0)
        continue;
      auto const errors = MatchToken(i, word);
      if (errors && (*errors == 0 || (exact >> i & 1) == 0))
        matched |= TokensMask{1} << i;
    }
    if (matching.Add(matched) && matching.GetCount() == toMatch)
      break;
  }
  return matching.GetCount();
}

Tokenizer::TokensMask Tokenizer::GetNamingTokens(Tokens const & src, LevenshteinDFACache & dfaCache,
                                                 TokensMask mask) const
{
  PrepareDFAs(dfaCache);
  TokensMask res = 0;
  WordsMatching matching;
  for (auto const & token : src.m_tokens)
  {
    TokensMask matched = 0;
    for (size_t i = 0; i < m_tokens.size(); ++i)
      if ((mask >> i & 1) != 0 && MatchToken(i, token))
        matched |= TokensMask{1} << i;
    // Every word has a token of its own: one "baden" does not name "Baden-Baden" in full.
    if (!matching.Add(matched))
      return 0;
    res |= matched;
  }
  return res;
}

size_t Tokenizer::GetTokensOf(Tokens const & src, TokensMask mask) const
{
  return std::count_if(src.m_tokens.begin(), src.m_tokens.end(), [&](TString const & token)
  {
    for (size_t i = 0; i < m_tokens.size(); ++i)
      if ((mask >> i & 1) != 0 && (IsPrefix(i) ? strings::StartsWith(token, m_tokens[i]) : token == m_tokens[i]))
        return true;
    return false;
  });
}

bool Tokenizer::IsNumber(size_t i) const
{
  return strings::IsASCIIDigit(m_tokens[i].front()) && !IsStreetOrdinal(i) &&
         !m_settings.GetOrdinalNumber(m_tokens[i]).has_value();
}

bool Tokenizer::IsHouseLetter(size_t i) const
{
  return i > 0 && m_tokens[i].size() == 1 && !strings::IsASCIIDigit(m_tokens[i][0]) && !IsPrefix(i) &&
         IsNumber(i - 1) && (i + 1 == m_tokens.size() || IsNumber(i + 1));
}

bool Tokenizer::IsHouseNumber(std::string const & hn, TokensMask house) const
{
  if (house == 0)
    return false;
  // Query tokens are normalized: compare them with the same tokens of the house number ("12A"). A typed number is
  // exactly its own house, "14" is not 14А or 141: they are its completions. A part of a building is written
  // with the number or apart from it, "48к2" is "48 к2": the tokens go together where a digit meets a letter.
  auto const append = [](TString & number, TString const & token)
  {
    if (token.empty())
      return;
    if (!number.empty() && strings::IsASCIIDigit(number.back()) == strings::IsASCIIDigit(token.front()))
      number.push_back(' ');
    number.append(token.begin(), token.end());
  };
  TString number;
  ForEachNormalizedToken(hn, [&](TString const & token) { append(number, token); });
  TString query;
  for (size_t i = 0; i < m_tokens.size(); ++i)
    if ((house >> i & 1) != 0)
      append(query, m_tokens[i]);
  return number == query;
}

}  // namespace search::v2
