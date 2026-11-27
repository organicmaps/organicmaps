#include "testing/testing.hpp"

#include "search-v2/house_set.hpp"
#include "search-v2/ids_set.hpp"
#include "search-v2/samples_generator.hpp"
#include "search-v2/search_result.hpp"
#include "search-v2/search_set.hpp"
#include "search-v2/world_places.hpp"

#include "base/cancellable.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace search_v2_tests
{
namespace
{
class SpatialContext : public search::v2::SearchContext
{
public:
  SpatialContext() : SearchContext(search::v2::SettingsHandle(search::v2::GetBuiltinSettings())) {}

  PointT GetCenter(search::v2::Type, CommonID) const override { return {}; }
  std::string GetName(search::v2::Type, CommonID) const override { return {}; }
  search::v2::PlaceID GetPlace(search::v2::Type, CommonID) const override { return search::v2::kInvalidPlaceID; }
  uint32_t GetRank(search::v2::Type, CommonID) const override { return 0; }
  std::string GetPoiHN(search::v2::PoiID, std::string const *) const override { return {}; }
  search::v2::StreetID GetPoiStreet(search::v2::PoiID) const override { return search::v2::kInvalidStreetID; }
  std::vector<PointT> GetStreetGeometry(search::v2::StreetID) const override { return {}; }
  RectT GetStreetBounds(search::v2::StreetID) const override { return {}; }
  double GetStreetDistance(search::v2::StreetID, PointT const &) const override { return 0; }
  search::v2::RegionID GetPlaceRegion(search::v2::PlaceID) const override { return search::v2::kInvalidRegionID; }
  ParentsVectorT GetParents(search::v2::Type, ItemT const &, LangsT const &) const override { return {}; }

protected:
  void ForEachInRectsImpl(search::v2::Type type, std::vector<RectT> const & rects, IdFnT && fn) const override
  {
    for (auto const & rect : rects)
      ForEachImpl(type, rect, [&](CommonID id) { fn(id); });
  }

  void ForEachImpl(search::v2::Type type, RectT const & rect, IdFnT && fn) const override
  {
    if (type == search::v2::Type::STREET)
    {
      if (rect.IsPointInside({0.0, 0.0}))
        fn(123);
      if (rect.IsPointInside({2.0, 2.0}))
        fn(7);
    }
    else if (type == search::v2::Type::POI)
    {
      // Native spatial enumeration need not be sorted and may repeat feature IDs.
      fn(std::numeric_limits<uint32_t>::max() - 1);
      fn(9);
      fn(std::numeric_limits<uint32_t>::max() - 1);
    }
  }
};
class CandidateSet : public search::v2::FinalSet
{
public:
  CandidateSet(search::v2::SearchContext const & context, Data ids) : FinalSet(0, context) { m_IDs.swap(ids); }

  using FinalSet::FilterFeatureIds;
  void Load() override {}
  search::v2::Type GetResultType() const override { return search::v2::Type::POI; }
  CandidateSet * MakeCopy(Data & ids) const override { return new CandidateSet(m_ctx, ids); }
};

// One non-empty candidate set of the given predicate.
class PredicateSet : public search::v2::FinalSet
{
public:
  PredicateSet(size_t tokenIdx, search::v2::SearchContext const & context, search::v2::PredicateT predicate)
    : FinalSet(tokenIdx, context)
  {
    m_predicateId = predicate;
    m_IDs(Data::value_type(0, 0));
    m_loaded = true;
  }

  void Load() override {}
  search::v2::Type GetResultType() const override { return search::v2::Type::POI; }
  PredicateSet * MakeCopy(Data &) const override { return new PredicateSet(m_tokenIdx, m_ctx, m_predicateId); }
};

// Gives every query token its fixed predicates, with the rank priorities of SearchFull.
class FixedPredicates : public search::v2::PredicateGen
{
public:
  using PredicateT = search::v2::PredicateT;

  FixedPredicates(search::v2::SearchContext const & context, std::vector<std::vector<PredicateT>> predicates)
    : m_context(context)
    , m_predicates(std::move(predicates))
  {}

  // One predicate for a token.
  FixedPredicates(search::v2::SearchContext const & context, std::vector<PredicateT> const & predicates)
    : m_context(context)
  {
    for (auto const predicate : predicates)
      m_predicates.push_back({predicate});
  }

  std::vector<search::v2::SearchSetPtr> ProcessToken(size_t tokenIdx) override
  {
    std::vector<search::v2::SearchSetPtr> result;
    for (auto const predicate : m_predicates[tokenIdx])
      if (predicate == PredicateT::HOUSE)
        result.push_back(std::make_shared<search::v2::HouseSet>(tokenIdx, m_context));
      else
        result.push_back(std::make_shared<PredicateSet>(tokenIdx, m_context, predicate));
    return result;
  }

  uint8_t GetIntersectPriority(PredicateT predicate) const override { return static_cast<uint8_t>(predicate); }

  uint8_t GetRankPriority(PredicateT predicate) const override
  {
    switch (predicate)
    {
    case PredicateT::POSTCODE: return 6;
    case PredicateT::HOUSE: return 5;
    case PredicateT::STATE: return 4;
    case PredicateT::PLACE: return 3;
    case PredicateT::STREET: return 2;
    case PredicateT::POI: return 1;
    default: return 0;
    }
  }

  uint64_t GetIntersectionComplexity(PredicateT, uint64_t a, PredicateT, uint64_t b) const override { return a + b; }

private:
  search::v2::SearchContext const & m_context;
  std::vector<std::vector<PredicateT>> m_predicates;
};

// Predicates of every generated sample in the intersection order, like "pl post st".
std::vector<std::string> GetSamples(search::v2::SearchContext & context,
                                    std::vector<search::v2::PredicateT> const & predicates)
{
  FixedPredicates generator(context, predicates);
  search::v2::SamplesGenerator samples(generator, context);
  TEST(samples.PrepareSamples(), ());

  std::vector<std::string> result;
  search::v2::SamplesGenerator::SampleT sample;
  std::pair<uint32_t, int> rank;
  search::v2::SearchResult::Parse parse;
  while (samples.GetSample(sample, rank, parse))
  {
    std::string names;
    for (auto const & set : sample)
    {
      if (!names.empty())
        names += ' ';
      switch (set->GetPredicateId())
      {
      case search::v2::PredicateT::PLACE: names += "pl"; break;
      case search::v2::PredicateT::POSTCODE: names += "post"; break;
      case search::v2::PredicateT::STREET: names += "st"; break;
      default: names += "?"; break;
      }
    }
    result.push_back(std::move(names));
  }
  std::sort(result.begin(), result.end());
  return result;
}
}  // namespace

UNIT_TEST(SearchV2_ZeroHouseNumber)
{
  using namespace search::v2;
  SpatialContext context;
  for (auto const query : {"Queer Street 0 ", "Queer Street 0"})
  {
    TEST(context.m_tokenizer.Set(query), (query));
    TEST_EQUAL(context.m_tokenizer.GetCount(), 3, (query));
    HouseSet house(2, context);
    TEST_EQUAL(house.EstimateComplexity(), 1, (query));
    TEST_EQUAL(house.MatchErrors("0"), 0, (query));
    TEST(!house.IsMatch("1"), (query));
    TEST_EQUAL(house.IsMatch("01"), context.m_tokenizer.IsPrefix(2), (query));
  }

  TEST(context.m_tokenizer.Set("0a "), ());
  HouseSet house(0, context);
  TEST_EQUAL(house.EstimateComplexity(), 1, ());
  TEST_EQUAL(house.MatchErrors("0a"), 0, ());
  TEST(!house.IsMatch("0"), ());

  // Accepting a leading zero must retain the validity check for digit-prefixed words,
  // complete or typed up to here.
  for (auto const query : {"0th ", "5th ", "125th ", "0th", "5th", "125th", "5stree"})
  {
    TEST(context.m_tokenizer.Set(query), (query));
    HouseSet ordinal(0, context);
    TEST_EQUAL(ordinal.EstimateComplexity(), 0, (query));
    TEST(!ordinal.IsMatch("0"), (query));
    TEST(!ordinal.IsMatch("5"), (query));
  }

  // An unfinished building part is dropped like a complete one.
  for (auto const query : {"39 строе", "39 строение ", "39строе"})
  {
    TEST(context.m_tokenizer.Set(query), (query));
    std::vector<strings::UniString> tokens;
    context.m_tokenizer.ForEachToken([&](strings::UniString const & token) { tokens.push_back(token); });
    hn::QueryParse const parse(context.m_settings, tokens, context.m_tokenizer.IsPrefix(tokens.size() - 1));
    TEST(parse.IsValid(), (query));
    TEST_EQUAL(parse.Match(context.m_settings, "39"), 0, (query));
  }
}

UNIT_TEST(SearchV2_PrefixedHouseNumber)
{
  using namespace search::v2;
  SpatialContext context;
  for (auto const query : {"Зеленоград к334 ", "Зеленоград к334"})
  {
    TEST(context.m_tokenizer.Set(query), (query));
    TEST_EQUAL(context.m_tokenizer.GetCount(), 2, (query));
    HouseSet house(1, context);
    TEST_EQUAL(house.EstimateComplexity(), 1, (query));
    TEST_EQUAL(house.MatchErrors("к334"), 0, (query));
    TEST_EQUAL(house.MatchErrors("334"), 0, (query));
    TEST(!house.IsMatch("к335"), (query));
  }
  for (auto const query : {"к33 ", "к33"})
  {
    TEST(context.m_tokenizer.Set(query), (query));
    HouseSet house(0, context);
    TEST_EQUAL(house.EstimateComplexity(), 1, (query));
    TEST_EQUAL(house.IsMatch("к334"), context.m_tokenizer.IsPrefix(0), (query));
  }
  for (auto const query : {"к334а ", "корпус334а "})
  {
    TEST(context.m_tokenizer.Set(query), (query));
    HouseSet house(0, context);
    TEST_EQUAL(house.EstimateComplexity(), 1, (query));
    TEST_EQUAL(house.MatchErrors("334а"), 0, (query));
    TEST(!house.IsMatch("334"), (query));
  }

  // A house without the building part number of the query, after the house with it.
  for (auto const query : {"115к2 ", "115к2", "115 корпус 2 "})
  {
    TEST(context.m_tokenizer.Set(query), (query));
    std::vector<strings::UniString> tokens;
    for (size_t i = 0; i < context.m_tokenizer.GetCount(); ++i)
      tokens.push_back(context.m_tokenizer.GetToken(i));
    HouseSet merged(0, context, tokens, context.m_tokenizer.IsPrefix(context.m_tokenizer.GetCount() - 1));
    TEST_EQUAL(merged.MatchErrors("115к2"), 0, (query));
    TEST_EQUAL(merged.MatchErrors("115"), 2, (query));
    TEST(!merged.IsMatch("115к1"), (query));
    TEST(!merged.IsMatch("116"), (query));
  }

  // A leading letter or unknown word must not be dropped to resurrect house 334.
  for (auto const query : {"a334 ", "a334", "foo334 ", "foo334", "улица334 ", "кfoo334 ", "литв334 ", "корпус"})
  {
    TEST(context.m_tokenizer.Set(query), (query));
    HouseSet house(0, context);
    TEST_EQUAL(house.EstimateComplexity(), 0, (query));
    TEST(!house.IsMatch("334"), (query));
  }
}

UNIT_TEST(SearchV2_HouseNumberPartsAfterPrefixGate)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  auto const check = [&](std::vector<std::string> const & tokens, bool prefix, std::string const & hn, uint8_t errors)
  {
    std::vector<strings::UniString> normalized;
    for (auto const & token : tokens)
      normalized.push_back(strings::MakeUniString(token));
    hn::QueryParse const parsed(settings, normalized, prefix);
    TEST(parsed.IsValid(), (tokens));
    TEST_EQUAL(parsed.Match(settings, hn), errors, (tokens, prefix, hn));
  };
  check({"334"}, false, "к334", 0);
  check({"к334"}, false, "330-340", 1);
  check({"16", "к2", "литв"}, false, "16 корпус 2 литера в", 0);
  check({"16", "к2", "литв"}, false, "16 корпус 3 литера в", hn::kNoMatch);
  check({"16", "к2"}, true, "16 корпус 23", 0);
  check({"84", "07"}, false, "84-07", 0);
  check({"84", "07"}, false, "70-90", hn::kNoMatch);
  check({"7"}, false, "5-9", 1);
  check({"17"}, false, "63/17", 1);
}

// A range is joined by a dash of any kind, like by '-': the en dash of "12–14", the em dash, the minus sign. Its first
// and last numbers are the house itself, a number inside is an interpretation of it (1 error). The ends of one parity
// are one side of the street, like an even or odd interpolation.
UNIT_TEST(SearchV2_HouseNumberRangeDashes)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  auto const check = [&](std::vector<std::string> const & tokens, std::string const & hn, uint8_t errors)
  {
    std::vector<strings::UniString> normalized;
    for (auto const & token : tokens)
      normalized.push_back(strings::MakeUniString(token));
    hn::QueryParse const parsed(settings, normalized, false /* prefix */);
    TEST(parsed.IsValid(), (tokens));
    TEST_EQUAL(parsed.Match(settings, hn), errors, (tokens, hn));
  };
  for (auto const * range : {"12-16", "12–16", "12—16", "12 – 16", "12−16", "12‐16"})
  {
    check({"12"}, range, 0);
    check({"14"}, range, 1);
    check({"16"}, range, 0);
    check({"13"}, range, hn::kNoMatch);
    check({"12", "16"}, range, 0);
    check({"18"}, range, hn::kNoMatch);
  }
  // Ends of two parities have every number.
  check({"13"}, "12–15", 1);
  check({"14"}, "12–15", 1);
  check({"15"}, "12–15", 0);
  // A letter of the query is another house of the last number, inside the range.
  check({"16", "а"}, "12–16", 1);
  // Another first digit: the quick check of a range before the parse.
  check({"7"}, "5–9", 1);
  check({"7"}, "5—9", 1);
  check({"9"}, "5—9", 0);
  check({"8"}, "5—9", hn::kNoMatch);
  // A dashed literal stays one ("84-07" of Queens), and a letter makes no range.
  check({"84", "07"}, "84–07", 0);
  check({"80"}, "84–07", hn::kNoMatch);
  check({"11"}, "10–12а", hn::kNoMatch);
}

// A list of house numbers ("12;16") is the house of every number of it, and of no number between them. A range in a
// list is matched like a range alone.
UNIT_TEST(SearchV2_HouseNumberLists)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  auto const check = [&](std::string const & number, std::string const & hn, uint8_t errors)
  {
    hn::QueryParse const parsed(settings, {strings::MakeUniString(number)}, false /* prefix */);
    TEST(parsed.IsValid(), (number));
    TEST_EQUAL(parsed.Match(settings, hn), errors, (number, hn));
  };
  for (auto const * list : {"12;16", "12,16", "12, 16", "12+16", "12|16"})
  {
    check("12", list, 0);
    check("16", list, 0);
    for (auto const * number : {"13", "14", "15", "17"})
      check(number, list, hn::kNoMatch);
  }
  check("12", "12;14-18", 0);
  check("14", "12;14-18", 0);
  check("16", "12;14-18", 1);
  check("18", "12;14-18", 0);
  check("15", "12;14-18", hn::kNoMatch);
}

// The ranks of the samples of a query by their parse, a letter of the predicate for every token, '-' for a left
// out one.
std::map<std::string, uint32_t> GetSampleRanks(search::v2::SearchContext & context, std::string const & query,
                                               std::vector<std::vector<search::v2::PredicateT>> predicates)
{
  using namespace search::v2;
  TEST(context.m_tokenizer.Set(query), (query));
  FixedPredicates generator(context, std::move(predicates));
  SamplesGenerator samples(generator, context);
  TEST(samples.PrepareSamples(), (query));

  std::map<std::string, uint32_t> ranks;
  SamplesGenerator::SampleT sample;
  std::pair<uint32_t, int> rank;
  SearchResult::Parse parse;
  while (samples.GetSample(sample, rank, parse))
  {
    std::string key;
    for (auto const predicate : parse)
      key += predicate == PredicateT::COUNT ? '-' : "SPZTNCH?"[static_cast<size_t>(predicate)];
    ranks[key] = rank.first;
  }
  return ranks;
}

UNIT_TEST(SearchV2_HouseNumberNextToStreet)
{
  using namespace search::v2;
  using P = PredicateT;
  SpatialContext context;

  // "2" of the allotment "СНТ «Дружный-2»" is not the house 2 of the street before "снт дружный".
  auto ranks = GetSampleRanks(context, "северная аллея снт дружный 2 ",
                              {{P::STREET}, {P::STREET}, {P::POI, P::PLACE}, {P::PLACE}, {P::PLACE, P::HOUSE}});
  TEST_LESS(ranks.at("TTNPH"), ranks.at("TTPPP"), ());

  // A house number next to the street is an address, with a left out word between them too.
  auto const next =
      GetSampleRanks(context, "северная аллея 2 дружный ", {{P::STREET}, {P::STREET}, {P::HOUSE}, {P::PLACE}});
  auto const apart =
      GetSampleRanks(context, "северная аллея дружный 2 ", {{P::STREET}, {P::STREET}, {P::PLACE}, {P::HOUSE}});
  TEST_GREATER(next.at("TTHP"), apart.at("TTPH"), ());
  // A street type may be left out.
  auto const word = GetSampleRanks(context, "северная аллея улица 2 дружный ",
                                   {{P::STREET}, {P::STREET}, {P::STREET}, {P::HOUSE}, {P::PLACE}});
  TEST_EQUAL(word.at("TT-HP"), next.at("TTHP"), ());
}

UNIT_TEST(SearchV2_LongAddressSampleRank)
{
  using namespace search::v2;
  SpatialContext context;
  // The longest query: the house number boost of 9 address tokens exceeds the rank range.
  TEST(context.m_tokenizer.Set("8001 8002 8003 8004 8005 8006 8007 8008 8009 5 "), ());
  TEST_EQUAL(context.m_tokenizer.GetCount(), Tokenizer::kMaxTokens, ());

  std::vector<PredicateT> predicates(Tokenizer::kMaxTokens, PredicateT::POSTCODE);
  predicates.back() = PredicateT::HOUSE;
  FixedPredicates generator(context, predicates);
  SamplesGenerator samples(generator, context);
  TEST(samples.PrepareSamples(), ());

  SamplesGenerator::SampleT sample;
  std::pair<uint32_t, int> rank;
  SearchResult::Parse parse;
  size_t count = 0;
  // The ranks of the samples with the house number by the count of their tokens.
  std::map<size_t, std::set<uint32_t>> ranks;
  while (samples.GetSample(sample, rank, parse))
  {
    ++count;
    if (rank.second < 0)
      continue;
    TEST_EQUAL(rank.second, 9, ());
    ranks[sample.size()].insert(rank.first);
  }
  // Every token is either matched or skipped; all skipped is not a sample.
  TEST_EQUAL(count, 1023, ());
  // The complete sample saturates. Any postcode may be left out for the same rank, which is below the
  // saturation, and fewer tokens rank lower.
  TEST_EQUAL(ranks[10], std::set<uint32_t>{std::numeric_limits<uint32_t>::max()}, ());
  TEST_EQUAL(ranks[9].size(), 1, ());
  for (size_t size = 9; size > 1; --size)
  {
    TEST(!ranks[size].empty() && !ranks[size - 1].empty(), (size));
    TEST_LESS(*ranks[size - 1].rbegin(), *ranks[size].begin(), (size));
  }

  // A longer query is cut by the tokenizer.
  TEST(context.m_tokenizer.Set("8001 8002 8003 8004 8005 8006 8007 8008 8009 5 8011 8012 "), ());
  TEST_EQUAL(context.m_tokenizer.GetCount(), Tokenizer::kMaxTokens, ());
  TEST(samples.PrepareSamples(), ());
}

UNIT_TEST(SearchV2_ContinuousSamples)
{
  using namespace search::v2;
  using Samples = std::vector<std::string>;
  auto constexpr kPlace = PredicateT::PLACE;
  auto constexpr kPostcode = PredicateT::POSTCODE;
  auto constexpr kStreet = PredicateT::STREET;

  SpatialContext context;
  TEST(context.m_tokenizer.Set("a1 b2 c3 d4 "), ());

  // A postcode may split a place; without the (optional) postcode the place tokens are adjacent anyway.
  TEST_EQUAL(GetSamples(context, {kPlace, kPostcode, kPlace, kStreet}), (Samples{"pl pl post st", "pl pl st"}), ());
  // A street splits the place, with or without a postcode after it.
  TEST(GetSamples(context, {kPlace, kStreet, kPostcode, kPlace}).empty(), ());
  TEST(GetSamples(context, {kPlace, kStreet, kPlace, kPostcode}).empty(), ());
  // A place splits two postcodes: only one of them is used.
  TEST_EQUAL(GetSamples(context, {kPostcode, kPlace, kPostcode, kStreet}),
             (Samples{"pl post st", "pl post st", "pl st"}), ());
}

// Representative samples of the walk: a house number or a postcode may be left out, a predicate goes without a gap
// (a postcode right after a place is taken for the place), and a sample has three house numbers at most.
UNIT_TEST(SearchV2_SamplesOfMixedPredicates)
{
  using namespace search::v2;
  using P = PredicateT;
  auto constexpr kLeftOut = P::COUNT;

  SpatialContext context;
  TEST(context.m_tokenizer.Set("11 22 33 44 qwerty asdfgh 55 "), ());
  std::vector<std::vector<P>> const predicates = {{P::HOUSE, P::POSTCODE, P::POI},
                                                  {P::HOUSE, P::STREET, P::PLACE},
                                                  {P::HOUSE, P::POSTCODE, P::STREET, P::POI},
                                                  {P::HOUSE, P::PLACE, P::STATE},
                                                  {P::STREET, P::POI, P::PLACE, P::CATEGORY},
                                                  {P::PLACE, P::POSTCODE, P::STATE, P::CATEGORY},
                                                  {P::HOUSE, P::STREET, P::POI, P::POSTCODE}};
  TEST_EQUAL(context.m_tokenizer.GetCount(), predicates.size(), ());

  FixedPredicates generator(context, predicates);
  SamplesGenerator samples(generator, context);
  TEST(samples.PrepareSamples(), ());

  std::vector<SearchResult::Parse> generated;
  SamplesGenerator::SampleT sample;
  std::pair<uint32_t, int> rank;
  SearchResult::Parse parse;
  while (samples.GetSample(sample, rank, parse))
    generated.push_back(parse);
  auto const has = [&](SearchResult::Parse const & expected)
  { return std::find(generated.begin(), generated.end(), expected) != generated.end(); };

  TEST(has({P::HOUSE, P::HOUSE, P::HOUSE, kLeftOut, P::STREET, P::PLACE, kLeftOut}), ());
  TEST(has({kLeftOut, P::PLACE, P::POSTCODE, P::PLACE, P::CATEGORY, P::CATEGORY, kLeftOut}), ());
  // Four house numbers.
  TEST(!has({P::HOUSE, P::HOUSE, P::HOUSE, P::HOUSE, P::STREET, P::PLACE, kLeftOut}), ());
  // A POI after a street.
  TEST(!has({P::POI, P::STREET, P::POI, kLeftOut, P::CATEGORY, P::CATEGORY, kLeftOut}), ());

  // A cancelled query stops the walk.
  base::Cancellable cancellable;
  generator.m_cancellable = &cancellable;
  TEST(samples.PrepareSamples(), ());
  cancellable.Cancel();
  TEST(!samples.PrepareSamples(), ());
}

// Equal tokens of a query share their sets, and every one of them is a token of a sample.
UNIT_TEST(SearchV2_SamplesOfEqualTokens)
{
  using namespace search::v2;
  using P = PredicateT;

  SpatialContext context;
  TEST(context.m_tokenizer.Set("qwerty qwerty qwerty "), ());
  FixedPredicates generator(context, std::vector<std::vector<P>>(3, {P::POI, P::STREET}));
  SamplesGenerator samples(generator, context);
  TEST(samples.PrepareSamples(), ());

  std::vector<SearchResult::Parse> generated;
  SamplesGenerator::SampleT sample;
  std::pair<uint32_t, int> rank;
  SearchResult::Parse parse;
  while (samples.GetSample(sample, rank, parse))
  {
    TEST_EQUAL(sample.size(), 3, ());
    // Every token has its own set, which knows the token: the cache keeps one set of a token text.
    std::set<size_t> positions;
    for (auto const & set : sample)
      positions.insert(set->GetTokenIdx());
    TEST_EQUAL(positions, (std::set<size_t>{0, 1, 2}), (parse));
    generated.push_back(parse);
  }
  std::sort(generated.begin(), generated.end());
  // All but "poi st poi" and "st poi st".
  std::vector<SearchResult::Parse> const expected = {{P::STREET, P::STREET, P::STREET}, {P::STREET, P::STREET, P::POI},
                                                     {P::STREET, P::POI, P::POI},       {P::POI, P::STREET, P::STREET},
                                                     {P::POI, P::POI, P::STREET},       {P::POI, P::POI, P::POI}};
  TEST(generated == expected, (generated.size()));
}

// The tokens which a parse takes for the name of a result are the query of its full-name signal.
UNIT_TEST(SearchV2_FullNameOfParse)
{
  using namespace search::v2;
  using P = PredicateT;

  // Names the features by their ids.
  class NamedContext : public SpatialContext
  {
  public:
    std::string GetName(Type, CommonID id) const override { return m_names[id]; }
    std::vector<std::string> m_names = {"Tower", "Tower Annex", "London Tower"};
  };
  NamedContext context;
  TEST(context.m_tokenizer.Set("tower london "), ());

  auto const relevance = [&]<class Result>(Result result, uint32_t id, SearchResult::Parse const & parse)
  {
    result.m_id = id;
    result.m_relevance = 0;
    result.m_distance = 5000;
    SearchResult::PreResult const pre{
        .m_id = id, .m_relevance = 0, .m_cellDistance = 0, .m_errorsCount = 0, .m_hnIndex = -1};
    result.Calc(pre, parse, context);
    return result.m_relevance;
  };
  // A full name is above any sample, a name of the whole query counts twice: the relevance is too big for a
  // finer tolerance.
  double constexpr kFullNameBonus = static_cast<double>(SearchResult::kFullNameBonus);
  double constexpr kWholeQueryBonus = 2 * kFullNameBonus;
  double constexpr kFullNameEps = 1e-5;
  double constexpr kMatchedToken = 4.0;
  using Poi = SearchResult::Poi;

  // "london" is the place of the POI: "tower" is the whole name of the first one only.
  SearchResult::Parse const inPlace{P::POI, P::PLACE};
  TEST_ALMOST_EQUAL_ABS(relevance(Poi(), 0, inPlace) - relevance(Poi(), 1, inPlace), kFullNameBonus, kFullNameEps, ());
  TEST_ALMOST_EQUAL_ABS(relevance(Poi(), 2, inPlace) - relevance(Poi(), 1, inPlace), kMatchedToken, 1e-9, ());

  // Both tokens name the POI: they are the whole name of the last one only, and the whole query.
  SearchResult::Parse const name{P::POI, P::POI};
  TEST_ALMOST_EQUAL_ABS(relevance(Poi(), 0, name), relevance(Poi(), 1, name), 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(relevance(Poi(), 2, name) - relevance(Poi(), 1, name), kWholeQueryBonus + kMatchedToken,
                        kFullNameEps, ());

  // A category or a left out token is not a part of the name.
  for (auto const & parse : {SearchResult::Parse{P::POI, P::CATEGORY}, SearchResult::Parse{P::POI, P::COUNT}})
    TEST_ALMOST_EQUAL_ABS(relevance(Poi(), 0, parse) - relevance(Poi(), 1, parse), kFullNameBonus, kFullNameEps, ());
  // No token names the POI.
  SearchResult::Parse const category{P::CATEGORY, P::PLACE};
  TEST_ALMOST_EQUAL_ABS(relevance(Poi(), 0, category), relevance(Poi(), 1, category), 1e-9, ());

  // A street and a place take the tokens of their own predicates.
  using Street = SearchResult::Street;
  SearchResult::Parse const streetInPlace{P::STREET, P::PLACE};
  TEST_ALMOST_EQUAL_ABS(relevance(Street(), 0, streetInPlace) - relevance(Street(), 1, streetInPlace), kFullNameBonus,
                        kFullNameEps, ());
  TEST_ALMOST_EQUAL_ABS(relevance(Street(), 0, inPlace), relevance(Street(), 1, inPlace), 1e-9, ());
  // The state of a place tells where it is: "tower" is the whole name of the first place. Without places the
  // tokens of the states are the name.
  using Place = SearchResult::Place;
  SearchResult::Parse const placeInState{P::PLACE, P::STATE};
  TEST_ALMOST_EQUAL_ABS(relevance(Place(), 0, placeInState) - relevance(Place(), 1, placeInState), kFullNameBonus,
                        kFullNameEps, ());
  TEST_ALMOST_EQUAL_ABS(relevance(Place(), 2, placeInState) - relevance(Place(), 1, placeInState), kMatchedToken, 1e-9,
                        ());
  SearchResult::Parse const states{P::STATE, P::STATE};
  TEST_ALMOST_EQUAL_ABS(relevance(Place(), 2, states) - relevance(Place(), 1, states), kWholeQueryBonus + kMatchedToken,
                        kFullNameEps, ());
  TEST_ALMOST_EQUAL_ABS(relevance(Place(), 0, streetInPlace), relevance(Place(), 1, streetInPlace), 1e-9, ());

  // The name alone is the whole query.
  TEST(context.m_tokenizer.Set("tower "), ());
  SearchResult::Parse const alone{P::POI};
  TEST_ALMOST_EQUAL_ABS(relevance(Poi(), 0, alone) - relevance(Poi(), 1, alone), kWholeQueryBonus, kFullNameEps, ());

  // The tokens of a place itself are counted alike, for the parse which names it best: "york" of "new york ny"
  // is a token of the city.
  TEST_EQUAL(SearchResult::GetOwnTokens({P::PLACE, P::PLACE, P::STATE}, Type::PLACE), 2, ());
  TEST_EQUAL(SearchResult::GetOwnTokens({P::PLACE, P::STATE, P::STATE}, Type::PLACE), 1, ());
  TEST_EQUAL(SearchResult::GetOwnTokens({P::STATE, P::STATE, P::COUNT}, Type::PLACE), 2, ());
}

// A token which the query repeats for the name of a place is in a name of the place as many times.
UNIT_TEST(SearchV2_RepeatedNameTokens)
{
  using namespace search::v2;
  using P = PredicateT;

  // Names the features by their ids.
  class NamedContext : public SpatialContext
  {
  public:
    std::string GetName(Type, CommonID id) const override { return m_names[id]; }
    std::vector<std::string> m_names = {"New York", "Baden-Baden"};
  };
  NamedContext context;

  TEST(context.m_tokenizer.Set("new york new york "), ());
  SearchResult::Parse const twice{P::PLACE, P::PLACE, P::PLACE, P::PLACE};
  // The city in its state: the tokens of the state are not ones of the name of the city.
  SearchResult::Parse const inState{P::PLACE, P::PLACE, P::STATE, P::STATE};
  TEST(SearchResult::HasRepeatedNameTokens(context, twice, Type::PLACE), ());
  TEST(!SearchResult::HasRepeatedNameTokens(context, inState, Type::PLACE), ());
  TEST(!SearchResult::HasNameTokens(context, Type::PLACE, 0, twice), ());
  TEST(SearchResult::HasNameTokens(context, Type::PLACE, 0, inState), ());

  TEST(context.m_tokenizer.Set("baden baden "), ());
  SearchResult::Parse const baden{P::PLACE, P::PLACE};
  TEST(SearchResult::HasRepeatedNameTokens(context, baden, Type::PLACE), ());
  TEST(SearchResult::HasNameTokens(context, Type::PLACE, 1, baden), ());
  TEST(!SearchResult::HasNameTokens(context, Type::PLACE, 0, baden), ());
}

UNIT_TEST(SearchV2_LocalFeatureIdWithErrors)
{
  using namespace search::v2::idset;
  using Value = IdValue<uint32_t>;
  TEST_EQUAL(sizeof(Value), sizeof(uint32_t), ());
  TEST(Value().IsEmpty(), ());
  for (uint32_t const id : {0U, 1U, 1U << 24, kMaxId})
  {
    Value value(id, 2);
    TEST(!value.IsEmpty(), (id));
    TEST_EQUAL(value.Get(), id, ());
    TEST_EQUAL(value.GetErrors(), 2, ());
    value.AddErrors(Errors(1));
    TEST_EQUAL(value.GetErrors(), 3, ());
    value.AddErrors(Errors(255));
    TEST_EQUAL(value.GetErrors(), kErrorsMask, ());
    TEST_EQUAL(value.Get(), id, ());
    TEST_EQUAL(Value(id, 255).GetErrors(), kErrorsMask, ());
  }

  uint32_t constexpr kHighId = (1U << 24) + 9;
  VectorWithErrors<uint32_t> values;
  values(Value(kHighId, 5));
  values(Value(9, 2));
  values(Value(kHighId, 1));
  values.Normalize();
  TEST_EQUAL(values.size(), 2, ());
  auto it = values.begin();
  TEST_EQUAL(it->Get(), 9, ());
  ++it;
  TEST_EQUAL(it->Get(), kHighId, ());
  TEST_EQUAL(it->GetErrors(), 1, ());

  Vector<uint32_t> filter;
  filter(kHighId);
  filter.Normalize();
  VectorWithErrors<uint32_t> intersection;
  ForEachIntersection(values, filter, intersection);
  TEST_EQUAL(intersection.size(), 1, ());
  TEST_EQUAL(intersection.begin()->Get(), kHighId, ());
  TEST_EQUAL(intersection.begin()->GetErrors(), 1, ());
}

// The errors of a match keep their kinds, the signals of the ranking: the typos of the names, a place nearby and
// the structural ones, like an interpretation of a house number. Their count orders the matches of an ID, then
// the places nearby: of two matches with as many errors the one of the links stays.
UNIT_TEST(SearchV2_ErrorKinds)
{
  using namespace search::v2::idset;
  using Value = IdValue<uint32_t>;
  auto const check = [](Value value, uint8_t count, uint8_t typos, uint8_t nearby, uint8_t structural)
  {
    auto const errors = value.GetErrorKinds();
    TEST_EQUAL(value.GetErrors(), count, (errors));
    TEST_EQUAL(errors.GetCount(), count, (errors));
    TEST_EQUAL(errors.GetTypos(), typos, (errors));
    TEST_EQUAL(errors.GetNearby(), nearby, (errors));
    TEST_EQUAL(errors.GetStructural(), structural, (errors));
  };

  // A street of two typos in a place nearby, and its house by an interpretation of the number.
  Value street(3, 2);
  street.AddNearby(1);
  check(street, 3, 2, 1, 0);
  Value house(9, 0);
  house.AddErrors(street.GetErrorKinds());
  house.AddStructural(1);
  TEST_EQUAL(house.Get(), 9, ());
  check(house, 4, 2, 1, 1);

  // The count and its kinds saturate, the ID stays.
  Value many(kMaxId, 255);
  check(many, kErrorsMask, kErrorsMask, 0, 0);
  many.AddNearby(255);
  many.AddStructural(255);
  TEST_EQUAL(many.GetErrors(), kErrorsMask, ());
  TEST_EQUAL(many.GetErrorKinds().GetNearby(), kErrorKindMask, ());
  TEST_EQUAL(many.GetErrorKinds().GetStructural(), kErrorKindMask, ());
  TEST_EQUAL(many.Get(), kMaxId, ());

  // A name with a typo in its place by a link, the same name without a typo in a place nearby, and with two typos.
  Value nearby(5, 0);
  nearby.AddNearby(1);
  TEST(Value(5, 1).GetErrorKinds() < nearby.GetErrorKinds(), ());
  VectorWithErrors<uint32_t> values;
  values(Value(5, 2));
  values(nearby);
  values(Value(5, 1));
  values.Normalize();
  TEST_EQUAL(values.size(), 1, ());
  check(*values.begin(), 1, 1, 0, 0);

  // Fewer errors go before fewer places nearby.
  values.clear();
  values(Value(5, 2));
  values(nearby);
  values.Normalize();
  TEST_EQUAL(values.size(), 1, ());
  check(*values.begin(), 1, 0, 1, 0);
}

UNIT_TEST(SearchV2_PostingsMembership)
{
  using namespace search::v2;
  uint32_t constexpr kHighId = (1U << 24) + 9;
  CandidateSet::Data ids;
  ids(idset::IdValue<uint32_t>(9, 2));
  ids(idset::IdValue<uint32_t>(17, 1));
  ids(idset::IdValue<uint32_t>(kHighId, 5));
  ids.Normalize();

  SpatialContext context;
  CandidateSet candidates(context, ids);
  // Feature 17 is still in the postings but has been deleted from the MWM.
  candidates.FilterFeatureIds([](uint32_t id) { return id == 9 || id == kHighId; });
  auto const & result = candidates.Get();
  TEST(result.IsNormalized(), ());
  TEST_EQUAL(result.size(), 2, ());
  TEST_EQUAL(result.begin()->Get(), 9, ());
  TEST_EQUAL(result.begin()->GetErrors(), 2, ());
  TEST_EQUAL((result.begin() + 1)->Get(), kHighId, ());
  TEST_EQUAL((result.begin() + 1)->GetErrors(), 5, ());

  candidates.FilterFeatureIds([](uint32_t) { return false; });
  TEST(candidates.Get().empty(), ());
  TEST(candidates.Get().IsNormalized(), ());
}

// A refined set keeps the candidates of the fewest errors in a copy: the set itself is shared by the samples.
UNIT_TEST(SearchV2_RefineKeepsMinimumErrors)
{
  using namespace search::v2;
  using Value = idset::IdValue<uint32_t>;
  CandidateSet::Data ids;
  ids(Value(13, 1));
  ids(Value(3, 2));
  ids(Value(8, 3));
  ids(Value(5, 1));
  ids.Normalize();

  SpatialContext context;
  CandidateSet candidates(context, ids);
  auto const refined = candidates.Refine({});
  auto const * reduced = dynamic_cast<FinalSet const *>(refined.get());
  TEST(reduced && reduced != &candidates, ());
  TEST(reduced->Get().IsNormalized(), ());
  std::vector<std::pair<uint32_t, uint8_t>> values;
  for (auto const value : reduced->Get())
    values.emplace_back(value.Get(), value.GetErrors());
  TEST_EQUAL(values, (std::vector<std::pair<uint32_t, uint8_t>>{{5, 1}, {13, 1}}), ());
  TEST_EQUAL(candidates.Get().size(), 4, ());
}

// The place name matches keep every token of a query, a token and the prefix of the same letters apart: the World
// search finds them once, the maps which borrow its places take them.
UNIT_TEST(SearchV2_PlaceNameMatchesOfQuery)
{
  using namespace search::v2;
  using Value = idset::IdValue<uint32_t>;
  auto const token = [](char const * s) { return strings::MakeUniString(s); };
  PlaceNameMatches::Data lac, region;
  lac(Value(3, 0));
  lac.Normalize();
  region(Value(7, 1));
  region.Normalize();

  PlaceNameMatches matches;
  TEST(!matches.Find(token("lac"), true /* isToken */), ());
  auto const & kept = matches.Set(token("lac"), true /* isToken */, lac);
  matches.Set(token("region"), true /* isToken */, region);
  TEST(&kept == matches.Find(token("lac"), true /* isToken */), ());
  TEST(!matches.Find(token("lac"), false /* isToken */), ());
  auto const * found = matches.Find(token("region"), true /* isToken */);
  TEST(found && found->size() == 1, ());
  TEST_EQUAL(found->begin()->Get(), 7, ());
  TEST_EQUAL(found->begin()->GetErrors(), 1, ());

  matches.Clear();
  TEST(!matches.Find(token("lac"), true /* isToken */), ());
}

// Of a city and a state named alike, in full and with as many errors, the best city goes right before the best
// state; another city of the name, the names of other errors and the names not in full keep their order.
UNIT_TEST(SearchV2_CityBeforeStateOfItsName)
{
  using namespace search::v2;
  using FullName = SearchResult::FullName;
  using Kind = SearchContext::PlaceKind;

  // Odd ids are states, even ids are cities.
  class PlacesContext : public SpatialContext
  {
  public:
    Kind GetPlaceKind(PlaceID id) const override { return id % 2 == 1 ? Kind::State : Kind::City; }
  };

  auto const place = [](PlaceID id, double relevance, uint8_t errors, FullName fullName)
  {
    SearchResult::Place result;
    result.m_id = id;
    result.m_relevance = relevance;
    result.m_errorsCount = errors;
    result.m_fullName = fullName;
    return result;
  };
  std::vector<SearchResult::Place> places{
      place(1, 100.0, 0, FullName::OfQuery),  // The state.
      place(2, 99.0, 0, FullName::OfQuery),   // Its city.
      place(4, 98.0, 0, FullName::OfQuery),   // A smaller city of the name.
      place(3, 60.0, 1, FullName::OfQuery),   // A state of a typo, above
      place(6, 70.0, 1, FullName::OfParse),   // a city named by a part of the query.
      place(5, 50.0, 0, FullName::No),        // Not in full.
      place(8, 40.0, 0, FullName::No),
      place(9, 10.0, 2, FullName::OfQuery),  // The city is above the state already.
      place(10, 20.0, 2, FullName::OfQuery),
  };
  SearchResult::PutCitiesBeforeStates(places, PlacesContext());

  std::vector<double> relevances;
  for (auto const & p : places)
    relevances.push_back(p.m_relevance);
  TEST_GREATER(relevances[1], 100.0, ());
  TEST_LESS(relevances[1], 100.0 + 0.01, ());
  TEST_EQUAL(relevances[0], 100.0, ());
  TEST_EQUAL(relevances[2], 98.0, ());
  TEST_EQUAL(relevances[3], 60.0, ());
  TEST_EQUAL(relevances[4], 70.0, ());
  TEST_EQUAL(relevances[5], 50.0, ());
  TEST_EQUAL(relevances[6], 40.0, ());
  TEST_EQUAL(relevances[7], 10.0, ());
  TEST_EQUAL(relevances[8], 20.0, ());
}

// A token which only the places of World have may be left out, and any token when the caller asks for it.
UNIT_TEST(SearchV2_SkipTokensOfWorldPlaces)
{
  using namespace search::v2;
  using P = PredicateT;
  using Parses = std::set<std::string>;

  // The places of World only: none of the map.
  class WorldSet : public PredicateSet
  {
  public:
    using PredicateSet::PredicateSet;
    bool HasOwnCandidates() override { return false; }
  };
  // The second token is of the places of World.
  class WorldPredicates : public FixedPredicates
  {
  public:
    explicit WorldPredicates(SearchContext const & context)
      : FixedPredicates(context, std::vector<P>{P::PLACE, P::PLACE})
      , m_context(context)
    {}

    std::vector<SearchSetPtr> ProcessToken(size_t tokenIdx) override
    {
      if (tokenIdx != 1)
        return FixedPredicates::ProcessToken(tokenIdx);
      return {std::make_shared<WorldSet>(tokenIdx, m_context, P::PLACE)};
    }

  private:
    SearchContext const & m_context;
  };

  auto const getParses = [](SearchContext & context, PredicateGen & generator)
  {
    SamplesGenerator samples(generator, context);
    TEST(samples.PrepareSamples(), ());
    Parses parses;
    SamplesGenerator::SampleT sample;
    std::pair<uint32_t, int> rank;
    SearchResult::Parse parse;
    size_t count = 0;
    while (samples.GetSample(sample, rank, parse))
    {
      std::string key;
      for (auto const predicate : parse)
        key += predicate == P::COUNT ? '-' : "SPZTNCH?"[static_cast<size_t>(predicate)];
      parses.insert(key);
      ++count;
    }
    // A sample is taken once, also when it is a sample of several ranges.
    TEST_EQUAL(count, parses.size(), (parses));
    return parses;
  };

  SpatialContext context;
  TEST(context.m_tokenizer.Set("a1 b2 "), ());
  FixedPredicates places(context, std::vector<P>{P::PLACE, P::PLACE});
  TEST_EQUAL(getParses(context, places), (Parses{"PP"}), ());
  context.m_skipAnyToken = true;
  TEST_EQUAL(getParses(context, places), (Parses{"PP", "P-", "-P"}), ());
  context.m_skipAnyToken = false;
  WorldPredicates world(context);
  TEST_EQUAL(getParses(context, world), (Parses{"PP", "P-"}), ());

  // A part of the query is one continuous range of the places: "W C C", "C W W", not "W C W".
  SpatialContext three;
  TEST(three.m_tokenizer.Set("a1 b2 c3 "), ());
  three.m_skipAnyToken = true;
  FixedPredicates threePlaces(three, std::vector<P>{P::PLACE, P::PLACE, P::PLACE});
  TEST_EQUAL(getParses(three, threePlaces), (Parses{"PPP", "PP-", "-PP", "P--", "-P-", "--P"}), ());
  // The other predicates take the whole query only: a POI is no part of a place range.
  FixedPredicates poiOrPlace(context, std::vector<std::vector<P>>{{P::POI, P::PLACE}, {P::PLACE}});
  context.m_skipAnyToken = true;
  TEST_EQUAL(getParses(context, poiOrPlace), (Parses{"NP", "PP", "P-", "-P"}), ());
  context.m_skipAnyToken = false;
  FixedPredicates poiBetween(three, std::vector<P>{P::PLACE, P::POI, P::PLACE});
  TEST_EQUAL(getParses(three, poiBetween), (Parses{"P--", "--P"}), ());
  // The middle token has no candidates of the map: a range of the places leaves it out inside, unless it is a
  // street type, which goes with the other part of the query.
  class OtherMapBetween : public FixedPredicates
  {
  public:
    explicit OtherMapBetween(SearchContext const & context)
      : FixedPredicates(context, std::vector<P>{P::PLACE, P::PLACE, P::PLACE})
      , m_context(context)
    {}

    std::vector<SearchSetPtr> ProcessToken(size_t tokenIdx) override
    {
      if (tokenIdx != 1)
        return FixedPredicates::ProcessToken(tokenIdx);
      return {std::make_shared<WorldSet>(tokenIdx, m_context, P::PLACE)};
    }

  private:
    SearchContext const & m_context;
  };
  OtherMapBetween wordBetween(three);
  TEST_EQUAL(getParses(three, wordBetween), (Parses{"PPP", "PP-", "-PP", "P-P", "P--", "-P-", "--P"}), ());
  SpatialContext street;
  TEST(street.m_tokenizer.Set("a1 street c3 "), ());
  street.m_skipAnyToken = true;
  OtherMapBetween streetBetween(street);
  TEST_EQUAL(getParses(street, streetBetween), (Parses{"PPP", "PP-", "-PP", "P--", "-P-", "--P"}), ());

  // A category of the places is a token of their range ("W W C"), but alone it is not a part of the query: it
  // names no place. A category of the POIs takes the whole query.
  class Qualifier : public PredicateSet
  {
  public:
    using PredicateSet::PredicateSet;
    bool NamesPlace() const override { return true; }
  };
  class QualifierLast : public FixedPredicates
  {
  public:
    explicit QualifierLast(SearchContext const & context)
      : FixedPredicates(context, std::vector<P>{P::PLACE, P::PLACE, P::CATEGORY})
      , m_context(context)
    {}

    std::vector<SearchSetPtr> ProcessToken(size_t tokenIdx) override
    {
      if (tokenIdx != 2)
        return FixedPredicates::ProcessToken(tokenIdx);
      return {std::make_shared<Qualifier>(tokenIdx, m_context, P::CATEGORY)};
    }

  private:
    SearchContext const & m_context;
  };
  QualifierLast qualifier(three);
  TEST_EQUAL(getParses(three, qualifier), (Parses{"PPC", "PP-", "-PC", "P--", "-P-"}), ());
  FixedPredicates poiCategory(three, std::vector<P>{P::PLACE, P::PLACE, P::CATEGORY});
  TEST_EQUAL(getParses(three, poiCategory), (Parses{"PPC", "PP-", "P--", "-P-"}), ());
}

// The results of a category query go by the distance and the rank, whatever their names are.
UNIT_TEST(SearchV2_PureCategoryIgnoresName)
{
  using namespace search::v2;
  using P = PredicateT;

  class NamedContext : public SpatialContext
  {
  public:
    std::string GetName(Type, CommonID id) const override { return m_names[id]; }
    std::vector<std::string> m_names = {"Ice Cream", "Zzz"};
  };
  NamedContext context;
  TEST(context.m_tokenizer.Set("ice cream "), ());

  auto const relevance = [&](uint32_t id, SearchResult::Parse const & parse, bool pureCategory)
  {
    SearchResult::Poi poi;
    poi.m_id = id;
    poi.m_relevance = 0;
    poi.m_distance = 5000;
    SearchResult::PreResult const pre{.m_id = id,
                                      .m_relevance = 0,
                                      .m_cellDistance = 0,
                                      .m_errorsCount = 0,
                                      .m_hnIndex = -1,
                                      .m_pureCategory = pureCategory};
    poi.Calc(pre, parse, context);
    return poi.m_relevance;
  };
  double constexpr kFullNameBonus = static_cast<double>(SearchResult::kFullNameBonus);
  double constexpr kMatchedToken = 4.0;

  SearchResult::Parse const category{P::CATEGORY, P::CATEGORY};
  TEST_ALMOST_EQUAL_ABS(relevance(0, category, true), relevance(1, category, true), 1e-9, ());
  // Not a category query: the name ranks the POI of the sample of the category, and the sample of its name gets
  // the bonus of the whole query.
  TEST_ALMOST_EQUAL_ABS(relevance(0, category, false) - relevance(1, category, false), 2 * kMatchedToken, 1e-9, ());
  SearchResult::Parse const name{P::POI, P::POI};
  TEST_ALMOST_EQUAL_ABS(relevance(0, name, false) - relevance(1, name, false), 2 * kFullNameBonus + 2 * kMatchedToken,
                        1e-5, ());
}

// The samples of a query share the house number of several tokens, and the next query merges its own tokens.
UNIT_TEST(SearchV2_MergedHouseSharedPerQuery)
{
  using namespace search::v2;
  using P = PredicateT;

  SpatialContext context;
  FixedPredicates generator(context, std::vector<P>{P::STREET, P::HOUSE, P::HOUSE});
  SamplesGenerator samples(generator, context);
  // The house numbers of every sample by its parse.
  auto const getHouses = [&](std::string const & query)
  {
    TEST(context.m_tokenizer.Set(query), (query));
    TEST(samples.PrepareSamples(), (query));
    std::map<std::string, std::vector<SearchSetPtr>> houses;
    SamplesGenerator::SampleT sample;
    std::pair<uint32_t, int> rank;
    SearchResult::Parse parse;
    while (samples.GetSample(sample, rank, parse))
    {
      std::string key;
      for (auto const predicate : parse)
        key += predicate == P::COUNT ? '-' : "SPZTNCH?"[static_cast<size_t>(predicate)];
      auto & sets = houses[key];
      for (auto const & set : sample)
        if (set->GetPredicateId() == P::HOUSE)
          sets.push_back(set);
    }
    return houses;
  };

  auto houses = getHouses("street 84 07 ");
  auto const merged = houses.at("THH");
  TEST_EQUAL(merged.size(), 1, ());
  TEST_EQUAL(houses.at("-HH").size(), 1, ());
  TEST_EQUAL(houses.at("-HH")[0].get(), merged[0].get(), ());
  TEST_EQUAL(houses.at("TH-").size(), 1, ());
  TEST_NOT_EQUAL(houses.at("TH-")[0].get(), merged[0].get(), ());
  auto const & house = dynamic_cast<HouseSet const &>(*merged[0]);
  TEST_EQUAL(house.MatchErrors("84-07"), 0, ());
  TEST(!house.IsMatch("84-08"), ());

  houses = getHouses("street 84 08 ");
  auto const & next = dynamic_cast<HouseSet const &>(*houses.at("THH").at(0));
  TEST_EQUAL(next.MatchErrors("84-08"), 0, ());
  TEST(!next.IsMatch("84-07"), ());
}

// The numbers of a name go in the order of the query, its words in any order.
UNIT_TEST(SearchV2_FullNameNumbersInOrder)
{
  using namespace search::v2;
  using P = PredicateT;
  using FullName = SearchResult::FullName;

  class NamedContext : public SpatialContext
  {
  public:
    std::string GetName(Type, CommonID id) const override { return m_names[id]; }
    std::vector<std::string> m_names = {"Street 1 Lane 4", "Street 4 Lane 1", "Street 1 Lane 45", "Street 1 Lane 54"};
  };
  NamedContext context;
  auto const fullName = [&](std::string const & query, uint32_t id, SearchResult::Parse const & parse)
  {
    TEST(context.m_tokenizer.Set(query), (query));
    return SearchResult::GetFullName(context, Type::STREET, id, parse);
  };

  SearchResult::Parse const withHouse{P::STREET, P::STREET, P::STREET, P::STREET, P::HOUSE};
  TEST(fullName("street 1 lane 4 31 ", 0, withHouse) == FullName::OfParse, ());
  TEST(fullName("street 1 lane 4 31 ", 1, withHouse) == FullName::No, ());

  SearchResult::Parse const street(4, P::STREET);
  TEST(fullName("lane street 1 4 ", 0, street) == FullName::OfQuery, ());
  TEST(fullName("lane street 4 1 ", 0, street) == FullName::No, ());
  // A number of the prefix starts a number of the name.
  TEST(fullName("street 1 lane 4", 0, street) == FullName::OfQuery, ());
  TEST(fullName("street 1 lane 4", 2, street) == FullName::OfQuery, ());
  TEST(fullName("street 1 lane 4", 3, street) == FullName::No, ());
}

// The street of a house number named in full makes the address as whole as a name of the whole query.
UNIT_TEST(SearchV2_AddressFullName)
{
  using namespace search::v2;
  using P = PredicateT;

  // The POI of an id is a house of the street of the id.
  class AddressContext : public SpatialContext
  {
  public:
    std::string GetName(Type type, CommonID id) const override
    {
      return type == Type::STREET ? m_streets[id] : std::string();
    }
    std::string GetPoiHN(PoiID id, std::string const *) const override { return m_houses[id]; }
    StreetID GetPoiStreet(PoiID id) const override { return id; }

    std::vector<std::string> m_streets = {"Landstrasse", "Alte Landstrasse", "улица Ленина", "Ленинская улица",
                                          "проспект Ленина"};
    std::vector<std::string> m_houses = {"8", "8", "5", "5", "5"};
  };
  AddressContext context;

  auto const relevance = [&](std::string const & query, uint32_t id, SearchResult::Parse const & parse)
  {
    TEST(context.m_tokenizer.Set(query), (query));
    SearchResult::Poi poi;
    poi.m_id = id;
    poi.m_relevance = 0;
    poi.m_distance = 5000;
    auto const hnIndex = static_cast<int8_t>(std::find(parse.begin(), parse.end(), P::HOUSE) - parse.begin());
    SearchResult::PreResult const pre{
        .m_id = id, .m_relevance = 0, .m_cellDistance = 0, .m_errorsCount = 0, .m_hnIndex = hnIndex};
    poi.Calc(pre, parse, context);
    return poi.m_relevance;
  };
  double constexpr kWholeQueryBonus = 2 * static_cast<double>(SearchResult::kFullNameBonus);
  double constexpr kFullNameEps = 1e-5;
  double constexpr kMatchedToken = 4.0;

  // "Landstrasse 8" is not the house of "Alte Landstrasse".
  SearchResult::Parse const streetHouse{P::STREET, P::HOUSE};
  TEST_ALMOST_EQUAL_ABS(relevance("landstrasse 8 ", 0, streetHouse) - relevance("landstrasse 8 ", 1, streetHouse),
                        kWholeQueryBonus, kFullNameEps, ());

  // The street goes without its type when the query has none. "ленинская" is not the token "ленина": a matched
  // token less, twice for the house number.
  TEST_ALMOST_EQUAL_ABS(relevance("ленина 5 ", 2, streetHouse) - relevance("ленина 5 ", 3, streetHouse),
                        kWholeQueryBonus + 2 * kMatchedToken, kFullNameEps, ());

  // A query with a street type names the street with it. "проспект" is a matched token less.
  SearchResult::Parse const typedStreetHouse{P::STREET, P::STREET, P::HOUSE};
  TEST_ALMOST_EQUAL_ABS(
      relevance("улица ленина 5 ", 2, typedStreetHouse) - relevance("улица ленина 5 ", 4, typedStreetHouse),
      kWholeQueryBonus + 2 * kMatchedToken, kFullNameEps, ());
}

}  // namespace search_v2_tests
