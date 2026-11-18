#include "search-v2/search_result.hpp"

#include "search-v2/search_context.hpp"

#include "geometry/distance_on_sphere.hpp"

#include "base/assert.hpp"
#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <bit>
#include <initializer_list>
#include <map>
#include <utility>

namespace search::v2
{

void SearchResult::Item::SetDistanceTo(PointT const & pt)
{
  m_distance = ms::DistanceOnEarth(m_center.y, m_center.x, pt.y, pt.x);
}

void SearchResult::Item::UpdateRelevance(uint8_t matchedCount, uint32_t rank, FullName fullName)
{
  // Scale the proximity penalty in 8 km units.
  double cellDistance = m_distance / 8000.0;
  if (cellDistance > 100.0)
    cellDistance = 150.0;

  // The name tokens of the query covering the WHOLE name go before the other results: the pub named "Tower"
  // before nearer unnamed man_made-towers, "Дентал" before a closer "Айвори Дентал", "tower london" is that
  // pub too, and "street 1 lane 4 taima" is the street there before the house 4 of "Street 1 Lane 2", whose
  // sample of a house number ranks far higher. A name which is the whole query goes first: "post balzers" is
  // the office "Post Balzers" before a "Post" in Balzers, whose parse with a place ranks higher.
  double constexpr kBaseDistance = 1.0E3;
  m_relevance = m_relevance + 4 * matchedCount + static_cast<double>(GetFullNameBonus(fullName)) - 0.1 * cellDistance +
                20000.0 / std::max(kBaseDistance, m_distance) + rank / 20.0;

  if (m_distance < kBaseDistance)
  {
    // to rank similar close distant objects.
    m_relevance += (1.0 - m_distance / kBaseDistance);
  }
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
}  // namespace

uint8_t SearchResult::GetOwnTokens(Parse const & parse, Type type)
{
  auto const place = GetPlaceNamePredicate(parse);
  uint8_t count = 0;
  for (auto const predicate : parse)
  {
    switch (type)
    {
    case Type::POI:
      count += predicate == PredicateT::POI || predicate == PredicateT::CATEGORY || predicate == PredicateT::HOUSE;
      break;
    case Type::STREET: count += predicate == PredicateT::STREET; break;
    case Type::PLACE: count += predicate == place; break;
    }
  }
  return count;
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

bool SearchResult::IsComplete(Item const & item) const
{
  auto const & parse = GetParse(item);
  return std::find(parse.begin(), parse.end(), PredicateT::COUNT) == parse.end();
}

void SearchResult::Clear()
{
  m_isTerminated = false;
  m_parses.clear();
  base::for_each_in_tuple(m_results, [](size_t, auto & v) { v.clear(); });
}

bool SearchResult::PreResult::operator<(PreResult const & rhs) const
{
  if (m_id == rhs.m_id)
  {
    if (m_errorsCount != rhs.m_errorsCount)
      return (m_errorsCount < rhs.m_errorsCount);

    if (m_pureCategory != rhs.m_pureCategory)
      return m_pureCategory;

    if (m_relevance != rhs.m_relevance)
      return (m_relevance > rhs.m_relevance);

    return (m_cellDistance < rhs.m_cellDistance);
  }
  else
    return (m_id < rhs.m_id);
}

bool SearchResult::PreResult::Compare(PreResult const & rhs) const
{
  if (m_errorsCount != rhs.m_errorsCount)
    return (m_errorsCount < rhs.m_errorsCount);

  auto const relevance = [](PreResult const & r)
  { return uint64_t{r.m_relevance} + GetFullNameBonus(r.m_fullName.value_or(FullName::No)); };
  if (relevance(*this) != relevance(rhs))
    return relevance(*this) > relevance(rhs);

  return m_cellDistance < rhs.m_cellDistance;
}

int SearchResult::Item::Compare(Item const & rhs) const
{
  /// @todo Ranking here should be refactored to introduce m_errorsCount into final score m_relevance.

  if (m_errorsCount != rhs.m_errorsCount)
    return (m_errorsCount < rhs.m_errorsCount) ? -1 : 1;

  if (m_relevance != rhs.m_relevance)
    return (m_relevance > rhs.m_relevance) ? -1 : 1;

  return 0;
}

namespace
{

/// The name tokens of the query in a parse of a result: they name it in full when they cover a whole name.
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

  /// @param[in] name  The tokens of a name of the result.
  SearchResult::FullName GetFullName(Tokenizer const & name) const
  {
    using FullName = SearchResult::FullName;
    if (m_count == 0 || name.GetCount() != m_count ||
        m_ctx.m_tokenizer.GetMatchedCount(name, m_ctx.GetDFACache(), m_mask) != m_count || !HasNumbersInOrder(name))
      return FullName::No;
    return m_count + m_leftOut == m_ctx.m_tokenizer.GetCount() ? FullName::OfQuery : FullName::OfParse;
  }

  /// @return true if the numbers of the name are the ones of the name tokens of the query, in their order:
  /// "Street 1 Lane 4" is not "Street 4 Lane 1", while the words go in any order.
  bool HasNumbersInOrder(Tokenizer const & name) const
  {
    auto const isNumber = [](strings::UniString const & s)
    {
      return !s.empty() && std::all_of(s.begin(), s.end(), [](strings::UniChar c) { return strings::IsASCIIDigit(c); });
    };
    size_t j = 0;
    auto const nextNumber = [&]() -> strings::UniString const *
    {
      for (; j < name.GetCount(); ++j)
        if (isNumber(name.GetToken(j)))
          return &name.GetToken(j++);
      return nullptr;
    };

    auto const & query = m_ctx.m_tokenizer;
    for (size_t i = 0; i < query.GetCount(); ++i)
    {
      auto const & token = query.GetToken(i);
      if ((m_mask >> i & 1) == 0 || !isNumber(token))
        continue;
      auto const * number = nextNumber();
      if (!number || !(query.IsPrefix(i) ? strings::StartsWith(*number, token) : *number == token))
        return false;
    }
    return nextNumber() == nullptr;
  }

  SearchContext const & m_ctx;
  uint32_t const m_mask;
  size_t const m_count;
  size_t m_leftOut = 0;
};

struct NameMatch
{
  size_t m_matched = 0;
  SearchResult::FullName m_fullName = SearchResult::FullName::No;
};

/// @param[in] nameParse  The parse of the result: its name tokens are the query of the full-name signal.
/// @param[in] address    The house number and the street of a POI: their tokens match with a name.
/// @return Best matched tokens count across all names of the feature + whether
/// the name tokens of the query cover some name completely. The full-name signal must be
/// TYPE-AGNOSTIC: a bar named "Willow" must not outrank the hamlet Willow.
NameMatch GetBestNameMatch(SearchContext const & ctx, Type type, SearchResult::CommonID id,
                           SearchResult::Parse const & nameParse,
                           std::initializer_list<std::string const *> address = {})
{
  NameTokens const nameTokens(ctx, type, nameParse);

  // Take the best matched count across all name variants - the result could be
  // matched via a different language than the display name.
  NameMatch res;
  ctx.ForEachName(type, id, [&](std::string const & name)
  {
    Tokenizer tokens(ctx.m_settings);
    tokens.AppendTokens(name);
    res.m_fullName = std::max(res.m_fullName, nameTokens.GetFullName(tokens));

    for (auto const * part : address)
      tokens.AppendTokens(*part);
    res.m_matched = std::max(res.m_matched, ctx.m_tokenizer.GetMatchedCount(tokens, ctx.GetDFACache()));
  });
  return res;
}

/// @return true if the street tokens of the parse name the street in full when its name goes without its street
/// types: "ленина 5" is the house of "улица Ленина". A query with a street type names the street with it:
/// "улица ленина 5" is not the house of "проспект Ленина".
bool IsStreetNamedWithoutType(SearchContext const & ctx, StreetID id, SearchResult::Parse const & nameParse)
{
  NameTokens const nameTokens(ctx, Type::STREET, nameParse);
  if (nameTokens.m_count == 0)
    return false;
  auto const & settings = ctx.m_settings;
  for (size_t i = 0; i < ctx.m_tokenizer.GetCount(); ++i)
    if ((nameTokens.m_mask >> i & 1) != 0 && settings.IsStreetType(ctx.m_tokenizer.GetToken(i)))
      return false;

  bool res = false;
  ctx.ForEachName(Type::STREET, id, [&](std::string const & name)
  {
    if (res)
      return;
    Tokenizer tokens(settings);
    tokens.AppendTokens(name);
    std::string withoutTypes;
    for (size_t i = 0; i < tokens.GetCount(); ++i)
      if (!settings.IsStreetType(tokens.GetToken(i)))
        withoutTypes += strings::ToUtf8(tokens.GetToken(i)) + ' ';
    Tokenizer stripped(settings);
    stripped.AppendTokens(withoutTypes);
    res = stripped.GetCount() < tokens.GetCount() && nameTokens.GetFullName(stripped) != SearchResult::FullName::No;
  }, false /* aliases */);
  return res;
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
  ctx.ForEachName(type, id, [&](std::string const & name)
  {
    if (res)
      return;
    Tokenizer tokens(ctx.m_settings);
    tokens.AppendTokens(name);
    res = ctx.m_tokenizer.GetMatchedCount(tokens, ctx.GetDFACache(), nameTokens.m_mask) == nameTokens.m_count;
  });
  return res;
}

SearchResult::FullName SearchResult::GetFullName(SearchContext const & ctx, Type type, CommonID id,
                                                 Parse const & nameParse)
{
  NameTokens const nameTokens(ctx, type, nameParse);
  auto res = FullName::No;
  if (nameTokens.m_count == 0)
    return res;

  ctx.ForEachName(type, id, [&](std::string const & name)
  {
    Tokenizer tokens(ctx.m_settings);
    tokens.AppendTokens(name);
    res = std::max(res, nameTokens.GetFullName(tokens));
  }, false /* aliases */);
  return res;
}

void SearchResult::Poi::Calc(PreResult const & pre, Parse const & nameParse, SearchContext const & ctx)
{
  std::string const * hnHint = nullptr;
  if (pre.m_hnIndex >= 0)
    hnHint = &ctx.m_tokenizer.GetTokenUtf8(pre.m_hnIndex);

  m_houseNum = ctx.GetPoiHN(m_id, hnHint);
  m_streetID = ctx.GetPoiStreet(m_id);
  if (m_streetID != kInvalidStreetID)
    m_streetName = ctx.GetName(Type::STREET, m_streetID);

  // A result of a category query is not ranked by its name, @see PreResult::m_pureCategory: every token of
  // the query matches it by the category.
  if (pre.m_pureCategory)
  {
    UpdateRelevance(static_cast<uint8_t>(nameParse.size()), ctx.GetRank(Type::POI, m_id));
    return;
  }

  /// @todo Add here and below adding Place's tokens to calculate GetMatchedCount better.
  auto const m = GetBestNameMatch(ctx, Type::POI, m_id, nameParse, {&m_houseNum, &m_streetName});
  size_t const matchedTokens = m.m_matched * ctx.m_tokenizer.GetHNMatchedFactor(m_houseNum, pre.m_hnIndex);

  // The street of an address is named in full too: "Landstrasse 8" is not the house of "Alte Landstrasse".
  // A house number of such a street makes the address as whole as a name of the whole query: "Новая улица 2" is
  // the house before the street "2-я Новая улица", by the rank of its sample.
  auto fullName = m.m_fullName;
  if (m_streetID != kInvalidStreetID)
  {
    auto street = GetFullName(ctx, Type::STREET, m_streetID, nameParse);
    // The street of a house number goes without its type: "ленина 5" is the house of "улица Ленина".
    if (street == FullName::No && pre.m_hnIndex >= 0 && IsStreetNamedWithoutType(ctx, m_streetID, nameParse))
      street = FullName::OfParse;
    fullName = std::max(fullName, street != FullName::No && pre.m_hnIndex >= 0 ? FullName::OfQuery : street);
  }

  UpdateRelevance(matchedTokens, ctx.GetRank(Type::POI, m_id), fullName);
}

void SearchResult::Street::Calc(PreResult const &, Parse const & nameParse, SearchContext const & ctx)
{
  auto const m = GetBestNameMatch(ctx, Type::STREET, m_id, nameParse);
  UpdateRelevance(m.m_matched, 0, m.m_fullName);
}

void SearchResult::Place::Calc(PreResult const &, Parse const & nameParse, SearchContext const & ctx)
{
  auto const m = GetBestNameMatch(ctx, Type::PLACE, m_id, nameParse);
  m_fullName = m.m_fullName;
  UpdateRelevance(m.m_matched, ctx.GetRank(Type::PLACE, m_id), m.m_fullName);
}

void SearchResult::PutCitiesBeforeStates(std::vector<Place> & places, SearchContext const & ctx)
{
  using Kind = SearchContext::PlaceKind;
  using Key = std::pair<uint8_t, FullName>;
  std::map<Key, double> states;
  std::map<Key, Place *> cities;
  for (auto & place : places)
  {
    if (place.m_fullName == FullName::No)
      continue;
    Key const key{place.m_errorsCount, place.m_fullName};
    switch (ctx.GetPlaceKind(place.m_id))
    {
    case Kind::State:
    {
      auto & best = states.try_emplace(key, place.m_relevance).first->second;
      best = std::max(best, place.m_relevance);
      break;
    }
    case Kind::City:
    {
      auto & best = cities.try_emplace(key, &place).first->second;
      if (best->m_relevance < place.m_relevance)
        best = &place;
      break;
    }
    case Kind::Other: break;
    }
  }

  // Above the rounding of a relevance of the full name bonuses (2^35: 8e-6), far below a step of a rank (0.05).
  double constexpr kAboveState = 1e-3;
  for (auto const & [key, city] : cities)
    if (auto const it = states.find(key); it != states.end() && city->m_relevance <= it->second)
      city->m_relevance = it->second + kAboveState;
}

}  // namespace search::v2
