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
#include <optional>
#include <set>
#include <string>
#include <tuple>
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
  std::string GetPoiHN(search::v2::PoiID) const override { return {}; }
  search::v2::StreetID GetPoiStreet(search::v2::PoiID) const override { return search::v2::kInvalidStreetID; }
  void GetStreetGeometry(search::v2::StreetID, StreetPointsT &) const override {}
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

// One candidate set of the given predicate, not empty unless the token is unknown.
class PredicateSet : public search::v2::FinalSet
{
public:
  PredicateSet(size_t tokenIdx, search::v2::SearchContext const & context, search::v2::PredicateT predicate,
               bool unknown = false)
    : FinalSet(tokenIdx, context)
  {
    m_predicateId = predicate;
    if (!unknown)
      m_IDs(Data::value_type(0, 0));
    m_loaded = true;
  }

  void Load() override {}
  search::v2::Type GetResultType() const override { return search::v2::Type::POI; }
  PredicateSet * MakeCopy(Data &) const override { return new PredicateSet(m_tokenIdx, m_ctx, m_predicateId); }
};

// Gives every query token its fixed predicates.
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
        result.push_back(std::make_shared<PredicateSet>(tokenIdx, m_context, predicate, tokenIdx == m_unknownToken));
    return result;
  }

  // The token which matches nothing.
  std::optional<size_t> m_unknownToken;

  uint8_t GetIntersectPriority(PredicateT predicate) const override { return static_cast<uint8_t>(predicate); }

  uint64_t GetIntersectionComplexity(PredicateT, uint64_t a, PredicateT, uint64_t b) const override { return a + b; }

private:
  search::v2::SearchContext const & m_context;
  std::vector<std::vector<PredicateT>> m_predicates;
};

// Takes the next sample from index which matches something, like the search does, @see Search::operator().
bool NextSample(search::v2::SamplesGenerator & samples, size_t & index, search::v2::SamplesGenerator::SampleT & sample,
                int & hnIndex, search::v2::SearchResult::Parse & parse)
{
  while (index < samples.GetSamples().size())
    if (samples.GetSample(index++, sample, hnIndex, parse))
      return true;
  return false;
}

// Predicates of every generated sample in the intersection order, like "pl post st".
std::vector<std::string> GetSamples(search::v2::SearchContext & context,
                                    std::vector<search::v2::PredicateT> const & predicates)
{
  FixedPredicates generator(context, predicates);
  search::v2::SamplesGenerator samples(generator, context);
  TEST(samples.PrepareSamples(), ());

  std::vector<std::string> result;
  search::v2::SamplesGenerator::SampleT sample;
  int hnIndex;
  search::v2::SearchResult::Parse parse;
  size_t index = 0;
  while (NextSample(samples, index, sample, hnIndex, parse))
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
      case search::v2::PredicateT::STATE: names += "state"; break;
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
  // The rest of a house number after a leading building part, like after a number: "к339Б с1" of Zelenograd.
  check({"к339б", "с1"}, false, "к339б с1", 0);
  check({"к339б", "с1"}, false, "339б с1", 0);
  check({"к339б", "с1"}, true, "к339б с1", 0);
  check({"к339б", "с2"}, false, "к339б с1", hn::kNoMatch);
  check({"корпус", "339б", "строение", "1"}, false, "к339б с1", 0);
  TEST(!hn::QueryParse(settings, {strings::MakeUniString("к339б"), strings::MakeUniString("foo")}, false).IsValid(),
       ());
  check({"к334"}, false, "330-340", 1);
  check({"16", "к2", "литв"}, false, "16 корпус 2 литера в", 0);
  check({"16", "литер", "в"}, false, "16 литера в", 0);
  check({"16", "к2", "литв"}, false, "16 корпус 3 литера в", hn::kNoMatch);
  check({"16", "к2"}, true, "16 корпус 23", 0);
  check({"84", "07"}, false, "84-07", 0);
  check({"84", "07"}, false, "70-90", hn::kNoMatch);
  check({"7"}, false, "5-9", 1);
  check({"17"}, false, "63/17", 1);

  // A range and an interpolation line hold a plain number, letters tolerated: not a dashed literal, typed or in
  // process.
  auto const canBeInRange = [&](std::vector<std::string> const & tokens, bool prefix)
  {
    std::vector<strings::UniString> normalized;
    for (auto const & token : tokens)
      normalized.push_back(strings::MakeUniString(token));
    return hn::QueryParse(settings, normalized, prefix).CanBeInRange();
  };
  TEST(canBeInRange({"10"}, false), ());
  TEST(canBeInRange({"10"}, true), ());
  TEST(canBeInRange({"10", "а"}, false), ());
  TEST(!canBeInRange({"10", "02"}, false), ());
  TEST(!canBeInRange({"10", "0"}, true), ());
}

// The numbers of a query after the one of the house are left out: an apartment or a postcode. The house with more of
// them goes first.
UNIT_TEST(SearchV2_HouseNumberWithoutParts)
{
  using namespace search::v2;
  SettingsHandle const settings(GetBuiltinSettings());
  auto const check =
      [&](std::vector<std::string> const & tokens, std::string const & hn, uint8_t errors, bool isPrefix = false)
  {
    std::vector<strings::UniString> normalized;
    for (auto const & token : tokens)
      normalized.push_back(strings::MakeUniString(token));
    hn::QueryParse const parsed(settings, normalized, isPrefix);
    TEST(parsed.IsValid(), (tokens));
    TEST_EQUAL(parsed.Match(settings, hn), errors, (tokens, hn));
  };
  check({"3960", "202"}, "3960", hn::kPartMatch);
  check({"3960", "202"}, "3960-202", 0);
  check({"3960", "202"}, "202", hn::kNoMatch);
  check({"3960", "202"}, "3960-201", hn::kNoMatch);

  check({"11", "с3", "202"}, "11 с3", hn::kPartMatch - 1);
  check({"11", "с3", "202"}, "11", hn::kPartMatch);
  check({"11", "с3", "202"}, "11 с2", hn::kNoMatch);
  check({"11", "с3"}, "11 с3", 0);

  // Another building is not left out like an apartment, without its word too: "с" is a stop word of "339б с 1".
  for (bool const isPrefix : {false, true})
  {
    check({"339б", "с1"}, "339б", hn::kNoMatch, isPrefix);
    check({"к", "339б", "с", "1"}, "339б", hn::kNoMatch, isPrefix);
    check({"339б", "строение", "1"}, "339б", hn::kNoMatch, isPrefix);
    check({"339б", "1"}, "339б", hn::kNoMatch, isPrefix);
    check({"339б", "101"}, "339б", hn::kPartMatch - 1, isPrefix);
    check({"339", "с1"}, "339", hn::kPartMatch, isPrefix);
  }

  // A letter is not left out.
  check({"21а", "202"}, "21а", hn::kPartMatch - 1);
  check({"21а", "202"}, "21", hn::kNoMatch);
  check({"21а", "202"}, "21б", hn::kNoMatch);
  check({"21", "202"}, "21а", hn::kNoMatch);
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

// A house of the blocks of Queens has no range: "12-20" is the house 20 of the block 12, "14-47" the house 47 of the
// block 14. The box of the blocks is asked only when a range would match.
UNIT_TEST(SearchV2_HouseNumberBlocks)
{
  using namespace search::v2;

  TEST(hn::IsBlockNumbered({-73.8857, 40.7478}), ("Jackson Heights"));
  TEST(hn::IsBlockNumbered({-73.8150, 40.5850}), ("Rockaway Beach"));
  TEST(!hn::IsBlockNumbered({-73.9857, 40.7484}), ("Manhattan"));
  TEST(!hn::IsBlockNumbered({-73.9800, 40.6700}), ("Park Slope"));
  TEST(!hn::IsBlockNumbered({13.4050, 52.5200}), ("Berlin"));
  // The districts of Hawaii: "94-1024" of Oahu, "75-5660" of the island of Hawaii, "4-1250" of Kauai.
  TEST(hn::IsBlockNumbered({-158.0092, 21.3867}), ("Waipahu"));
  TEST(hn::IsBlockNumbered({-155.9950, 19.6400}), ("Kailua-Kona"));
  TEST(hn::IsBlockNumbered({-159.3190, 22.0750}), ("Kapaa"));
  TEST(!hn::IsBlockNumbered({-122.4194, 37.7749}), ("San Francisco"));

  class HousesContext : public SpatialContext
  {
  public:
    std::string GetPoiHN(PoiID id) const override { return m_houses[id]; }
    PointT GetCenter(Type, CommonID id) const override
    {
      ++m_centers;
      return id % 2 == 0 ? PointT(-73.8857, 40.7478) : PointT(13.4050, 52.5200);
    }
    // Queens and Berlin by turns.
    std::vector<std::string> m_houses = {"12-20", "12-20", "14-47", "14-47", "12-20", "20"};
    mutable size_t m_centers = 0;
  };
  HousesContext context;
  auto const query = [&](std::vector<std::string> const & tokens)
  {
    std::vector<strings::UniString> normalized;
    for (auto const & token : tokens)
      normalized.push_back(strings::MakeUniString(token));
    return hn::QueryParse(context.m_settings, normalized, false /* prefix */);
  };

  auto const twenty = query({"20"});
  TEST_EQUAL(context.MatchHouseNumber(0, twenty), hn::kNoMatch, ());
  TEST_EQUAL(context.MatchHouseNumber(1, twenty), 0, ());
  TEST_EQUAL(context.MatchHouseNumber(2, twenty), hn::kNoMatch, ());
  TEST_EQUAL(context.MatchHouseNumber(3, twenty), 1, ());
  TEST_EQUAL(context.m_centers, 4, ());
  // A dashed number of a block is its literal, and a plain number has no range: no center is read.
  TEST_EQUAL(context.MatchHouseNumber(4, query({"12", "20"})), 0, ());
  TEST_EQUAL(context.MatchHouseNumber(5, twenty), 0, ());
  TEST_EQUAL(context.MatchHouseNumber(4, query({"13"})), hn::kNoMatch, ());
  TEST_EQUAL(context.m_centers, 4, ());
}

// The gap between a missing number and the houses of its street: the number of the other side of the street costs
// Gap::kOtherSide more, and a house over Gap::kMax is no neighbour.
UNIT_TEST(SearchV2_HouseNumberGap)
{
  using namespace search::v2;
  SpatialContext context;

  // The gap, negative for a lower number, 0 for no neighbour.
  auto const gap = [&](std::string const & query, std::string const & house, bool isRange = true) -> int
  {
    TEST(context.m_tokenizer.Set(query), (query));
    std::vector<strings::UniString> tokens;
    for (size_t i = 0; i < context.m_tokenizer.GetCount(); ++i)
      tokens.push_back(context.m_tokenizer.GetToken(i));
    hn::QueryParse const parse(context.m_settings, tokens, false /* isPrefix */);
    TEST(parse.IsValid(), (query));
    auto const res = parse.GetGap(house, [isRange] { return isRange; });
    if (!res)
      return 0;
    return res->m_lower ? -res->m_value : res->m_value;
  };

  TEST_EQUAL(gap("1234 ", "1232"), -2, ());
  TEST_EQUAL(gap("1234 ", "1236"), 2, ());
  TEST_EQUAL(gap("1234 ", "1236б"), 2, ());
  TEST_EQUAL(gap("1234 ", "1233"), -5, ());
  TEST_EQUAL(gap("1234 ", "1235"), 5, ());
  TEST_EQUAL(gap("1234 ", "1334"), 100, ());
  TEST_EQUAL(gap("1234 ", "1336"), 0, ());
  TEST_EQUAL(gap("1234 ", "12"), 0, ());
  TEST_EQUAL(gap("1234 ", ""), 0, ());
  TEST_EQUAL(gap("1234 ", "дом"), 0, ());
  TEST_EQUAL(gap("1234 ", "123412341234"), 0, ());

  // The same number of another letter is the next house.
  TEST_EQUAL(gap("12а ", "12"), 1, ());
  TEST_EQUAL(gap("12а ", "12б"), 1, ());
  TEST_EQUAL(gap("12а ", "10"), -2, ());

  // The nearest number of a list, and the nearest end of a range: 13 is across the street from "12-16".
  TEST_EQUAL(gap("20 ", "10;16"), -4, ());
  TEST_EQUAL(gap("8 ", "10;16"), 2, ());
  TEST_EQUAL(gap("18 ", "12-16"), -2, ());
  TEST_EQUAL(gap("10 ", "12-16"), 2, ());
  TEST_EQUAL(gap("13 ", "12-16"), -5, ());
  // A dash of any kind joins a range, with spaces around it, like in the match of a number.
  for (auto const * range : {"12–16", "12—16", "12 - 16", "12 – 16"})
  {
    TEST_EQUAL(gap("18 ", range), -2, (range));
    TEST_EQUAL(gap("10 ", range), 2, (range));
  }
  // The house 33 of the block 14 is not 33.
  TEST_EQUAL(gap("35 ", "14-33", false /* isRange */), -25, ());
  // A number which is too long is no number, the other ones of the list are.
  TEST_EQUAL(gap("12 ", "99999999999;14"), 2, ());
  TEST_EQUAL(gap("12 ", "14;99999999999"), 2, ());
  TEST_EQUAL(gap("12 ", "99999999999"), 0, ());

  // The second number of a corner house is the one of the other street, or the street number after a conscription one.
  TEST_EQUAL(gap("6 ", "12/4"), 6, ());
  TEST_EQUAL(gap("6 ", "12 / 4"), 6, ());
  TEST_EQUAL(gap("19 ", "2063/17"), -6, ());

  // A number with a part goes along the parts of its number: the houses of a block have the sides of the street.
  TEST_EQUAL(gap("84-07 ", "84-05", false /* isRange */), -2, ());
  TEST_EQUAL(gap("84-07 ", "84-06", false /* isRange */), -5, ());
  TEST_EQUAL(gap("84-07 ", "84-11", false /* isRange */), 4, ());
  TEST_EQUAL(gap("84-07 ", "86-07", false /* isRange */), 6, ());
  // The buildings of a house have no sides: 1 and 3 are next to 2.
  TEST_EQUAL(gap("16 к2 ", "16к1"), -2, ());
  TEST_EQUAL(gap("16 к2 ", "16к3"), 2, ());
  TEST_EQUAL(gap("16 к2 ", "16к4"), 3, ());
  TEST_EQUAL(gap("16 к2 ", "18"), 6, ());
  // The first part of the query, not the least one: "16 к2 с8" is the building 2 too.
  TEST_EQUAL(gap("16 к2 с10 ", "16 к2 с8"), 1, ());
  TEST_EQUAL(gap("16 к2 с10 ", "16 к1 с10"), -2, ());
  // The same building with another letter is nearer than the next one.
  TEST_EQUAL(gap("16 к2 литБ ", "16 к2 литА"), 1, ());
  TEST_EQUAL(gap("16 к2 литБ ", "16 к3 литА"), 2, ());
  // An apartment or a postcode after the number is a part which no house has: the other numbers cost more.
  TEST_EQUAL(gap("3960 202 ", "3958"), -6, ());
  TEST_EQUAL(gap("3960 ", "3862"), -98, ());
  TEST_EQUAL(gap("3960 202 ", "3862"), 0, ());

  // The other buildings of the house, by the word of the building only: "16 2" may be an apartment.
  auto const parse = [&](std::string const & query)
  {
    TEST(context.m_tokenizer.Set(query), (query));
    std::vector<strings::UniString> tokens;
    for (size_t i = 0; i < context.m_tokenizer.GetCount(); ++i)
      tokens.push_back(context.m_tokenizer.GetToken(i));
    return hn::QueryParse(context.m_settings, tokens, false /* isPrefix */);
  };
  for (auto const * query : {"16 к2 ", "16к2 ", "16 корпус 2 ", "16а с2 ", "16 202 к2 "})
    TEST(parse(query).m_hasBuilding, (query));
  for (auto const * query : {"16 ", "16 2 ", "16а ", "3960 202 ", "к16 ", "к16 202 ", "16 корпус "})
    TEST(!parse(query).m_hasBuilding, (query));
  TEST(parse("16 к2 ").GetGap("16к1")->m_sameHouse, ());
  TEST(!parse("16 к2 ").GetGap("18")->m_sameHouse, ());
  TEST(!parse("16 2 ").GetGap("16к1")->m_sameHouse, ());

  // The biggest gap of a house without one on the other side of the number.
  TEST_EQUAL(parse("7 ").GetMaxGap(), 30, ());
  TEST_EQUAL(parse("16 к2 ").GetMaxGap(), 30, ());
  TEST_EQUAL(parse("84 ").GetMaxGap(), 42, ());
  TEST_EQUAL(parse("1234 ").GetMaxGap(), hn::Gap::kMax, ());

  // The point of a missing number goes by the gaps.
  auto const missing = hn::GetMissingPoint({1.0, 2.0}, hn::Gap{2, true}, {5.0, 4.0}, hn::Gap{6, false});
  TEST_ALMOST_EQUAL_ABS(missing, m2::PointD(2.0, 2.5), 1e-9, ());

  // A number in process: "123" is "12" typed up to here, but no house 12.
  class HouseContext : public SpatialContext
  {
  public:
    std::string GetPoiHN(PoiID id) const override { return std::vector<std::string>{"123", "12", "10"}[id]; }
  };
  HouseContext houses;
  TEST(houses.m_tokenizer.Set("12"), ());
  HouseSet const typed(0, houses);
  TEST_EQUAL(typed.MatchErrors(PoiID(0)), 0, ());
  TEST(!typed.HasNumber(0, typed.MatchErrors(PoiID(0))), ());
  TEST(typed.HasNumber(1, typed.MatchErrors(PoiID(1))), ());
  TEST_EQUAL(typed.GetGap(2)->m_value, 2, ());
  TEST(typed.GetGap(2)->m_lower, ());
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

UNIT_TEST(SearchV2_LongAddressSamples)
{
  using namespace search::v2;
  SpatialContext context;
  // The longest query.
  TEST(context.m_tokenizer.Set("8001 8002 8003 8004 8005 8006 8007 8008 8009 5 "), ());
  TEST_EQUAL(context.m_tokenizer.GetCount(), Tokenizer::kMaxTokens, ());

  std::vector<PredicateT> predicates(Tokenizer::kMaxTokens, PredicateT::POSTCODE);
  predicates.back() = PredicateT::HOUSE;
  FixedPredicates generator(context, predicates);
  SamplesGenerator samples(generator, context);
  TEST(samples.PrepareSamples(), ());

  SamplesGenerator::SampleT sample;
  int hnIndex;
  SearchResult::Parse parse;
  size_t count = 0;
  size_t index = 0;
  while (NextSample(samples, index, sample, hnIndex, parse))
  {
    ++count;
    // The house number is the last token, when the sample takes it.
    TEST_EQUAL(hnIndex, parse.back() == PredicateT::HOUSE ? 9 : -1, ());
  }
  // Every token is either matched or skipped; all skipped is not a sample.
  TEST_EQUAL(count, 1023, ());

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
  auto constexpr kState = PredicateT::STATE;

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
  // A postcode may split the state and the country: "VA 20190, USA".
  TEST_EQUAL(GetSamples(context, {kStreet, kState, kPostcode, kState}),
             (Samples{"state state post st", "state state st"}), ());
  // A street does not.
  TEST(GetSamples(context, {kState, kStreet, kPostcode, kState}).empty(), ());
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
  int hnIndex;
  SearchResult::Parse parse;
  size_t index = 0;
  while (NextSample(samples, index, sample, hnIndex, parse))
    generated.push_back(parse);
  auto const has = [&](SearchResult::Parse const & expected)
  { return std::find(generated.begin(), generated.end(), expected) != generated.end(); };

  TEST(has({P::HOUSE, P::HOUSE, P::HOUSE, kLeftOut, P::STREET, P::PLACE, kLeftOut}), ());
  TEST(has({kLeftOut, P::PLACE, P::POSTCODE, P::PLACE, P::CATEGORY, P::CATEGORY, kLeftOut}), ());
  // The house number of a place, with its postcode, splits the place: "Sunnehof 2, 8932 Mettmenstetten".
  TEST(has({kLeftOut, P::PLACE, P::HOUSE, P::PLACE, P::CATEGORY, P::CATEGORY, kLeftOut}), ());
  TEST(has({kLeftOut, P::PLACE, P::HOUSE, P::PLACE, P::CATEGORY, P::POSTCODE, kLeftOut}), ());
  // A street does not: the house number after it is the one of the street.
  TEST(!has({kLeftOut, P::PLACE, P::STREET, P::PLACE, P::CATEGORY, P::CATEGORY, kLeftOut}), ());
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

// The samples leave out the numbers of a query in every way: the postcode, the apartment, the house number, several of
// them. Which one is the least important is up to the rank, @see SearchResult::IsWithoutPostcode.
UNIT_TEST(SearchV2_SamplesWithoutNumbers)
{
  using namespace search::v2;
  using P = PredicateT;

  SpatialContext context;
  TEST(context.m_tokenizer.Set("apoquindo 3960 202 santiago 7550112 "), ());
  TEST_EQUAL(context.m_tokenizer.GetCount(), 5, ());

  auto const generate = [&](bool unknownPostcode)
  {
    FixedPredicates generator(
        context,
        std::vector<std::vector<P>>{{P::STREET}, {P::HOUSE}, {P::HOUSE, P::POSTCODE}, {P::PLACE}, {P::POSTCODE}});
    if (unknownPostcode)
      generator.m_unknownToken = 4;
    SamplesGenerator samples(generator, context);
    TEST(samples.PrepareSamples(), ());

    std::set<SearchResult::Parse> parses;
    SamplesGenerator::SampleT sample;
    int hnIndex;
    SearchResult::Parse parse;
    size_t index = 0;
    while (NextSample(samples, index, sample, hnIndex, parse))
      parses.insert(parse);
    return parses;
  };

  // The postcode of another area has its holders, an unknown one has none.
  for (bool const unknownPostcode : {false, true})
  {
    auto const parses = generate(unknownPostcode);
    for (auto const last : {P::POSTCODE, P::COUNT})
    {
      bool const expected = last == P::COUNT || !unknownPostcode;
      TEST_EQUAL(parses.contains({P::STREET, P::HOUSE, P::HOUSE, P::PLACE, last}), expected, (last));
      TEST_EQUAL(parses.contains({P::STREET, P::HOUSE, P::COUNT, P::PLACE, last}), expected, (last));
      TEST_EQUAL(parses.contains({P::STREET, P::COUNT, P::HOUSE, P::PLACE, last}), expected, (last));
      TEST_EQUAL(parses.contains({P::STREET, P::COUNT, P::COUNT, P::PLACE, last}), expected, (last));
    }
  }
}

UNIT_TEST(SearchV2_ReadingWithoutPostcode)
{
  using namespace search::v2;
  using P = PredicateT;
  using Parse = SearchResult::Parse;

  SpatialContext context;
  auto const check = [&](std::string const & query, Parse const & parse, bool expected, uint32_t cutTokens = 0)
  {
    TEST(context.m_tokenizer.Set(query), (query));
    TEST_EQUAL(context.m_tokenizer.GetCount(), parse.size(), (query));
    TEST_EQUAL(SearchResult::IsWithoutPostcode(context, parse, cutTokens), expected, (query));
  };

  for (auto const * query : {"apoquindo 3960 santiago 7550112 ", "apoquindo 3960 santiago 7550112"})
  {
    check(query, {P::STREET, P::HOUSE, P::PLACE, P::COUNT}, true);
    // Nothing is left out, or the postcode is not the only one.
    check(query, {P::STREET, P::HOUSE, P::PLACE, P::POSTCODE}, false);
    check(query, {P::STREET, P::HOUSE, P::COUNT, P::COUNT}, false);
    check(query, {P::STREET, P::HOUSE, P::COUNT, P::POSTCODE}, false);
  }
  check("7550112 santiago apoquindo 3960 ", {P::COUNT, P::PLACE, P::STREET, P::HOUSE}, true);
  // A postcode of two words, not a part of it.
  check("damrak 1 1012 lg amsterdam ", {P::STREET, P::HOUSE, P::COUNT, P::COUNT, P::PLACE}, true);
  check("damrak 1 1012 lg amsterdam ", {P::STREET, P::HOUSE, P::POSTCODE, P::COUNT, P::PLACE}, false);
  // The letters before the number are the state.
  check("12 main reston va 20190 ", {P::HOUSE, P::STREET, P::PLACE, P::COUNT, P::COUNT}, false);
  check("12 main reston va 20190 ", {P::HOUSE, P::STREET, P::PLACE, P::STATE, P::COUNT}, true);
  // A number in process is no postcode yet.
  check("10 линия 37", {P::HOUSE, P::STREET, P::COUNT}, false);
  check("10 линия 370", {P::HOUSE, P::STREET, P::COUNT}, true);
  // A part of the house number.
  check("184 08 jamaica queens ", {P::COUNT, P::HOUSE, P::STREET, P::PLACE}, false);

  // The words after the tokens: the ones which the result has not.
  std::string const longQuery = "8 9th main street apoquindo santiago de region metropolitana chile norte sur 7550112 ";
  TEST(context.m_tokenizer.Set(longQuery), ());
  auto const cutCount = context.m_tokenizer.GetCutTokens().size();
  TEST_GREATER(cutCount, 1, ());
  Parse longParse(context.m_tokenizer.GetCount(), P::PLACE);
  uint32_t const all = (uint32_t{1} << cutCount) - 1;
  uint32_t const last = uint32_t{1} << (cutCount - 1);
  check(longQuery, longParse, false, all);
  check(longQuery, longParse, true, all & ~last);
  check(longQuery, longParse, false, last);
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
  int hnIndex;
  SearchResult::Parse parse;
  size_t index = 0;
  while (NextSample(samples, index, sample, hnIndex, parse))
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
// A street type of the query goes with the name of a POI or a street, not with a place, @see GetUnconsumedSize.
UNIT_TEST(SearchV2_UnconsumedStreetType)
{
  using namespace search::v2;
  using P = PredicateT;
  SpatialContext context;
  TEST(context.m_tokenizer.Set("canarsie lane brooklyn "), ());
  TEST_EQUAL(SearchResult::GetUnconsumedSize(context, {P::POI, P::COUNT, P::PLACE}), 0, ());
  TEST_EQUAL(SearchResult::GetUnconsumedSize(context, {P::STREET, P::STREET, P::PLACE}), 0, ());
  TEST_EQUAL(SearchResult::GetUnconsumedSize(context, {P::PLACE, P::COUNT, P::PLACE}), 4, ());
  TEST_EQUAL(SearchResult::GetUnconsumedSize(context, {P::CATEGORY, P::COUNT, P::PLACE}), 4, ());
}

// A word which announces the house number of a reading is no word of the query: "дом 2".
UNIT_TEST(SearchV2_UnconsumedHouseWord)
{
  using namespace search::v2;
  using P = PredicateT;
  SpatialContext context;
  TEST(context.m_tokenizer.Set("19 квартал дом 2 "), ());
  TEST_EQUAL(context.m_tokenizer.GetCount(), 4, ());
  TEST_EQUAL(SearchResult::GetUnconsumedSize(context, {P::PLACE, P::PLACE, P::COUNT, P::HOUSE}), 0, ());
  // Without the house number after it "дом" is a word, like the one of the name of a POI.
  TEST_EQUAL(SearchResult::GetUnconsumedSize(context, {P::PLACE, P::PLACE, P::COUNT, P::COUNT}), 4, ());

  // Nor does it part a street and its house number: "ленина дом 5" is the house of the street like "ленина 5".
  TEST(context.m_tokenizer.Set("ленина дом 5 "), ());
  SearchResult::Parse const address{P::STREET, P::COUNT, P::HOUSE};
  TEST_EQUAL(SearchResult::GetUnconsumedSize(context, address), 0, ());
  TEST(SearchResult::GetRoles(address, Type::POI).m_houseByStreet, ());
}

UNIT_TEST(SearchV2_FullNameOfParse)
{
  using namespace search::v2;
  using P = PredicateT;

  // Names the features by their ids.
  class NamedContext : public SpatialContext
  {
  public:
    std::string GetName(Type, CommonID id) const override { return m_names[id]; }
    void ForEachName(Type type, CommonID id, NameFnT const & fn, bool) const override
    {
      fn(GetName(type, id), NameKind::Name);
      if (id == 4)
        fn("Tower London", NameKind::Old);
      if (id == 5)
        fn("Tower London", NameKind::Alt);
      if (id == 2 || id == 6 || id == 7)
        fn("Tower London", NameKind::Foreign);
    }
    std::vector<std::string> m_names = {"Tower", "Tower Annex", "Tower London", "London Tower",
                                        "Pizza", "Bridge",      "Turm",         "Bridge / Tower London"};
  };
  NamedContext context;
  TEST(context.m_tokenizer.Set("tower london "), ());

  // The signals of the names: how the name tokens of the parse cover a name, and the query tokens which match it.
  using FullName = SearchResult::FullName;
  using Names = std::pair<FullName, size_t>;
  auto const names = [&]<class Result>(Result result, uint32_t id, SearchResult::Parse const & parse)
  {
    result.m_id = id;
    result.Calc(SearchResult::PreResult::Match{}, parse, context);
    // The copies: a bit field has no reference.
    FullName const fullName = result.m_signals.m_fullName;
    return Names(fullName, result.m_signals.m_matchedTokens);
  };
  using Poi = SearchResult::Poi;

  // "london" is the place of the POI: "tower" is the whole name of the first one only.
  SearchResult::Parse const inPlace{P::POI, P::PLACE};
  TEST_EQUAL(names(Poi(), 0, inPlace), Names(FullName::OfParse, 1), ());
  TEST_EQUAL(names(Poi(), 1, inPlace), Names(FullName::No, 1), ());
  TEST_EQUAL(names(Poi(), 2, inPlace), Names(FullName::No, 2), ());

  // Both tokens name the POI: they are the whole name of the third one only, and the whole query. The words go in the
  // order of the name: "tower london" is no full name of "London Tower".
  SearchResult::Parse const name{P::POI, P::POI};
  TEST_EQUAL(names(Poi(), 0, name), Names(FullName::No, 1), ());
  TEST_EQUAL(names(Poi(), 1, name), Names(FullName::No, 1), ());
  TEST_EQUAL(names(Poi(), 2, name), Names(FullName::OfQuery, 2), ());
  TEST_EQUAL(names(Poi(), 3, name), Names(FullName::No, 2), ());
  // An old name matches the query, it does not name the POI in full.
  TEST_EQUAL(names(Poi(), 4, name), Names(FullName::No, 2), ());
  // An alt name is a name of today: it names the POI in full, with a gap of its own.
  TEST_EQUAL(names(Poi(), 5, name), Names(FullName::OfQuery, 2), ());
  {
    SearchResult::Poi poi;
    poi.m_id = 5;
    poi.Calc(SearchResult::PreResult::Match{}, name, context);
    TEST(poi.m_signals.m_altName, ());
    poi.m_id = 2;
    poi.Calc(SearchResult::PreResult::Match{}, name, context);
    TEST(!poi.m_signals.m_altName, ());
  }
  // So does a name of another language than the ones of the user, when the other names name the POI less.
  TEST_EQUAL(names(Poi(), 6, name), Names(FullName::OfQuery, 2), ());
  {
    SearchResult::Poi poi;
    poi.m_id = 6;
    poi.Calc(SearchResult::PreResult::Match{}, name, context);
    TEST(poi.m_signals.m_foreignName, ());
    TEST(!poi.m_signals.m_altName, ());
    poi.m_id = 2;
    poi.Calc(SearchResult::PreResult::Match{}, name, context);
    TEST(!poi.m_signals.m_foreignName, ());
    // A name of the words of the default name is a local name of a place of several languages.
    poi.m_id = 7;
    poi.Calc(SearchResult::PreResult::Match{}, name, context);
    TEST(!poi.m_signals.m_foreignName, ());
    TEST(poi.m_signals.m_fullName == FullName::OfQuery, ());
  }

  // A category or a left out token is not a part of the name.
  for (auto const & parse : {SearchResult::Parse{P::POI, P::CATEGORY}, SearchResult::Parse{P::POI, P::COUNT}})
  {
    TEST_EQUAL(names(Poi(), 0, parse).first, FullName::OfParse, (parse));
    TEST_EQUAL(names(Poi(), 1, parse).first, FullName::No, (parse));
  }
  // No token names the POI.
  SearchResult::Parse const category{P::CATEGORY, P::PLACE};
  TEST_EQUAL(names(Poi(), 0, category).first, FullName::No, ());

  // A street and a place take the tokens of their own predicates.
  using Street = SearchResult::Street;
  SearchResult::Parse const streetInPlace{P::STREET, P::PLACE};
  TEST_EQUAL(names(Street(), 0, streetInPlace).first, FullName::OfParse, ());
  TEST_EQUAL(names(Street(), 1, streetInPlace).first, FullName::No, ());
  TEST_EQUAL(names(Street(), 0, inPlace).first, FullName::No, ());
  // The state of a place tells where it is: "tower" is the whole name of the first place. Without places the
  // tokens of the states are the name.
  using Place = SearchResult::Place;
  SearchResult::Parse const placeInState{P::PLACE, P::STATE};
  TEST_EQUAL(names(Place(), 0, placeInState), Names(FullName::OfParse, 1), ());
  TEST_EQUAL(names(Place(), 1, placeInState), Names(FullName::No, 1), ());
  TEST_EQUAL(names(Place(), 2, placeInState), Names(FullName::No, 2), ());
  SearchResult::Parse const states{P::STATE, P::STATE};
  TEST_EQUAL(names(Place(), 1, states), Names(FullName::No, 1), ());
  TEST_EQUAL(names(Place(), 2, states), Names(FullName::OfQuery, 2), ());
  TEST_EQUAL(names(Place(), 0, streetInPlace).first, FullName::No, ());

  // The name alone is the whole query.
  TEST(context.m_tokenizer.Set("tower "), ());
  SearchResult::Parse const alone{P::POI};
  TEST_EQUAL(names(Poi(), 0, alone).first, FullName::OfQuery, ());
  TEST_EQUAL(names(Poi(), 1, alone).first, FullName::No, ());

  // The roles of the tokens of a place: its name, else the name of its state, and its parent places: "york" of
  // "new york ny" is a token of the city.
  auto const roles = [](SearchResult::Parse const & parse, Type type)
  {
    auto const r = SearchResult::GetRoles(parse, type);
    return std::tuple<int, int, int, int>(r.m_name, r.m_place, r.m_category, r.m_runs);
  };
  // The name of a place is a run apart from its places, like the name of a POI: "new york ny" of the city is a name
  // and a state. The places of a result, a place and its state, in a row are one run.
  TEST(roles({P::PLACE, P::PLACE, P::STATE}, Type::PLACE) == std::tuple(2, 1, 0, 5), ());
  TEST(roles({P::PLACE, P::STATE, P::STATE}, Type::PLACE) == std::tuple(1, 2, 0, 5), ());
  TEST(roles({P::STATE, P::STATE, P::COUNT}, Type::PLACE) == std::tuple(2, 0, 0, 4), ());
  TEST(roles({P::POI, P::PLACE, P::STATE}, Type::POI) == std::tuple(1, 2, 0, 5), ());
  // The rank of the sample: the parts in a row. "street street name" ranks more than "street name street", a left
  // out token breaks a part.
  TEST(roles({P::STREET, P::STREET, P::POI}, Type::POI) == std::tuple(1, 0, 0, 5), ());
  TEST(roles({P::STREET, P::POI, P::STREET}, Type::POI) == std::tuple(1, 0, 0, 3), ());
  TEST(roles({P::POI, P::COUNT, P::POI}, Type::POI) == std::tuple(2, 0, 0, 2), ());
  TEST(roles({P::CATEGORY, P::PLACE}, Type::POI) == std::tuple(0, 1, 1, 2), ());
  // A house number next to its street, also with a left out word between them ("ленина дом 5", "5 ул ленина"), not
  // with another predicate between them.
  TEST(SearchResult::GetRoles({P::STREET, P::HOUSE, P::PLACE}, Type::POI).m_houseByStreet, ());
  TEST(SearchResult::GetRoles({P::STREET, P::COUNT, P::HOUSE}, Type::POI).m_houseByStreet, ());
  TEST(SearchResult::GetRoles({P::HOUSE, P::COUNT, P::COUNT, P::STREET}, Type::POI).m_houseByStreet, ());
  TEST(!SearchResult::GetRoles({P::HOUSE, P::PLACE, P::STREET}, Type::POI).m_houseByStreet, ());
  TEST(!SearchResult::GetRoles({P::STREET, P::COUNT, P::PLACE, P::HOUSE}, Type::POI).m_houseByStreet, ());
  TEST(!SearchResult::GetRoles({P::COUNT, P::HOUSE, P::PLACE}, Type::POI).m_houseByStreet, ());
}

// The whole category words of the query in a name tell its kind, @see SearchContext::m_categoryTokens: the tap "Water
// tap" of "water tap" matches no token, like the taps without a name. The ones which the reading takes for the name
// with another word are words of the name.
UNIT_TEST(SearchV2_CategoryWordsOfName)
{
  using namespace search::v2;
  using P = PredicateT;

  // Names the features by their ids.
  class NamedContext : public SpatialContext
  {
  public:
    std::string GetName(Type, CommonID id) const override { return m_names[id]; }
    std::vector<std::string> m_names = {"Water tap", "Water tap of the forest", "Waler tap of the forest"};
  };
  NamedContext context;
  TEST(context.m_tokenizer.Set("water tap forest "), ());
  auto const matched = [&](uint32_t id, SearchResult::Parse const & parse = {P::CATEGORY, P::CATEGORY, P::POI})
  {
    SearchResult::Poi result;
    result.m_id = id;
    result.Calc(SearchResult::PreResult::Match{}, parse, context);
    return static_cast<size_t>(result.m_signals.m_matchedTokens);
  };

  TEST_EQUAL(matched(0), 2, ());
  TEST_EQUAL(matched(1), 3, ());
  context.m_categoryTokens = 0b011;
  TEST_EQUAL(matched(0), 0, ());
  TEST_EQUAL(matched(1), 1, ());

  // The reading takes the category words for the name with "forest": the name has its three words.
  TEST_EQUAL(matched(1, {P::POI, P::POI, P::POI}), 3, ());
  // A category word is no typo of a word of the name: "water" is not "Waler", while "forest" may have a typo.
  TEST_EQUAL(matched(2, {P::POI, P::POI, P::POI}), 2, ());
  TEST(context.m_tokenizer.Set("water tap forrest "), ());
  TEST_EQUAL(matched(1, {P::POI, P::POI, P::POI}), 3, ());
  // The name tokens of category words alone tell the kind, with an article too: it is no other word of the name.
  TEST_EQUAL(matched(0, {P::POI, P::POI, P::COUNT}), 0, ());
  TEST(context.m_tokenizer.Set("la water tap "), ());
  context.m_categoryTokens = 0b110;
  TEST_EQUAL(matched(0, {P::POI, P::POI, P::POI}), 0, ());
}

// The whole query in a longer name, @see RankingSignals::m_queryInName: "bad neustadt" begins the name of the town,
// while the reading of "Bad" in its place Neustadt splits it.
UNIT_TEST(SearchV2_QueryInName)
{
  using namespace search::v2;
  using P = PredicateT;

  // Names the features by their ids: the last two are in the place Neustadt.
  class NamedContext : public SpatialContext
  {
  public:
    std::string GetName(Type type, CommonID id) const override
    {
      return type == Type::PLACE ? std::string("Neustadt") : m_names[id];
    }
    PlaceID GetPlace(Type type, CommonID id) const override
    {
      return type == Type::POI && id >= 3 ? PlaceID(0) : kInvalidPlaceID;
    }
    std::vector<std::string> m_names = {"Bad Neustadt an der Saale", "Bad", "Bad Neustadt", "Bad Neustadt an der Saale",
                                        "Bad Neustadt"};
  };
  NamedContext context;
  TEST(context.m_tokenizer.Set("bad neustadt "), ());
  auto const signals = [&](uint32_t id, SearchResult::Parse const & parse)
  {
    SearchResult::Poi result;
    result.m_id = id;
    result.Calc(SearchResult::PreResult::Match{}, parse, context);
    return result.m_signals;
  };
  auto const queryInName = [&](uint32_t id, SearchResult::Parse const & parse)
  { return signals(id, parse).m_queryInName; };
  auto const inName = [&](uint32_t id, SearchResult::Parse const & parse)
  { return queryInName(id, parse) == QueryInName::Run; };

  TEST(inName(0, {P::POI, P::POI}), ());
  TEST(!inName(1, {P::POI, P::PLACE}), ());
  // A whole name is the full name of the query.
  TEST(!inName(2, {P::POI, P::POI}), ());
  // A part of the query is not the whole query,
  TEST(!inName(0, {P::POI, P::PLACE}), ());
  // unless the rest of it names a place of the result: the run is of the name whatever the reading takes its words
  // for, and the query has as many words of the name as the reading of the name alone.
  TEST(inName(3, {P::POI, P::PLACE}), ());
  TEST_EQUAL(static_cast<int>(signals(3, {P::POI, P::PLACE}).m_placeFull), 1, ());
  auto const missing = [&](uint32_t id, SearchResult::Parse const & parse)
  { return signals(id, parse).m_namePart.GetMissing(); };
  TEST_EQUAL(missing(3, {P::POI, P::PLACE}), missing(0, {P::POI, P::POI}), ());
  TEST_LESS(missing(3, {P::POI, P::PLACE}), missing(0, {P::POI, P::PLACE}), ());
  // A name of the words of the query alone is no longer name.
  TEST(!inName(4, {P::POI, P::PLACE}), ());

  // One token of a query is no run of a name, "ut" of "Korea Utara": it is a word of a longer name, and the name of
  // the feature "Bad" in full.
  TEST(context.m_tokenizer.Set("bad "), ());
  TEST_EQUAL(queryInName(0, {P::POI}), QueryInName::Word, ());
  TEST_EQUAL(queryInName(1, {P::POI}), QueryInName::No, ());
  TEST(context.m_tokenizer.Set("neustadt "), ());
  TEST_EQUAL(queryInName(0, {P::POI}), QueryInName::Word, ());
  TEST(context.m_tokenizer.Set("neustad "), ());
  TEST_EQUAL(queryInName(0, {P::POI}), QueryInName::Word, ("A typo of the word is an error of the match"));
  TEST(context.m_tokenizer.Set("berlin "), ());
  TEST_EQUAL(queryInName(0, {P::POI}), QueryInName::No, ());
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
// the typos: of two matches with as many errors the one with fewer typos stays. A typo costs more than a place
// nearby.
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
  // The nearby one stays: the rank penalizes a typo more than a place nearby.
  Value nearby(5, 0);
  nearby.AddNearby(1);
  TEST(nearby.GetErrorKinds() < Value(5, 1).GetErrorKinds(), ());
  VectorWithErrors<uint32_t> values;
  values(Value(5, 2));
  values(nearby);
  values(Value(5, 1));
  values.Normalize();
  TEST_EQUAL(values.size(), 1, ());
  check(*values.begin(), 1, 0, 1, 0);

  // Fewer errors go before fewer typos.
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
    int hnIndex;
    SearchResult::Parse parse;
    size_t count = 0;
    size_t index = 0;
    while (NextSample(samples, index, sample, hnIndex, parse))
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

// A reading of a result is scored on a copy of the item of another one: the street of a house which a reading takes
// by a street nearby is not the street of a reading without one.
UNIT_TEST(SearchV2_ReadingHasNoStreetOfAnother)
{
  using namespace search::v2;
  using P = PredicateT;

  class NamedContext : public SpatialContext
  {
  public:
    std::string GetName(Type type, CommonID) const override { return type == Type::STREET ? "Main Street" : "Cafe"; }
  };
  NamedContext context;
  TEST(context.m_tokenizer.Set("cafe main "), ());

  SearchResult::Poi poi;
  poi.m_id = 0;
  // The street nearby, @see Search::GetNearbyStreet.
  poi.m_streetID = 5;
  poi.Calc(SearchResult::PreResult::Match{}, {P::POI, P::STREET}, context);
  TEST_EQUAL(poi.m_streetName, "Main Street", ());

  auto other = poi;
  other.m_streetID = kInvalidStreetID;
  other.Calc(SearchResult::PreResult::Match{}, {P::POI, P::COUNT}, context);
  TEST_EQUAL(other.m_streetID, kInvalidStreetID, ());
  TEST(other.m_streetName.empty(), (other.m_streetName));
}

// A reading of the category has no name tokens: no name signals; the words of the query in a name are matched.
UNIT_TEST(SearchV2_CategoryReadingNames)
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

  using FullName = SearchResult::FullName;
  // {the full name, the exact name, the matched tokens}
  using Names = std::tuple<FullName, bool, size_t>;
  auto const names = [&](uint32_t id, SearchResult::Parse const & parse)
  {
    SearchResult::Poi poi;
    poi.m_id = id;
    poi.Calc(SearchResult::PreResult::Match{}, parse, context);
    FullName const fullName = poi.m_signals.m_fullName;
    bool const exactName = poi.m_signals.m_nameStart == NameStart::Whole;
    return Names(fullName, exactName, poi.m_signals.m_matchedTokens);
  };

  SearchResult::Parse const category{P::CATEGORY, P::CATEGORY};
  TEST(names(0, category) == Names(FullName::No, false, 2), ());
  TEST(names(1, category) == Names(FullName::No, false, 0), ());
  // The reading of the name.
  SearchResult::Parse const name{P::POI, P::POI};
  TEST(names(0, name) == Names(FullName::OfQuery, true, 2), ());
  TEST(names(1, name) == Names(FullName::No, false, 0), ());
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
    int hnIndex;
    SearchResult::Parse parse;
    size_t index = 0;
    while (NextSample(samples, index, sample, hnIndex, parse))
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

// A building part word starts the house number of the next token, though it is no house number alone: "корпус 339б"
// of Zelenograd. A word which is no building part does not.
UNIT_TEST(SearchV2_LeadingBuildingPartWord)
{
  using namespace search::v2;
  using P = PredicateT;

  SpatialContext context;
  FixedPredicates generator(context, std::vector<P>{P::STREET, P::HOUSE, P::HOUSE});
  SamplesGenerator samples(generator, context);
  auto const getHouses = [&](std::string const & query)
  {
    TEST(context.m_tokenizer.Set(query), (query));
    TEST(samples.PrepareSamples(), (query));
    std::map<std::string, SearchSetPtr> houses;
    SamplesGenerator::SampleT sample;
    int hnIndex;
    SearchResult::Parse parse;
    size_t index = 0;
    while (NextSample(samples, index, sample, hnIndex, parse))
    {
      std::string key;
      for (auto const predicate : parse)
        key += predicate == P::COUNT ? '-' : "SPZTNCH?"[static_cast<size_t>(predicate)];
      for (auto const & set : sample)
        if (set->GetPredicateId() == P::HOUSE)
          houses[key] = set;
    }
    return houses;
  };

  for (auto const * query : {"street корпус 339б ", "street корп 339б ", "street корпус 339б"})
  {
    auto const houses = getHouses(query);
    TEST(houses.count("THH"), (query));
    auto const & house = dynamic_cast<HouseSet const &>(*houses.at("THH"));
    TEST_EQUAL(house.MatchErrors("к339б с1"), 0, (query));
    TEST(!house.IsMatch("339"), (query));
    // The word alone is no house number: no sample has it.
    TEST(!houses.count("TH-"), (query));
  }
  TEST(!getHouses("street улица 339б ").count("THH"), ());
}

// The building part words do not count among the 3 tokens of a house number: "корпус 339 б строение 1" is a house.
UNIT_TEST(SearchV2_BuildingPartWordsOfLongHouse)
{
  using namespace search::v2;
  using P = PredicateT;

  SpatialContext context;
  FixedPredicates generator(context, std::vector<P>{P::STREET, P::HOUSE, P::HOUSE, P::HOUSE, P::HOUSE, P::HOUSE});
  SamplesGenerator samples(generator, context);
  TEST(context.m_tokenizer.Set("street корпус 339 б строение 1 "), ());
  TEST(samples.PrepareSamples(), ());
  bool found = false;
  SamplesGenerator::SampleT sample;
  int hnIndex;
  SearchResult::Parse parse;
  size_t index = 0;
  while (NextSample(samples, index, sample, hnIndex, parse))
  {
    if (std::count(parse.begin(), parse.end(), P::HOUSE) != 5)
      continue;
    found = true;
    auto const it = std::find_if(sample.begin(), sample.end(),
                                 [](SearchSetPtr const & set) { return set->GetPredicateId() == P::HOUSE; });
    TEST(it != sample.end(), ());
    auto const & house = dynamic_cast<HouseSet const &>(**it);
    TEST_EQUAL(house.MatchErrors("к339б с1"), 0, ());
    TEST(!house.IsMatch("к339б с2"), ());
  }
  TEST(found, ());
}

// The tokens of the place of a result match its address when they name the place in full: "szank beke" is "Béke
// utca" of Szank. A place which they name in part, or a state, tells less.
UNIT_TEST(SearchV2_OwnPlaceTokensMatch)
{
  using namespace search::v2;
  using P = PredicateT;

  // The street of an id is in the place of the id.
  class PlacesContext : public SpatialContext
  {
  public:
    std::string GetName(Type type, CommonID id) const override
    {
      return type == Type::PLACE ? m_places[id] : std::string("Béke utca");
    }
    PlaceID GetPlace(Type type, CommonID id) const override { return type == Type::STREET ? id : kInvalidPlaceID; }
    uint32_t GetRank(Type type, CommonID id) const override { return type == Type::PLACE ? 100 * (id + 1) : 0; }
    uint8_t GetPopularity(Type type, CommonID id) const override { return type == Type::PLACE ? 40 * (id + 1) : 0; }
    std::vector<std::string> m_places = {"Szank", "Szank Puszta"};
  };
  PlacesContext context;
  TEST(context.m_tokenizer.Set("szank beke "), ());

  // {the tokens in the names, the place tokens name a place of the street in full}
  auto const matched = [&](uint32_t id, SearchResult::Parse const & parse)
  {
    SearchResult::Street street;
    street.m_id = id;
    street.Calc(SearchResult::PreResult::Match{}, parse, context);
    return std::pair<int, bool>(street.m_signals.m_matchedTokens, static_cast<bool>(street.m_signals.m_placeFull));
  };
  TEST_EQUAL(matched(0, {P::PLACE, P::STREET}), std::pair(1, true), ());
  TEST_EQUAL(matched(1, {P::PLACE, P::STREET}), std::pair(1, false), ());
  // A token which the reading takes for a state names the town of the street in full too.
  TEST_EQUAL(matched(0, {P::STATE, P::STREET}), std::pair(1, true), ());

  // The size and the fame of the place which the place tokens name in full: Szank, not Szank Puszta of the street 1.
  auto const place = [&](uint32_t id)
  {
    SearchResult::Street street;
    street.m_id = id;
    street.Calc(SearchResult::PreResult::Match{}, {P::PLACE, P::STREET}, context);
    return std::pair<int, int>(street.m_signals.m_placePopulation, street.m_signals.m_placePopularity);
  };
  TEST_EQUAL(place(0), std::pair(100, 40), ());
  TEST_EQUAL(place(1), std::pair(0, 0), ());

  // The part of the name of the street which the query has: a half of "Béke utca", the settings of the test have no
  // Hungarian street types.
  using Part = std::pair<int, int>;
  auto const part = [&](uint32_t id, SearchResult::Parse const & parse)
  {
    SearchResult::Street street;
    street.m_id = id;
    street.Calc(SearchResult::PreResult::Match{}, parse, context);
    auto const & s = street.m_signals;
    return Part(s.m_namePart.m_matched, s.m_namePart.m_words);
  };
  TEST_EQUAL(part(0, {P::PLACE, P::STREET}), Part(1, 2), ());
  TEST_EQUAL(part(1, {P::COUNT, P::STREET}), Part(1, 2), ());
}

// A run of place tokens is the name of a place by the names which it has: the other tokens name a place which holds
// it. "kuzey lefkoşa" of the capital Lefkoşa in the borrowed city Kuzey Lefkoşa.
// A house without a street has the address of its nearest place, the first one of its address.
UNIT_TEST(SearchV2_PlaceAddress)
{
  using namespace search::v2;
  using P = PredicateT;

  // The houses 0 and 1 are in the village Dabie of the district Brezno, the house 2 is in the town Brezno of that
  // district. The house 1 is on a street.
  class PlacesContext : public SpatialContext
  {
  public:
    enum : PlaceID
    {
      kVillage,
      kTown,
      kDistrict
    };
    std::string GetName(Type type, CommonID id) const override
    {
      if (type == Type::PLACE)
        return id == kVillage ? "Dabie" : "Brezno";
      return type == Type::STREET ? "Skolska" : std::string();
    }
    PlaceID GetPlace(Type type, CommonID id) const override
    {
      if (type == Type::POI)
        return id == 2 ? kTown : kVillage;
      return type == Type::PLACE && id != kDistrict ? kDistrict : kInvalidPlaceID;
    }
    std::string GetPoiHN(PoiID) const override { return "14"; }
    StreetID GetPoiStreet(PoiID id) const override { return id == 1 ? 0 : kInvalidStreetID; }
  };
  PlacesContext context;

  // {the address in full, the matched tokens}
  using Address = std::pair<bool, int>;
  auto const address = [&](std::string const & query, uint32_t id, SearchResult::Parse const & parse)
  {
    TEST(context.m_tokenizer.Set(query), (query));
    SearchResult::Poi poi;
    poi.m_id = id;
    auto const it = std::find(parse.begin(), parse.end(), P::HOUSE);
    auto const hnIndex = static_cast<int8_t>(it == parse.end() ? -1 : it - parse.begin());
    poi.Calc(SearchResult::PreResult::Match{.m_hnIndex = hnIndex}, parse, context);
    auto const & s = poi.m_signals;
    return Address(s.m_addressFull, s.m_matchedTokens);
  };

  SearchResult::Parse const placeHouse{P::PLACE, P::HOUSE};
  // The house of the village without a street: the village and the number are its address.
  TEST(address("dabie 14 ", 0, placeHouse) == Address(true, 2), ());
  // The house of a street of the village: its address has the street.
  TEST(address("dabie 14 ", 1, placeHouse) == Address(false, 1), ());
  // The district is not the nearest place of a house of the village, it is no address of the house.
  TEST(address("brezno 14 ", 0, placeHouse) == Address(false, 1), ());
  // The town of the name of its district is the nearest place of its house.
  TEST(address("brezno 14 ", 2, placeHouse) == Address(true, 2), ());
  // Another number.
  TEST(address("dabie 15 ", 0, placeHouse) == Address(false, 1), ());
  // Without a house number the place is no address: its token is not one of the names of the POI.
  TEST(address("dabie ", 0, {P::PLACE}) == Address(false, 0), ());
}

UNIT_TEST(SearchV2_PlaceReadingByNames)
{
  using namespace search::v2;
  using P = PredicateT;

  class NamesContext : public SpatialContext
  {
  public:
    std::string GetName(Type, CommonID id) const override { return m_names[id]; }
    std::vector<std::string> m_names = {"Lefkoşa", "Kuzey Lefkoşa", "Nicosia"};
  };
  NamesContext context;
  TEST(context.m_tokenizer.Set("kuzey lefkoşa "), ());
  using Parse = SearchResult::Parse;
  TEST_EQUAL(SearchResult::GetPlaceReading(context, 0, {P::PLACE, P::PLACE}), Parse({P::STATE, P::PLACE}), ());
  // A name of every token, or of none of them: the run is the name.
  TEST_EQUAL(SearchResult::GetPlaceReading(context, 1, {P::PLACE, P::PLACE}), Parse({P::PLACE, P::PLACE}), ());
  TEST_EQUAL(SearchResult::GetPlaceReading(context, 2, {P::PLACE, P::PLACE}), Parse({P::PLACE, P::PLACE}), ());
  // A single place token, and the tokens of a state, stay.
  TEST_EQUAL(SearchResult::GetPlaceReading(context, 0, {P::STATE, P::PLACE}), Parse({P::STATE, P::PLACE}), ());
}

// A name of category words only: "hotel" of the cafe "Hotel", not "western province".
UNIT_TEST(SearchV2_NameCategoryTokens)
{
  using namespace search::v2;
  using P = PredicateT;
  // "hotel paris": "hotel" makes a whole category name.
  TEST_EQUAL(SearchResult::GetNameCategoryTokens({P::POI, P::PLACE}, Type::POI, 0b01), 1, ());
  TEST_EQUAL(SearchResult::GetNameCategoryTokens({P::POI, P::POI}, Type::POI, 0b11), 2, ());
  // "western province": a name with a category word.
  TEST_EQUAL(SearchResult::GetNameCategoryTokens({P::PLACE, P::PLACE}, Type::PLACE, 0b10), 0, ());
  // The category of a category reading is no name.
  TEST_EQUAL(SearchResult::GetNameCategoryTokens({P::CATEGORY}, Type::POI, 0b1), 0, ());
}

// The part of a name which the tokens match: its words which the query has, with typos, and all its words but the
// street types of a street.
UNIT_TEST(SearchV2_NamePart)
{
  using namespace search::v2;

  SpatialContext context;
  auto const part = [&](std::string const & query, Type type, std::string const & name, uint32_t mask)
  {
    TEST(context.m_tokenizer.Set(query), (query));
    auto const res = SearchResult::GetNamePart(context, type, name, mask);
    return std::pair(res.m_matched, res.m_words);
  };
  using Part = std::pair<size_t, size_t>;
  TEST_EQUAL(part("bryansk oblast ", Type::PLACE, "Bryansk Oblast", 0b11), Part(2, 2), ());
  TEST_EQUAL(part("bryansk oblast ", Type::PLACE, "Bryansk Oblast", 0b10), Part(1, 2), ());
  // The words of a name which the tokens begin while the word is typed are still to come.
  TEST_EQUAL(part("heide park", Type::POI, "Heide Park Resort", 0b11), Part(3, 3), ());
  TEST_EQUAL(part("heide park ", Type::POI, "Heide Park Resort", 0b11), Part(2, 3), ());
  TEST_EQUAL(part("alpha", Type::POI, "Alpha Beta", 0b1), Part(2, 2), ());
  TEST_EQUAL(part("alpha ", Type::POI, "Alpha Beta", 0b1), Part(1, 2), ());
  TEST_EQUAL(part("park", Type::POI, "Heide Park Resort", 0b1), Part(1, 3), ());
  TEST_EQUAL(part("park ", Type::POI, "Heide Park Resort", 0b1), Part(1, 3), ());
  TEST_EQUAL(part("lermntov ", Type::POI, "Lermontov", 0b1), Part(1, 1), ());
  TEST_EQUAL(part("lenina ", Type::STREET, "Lenina Street", 0b1), Part(1, 1), ());
  TEST_EQUAL(part("lenina ", Type::POI, "Lenina Street", 0b1), Part(1, 2), ());
  TEST_EQUAL(part("pizza ", Type::POI, "Heide Park Resort", 0b1), Part(0, 3), ());
  // A stop word goes with the name.
  TEST_EQUAL(part("gässle ", Type::POI, "Im Gässle", 0b1), Part(1, 1), ());
}

// The words and the numbers of a full name go in the order of the query.
UNIT_TEST(SearchV2_FullNameInOrder)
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
  TEST(fullName("street 1 lane 4 ", 0, street) == FullName::OfQuery, ());
  TEST(fullName("lane street 1 4 ", 0, street) == FullName::No, ());
  TEST(fullName("street 4 lane 1 ", 0, street) == FullName::No, ());
  // A number in process names a whole number of the name, it only starts a longer one.
  TEST(fullName("street 1 lane 4", 0, street) == FullName::OfQuery, ());
  TEST(fullName("street 1 lane 4", 2, street) == FullName::No, ());
  TEST(fullName("street 1 lane 4", 3, street) == FullName::No, ());
}

// A street goes by its name with the street type at the other end: a language puts the type before or after the name.
UNIT_TEST(SearchV2_StreetTypeAtOtherEnd)
{
  using namespace search::v2;
  using P = PredicateT;
  using FullName = SearchResult::FullName;

  class NamedContext : public SpatialContext
  {
  public:
    std::string GetName(Type, CommonID id) const override { return m_names[id]; }
    std::vector<std::string> m_names = {"Центральная улица", "Street 14", "Улица Ленина"};
  };
  NamedContext context;
  auto const names = [&](std::string const & query, uint32_t id)
  {
    TEST(context.m_tokenizer.Set(query), (query));
    SearchResult::Street street;
    street.m_id = id;
    street.Calc(SearchResult::PreResult::Match{}, SearchResult::Parse(context.m_tokenizer.GetCount(), P::STREET),
                context);
    FullName const fullName = street.m_signals.m_fullName;
    return std::make_pair(fullName, street.m_signals.m_nameStart == NameStart::Whole);
  };
  auto const whole = std::make_pair(FullName::OfQuery, true);

  TEST(names("центральная улица ", 0) == whole, ());
  TEST(names("улица центральная ", 0) == whole, ());
  TEST(names("ленина улица ", 2) == whole, ());
  // A number goes with its type in its order: "14 Street" and "Street 14" are two streets of Kuwait.
  TEST(names("street 14 ", 1) == whole, ());
  TEST(names("14 street ", 1) == std::make_pair(FullName::No, false), ());
}

// A street type is a word of the name of a street, though the roads have a category of such names: "avenue road"
// names the street "Avenue Road", and the POI "Avenue Road" by the words of a category.
UNIT_TEST(SearchV2_StreetTypeIsNoCategoryWord)
{
  using namespace search::v2;
  using P = PredicateT;

  class NamedContext : public SpatialContext
  {
  public:
    std::string GetName(Type, CommonID) const override { return "Avenue Road"; }
  };
  NamedContext context;
  TEST(context.m_tokenizer.Set("avenue road "), ());
  // Both words are names of the category of the roads and street types.
  context.m_categoryTokens = 0b11;
  context.m_streetTypeTokens = 0b11;

  TEST_EQUAL(context.GetCategoryTokens(Type::STREET), 0, ());
  TEST_EQUAL(context.GetCategoryTokens(Type::POI), 0b11, ());

  SearchResult::Street street;
  street.m_id = 0;
  street.Calc(SearchResult::PreResult::Match{}, {P::STREET, P::STREET}, context);
  TEST_EQUAL(street.m_signals.m_matchedTokens, 2, ());
  TEST_EQUAL(SearchResult::GetNameCategoryTokens({P::STREET, P::STREET}, Type::STREET,
                                                 context.GetCategoryTokens(Type::STREET)),
             0, ());

  SearchResult::Poi poi;
  poi.m_id = 0;
  poi.Calc(SearchResult::PreResult::Match{}, {P::POI, P::POI}, context);
  TEST_EQUAL(poi.m_signals.m_matchedTokens, 0, ());
  TEST_EQUAL(SearchResult::GetNameCategoryTokens({P::POI, P::POI}, Type::POI, context.GetCategoryTokens(Type::POI)), 2,
             ());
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
      return type == Type::STREET ? m_streets[id] : (id == 7 ? "Subway" : std::string());
    }
    std::string GetPoiHN(PoiID id) const override { return m_houses[id]; }
    bool IsAddressInterpolation(PoiID id) const override { return id == 5; }
    StreetID GetPoiStreet(PoiID id) const override { return id; }

    std::vector<std::string> m_streets = {"Landstrasse",     "Alte Landstrasse", "улица Ленина", "Ленинская улица",
                                          "проспект Ленина", "Avenida Santa Fe", "Main Street",  "Wood Avenue"};
    // An interpolation has the range of its house numbers.
    std::vector<std::string> m_houses = {"8", "8", "5", "5", "5", "1102:1200", "12-16", "1552"};
  };
  AddressContext context;

  using FullName = SearchResult::FullName;
  // {the full name of the POI, the street in full, the street without its type, the matched tokens, the house number
  // of the query is the one of the POI}
  using Address = std::tuple<FullName, bool, bool, size_t, bool>;
  auto const address = [&](std::string const & query, uint32_t id, SearchResult::Parse const & parse)
  {
    TEST(context.m_tokenizer.Set(query), (query));
    SearchResult::Poi poi;
    poi.m_id = id;
    auto const it = std::find(parse.begin(), parse.end(), P::HOUSE);
    auto const hnIndex = static_cast<int8_t>(it == parse.end() ? -1 : it - parse.begin());
    poi.Calc(SearchResult::PreResult::Match{.m_hnIndex = hnIndex}, parse, context);
    auto const & s = poi.m_signals;
    return Address(s.m_fullName, s.m_streetFull, s.m_streetWithoutType, s.m_matchedTokens, s.m_exactHouseNumber);
  };

  // "Landstrasse 8" is not the house of "Alte Landstrasse".
  SearchResult::Parse const streetHouse{P::STREET, P::HOUSE};
  TEST(address("landstrasse 8 ", 0, streetHouse) == Address(FullName::No, true, false, 2, true), ());
  TEST(address("landstrasse 8 ", 1, streetHouse) == Address(FullName::No, false, false, 2, true), ());

  // The street goes without its type when the query has none. "ленинская" is not the token "ленина".
  TEST(address("ленина 5 ", 2, streetHouse) == Address(FullName::No, false, true, 2, true), ());
  TEST(address("ленина 5 ", 3, streetHouse) == Address(FullName::No, false, false, 1, true), ());

  // A query with a street type names the street with it: "проспект" is not "улица".
  SearchResult::Parse const typedStreetHouse{P::STREET, P::STREET, P::HOUSE};
  TEST(address("улица ленина 5 ", 2, typedStreetHouse) == Address(FullName::No, true, false, 3, true), ());
  TEST(address("улица ленина 5 ", 4, typedStreetHouse) == Address(FullName::No, false, false, 2, true), ());
  // Also when the reading leaves the type of the query out.
  SearchResult::Parse const leftOutType{P::COUNT, P::STREET, P::HOUSE};
  TEST(address("улица ленина 5 ", 4, leftOutType) == Address(FullName::No, false, false, 2, true), ());

  // An interpolation which the core takes for the house number has it exactly, a house of a range does not.
  SearchResult::Parse const twoWordStreetHouse{P::STREET, P::STREET, P::HOUSE};
  TEST(address("santa fe 1176 ", 5, twoWordStreetHouse) == Address(FullName::No, false, true, 3, true), ());
  TEST(address("main street 14 ", 6, twoWordStreetHouse) == Address(FullName::No, true, false, 2, false), ());

  // A token of the category matches the names and the address without errors only: "food" is the category of "Subway"
  // on "Wood Avenue", "wood" is a word of the street. A left out token matches the address with an error too.
  TEST(address("subway food ", 7, {P::POI, P::CATEGORY}) == Address(FullName::OfParse, false, false, 1, false), ());
  TEST(address("subway wood ", 7, {P::POI, P::CATEGORY}) == Address(FullName::OfParse, false, false, 2, false), ());
  TEST(address("subway food ", 7, {P::POI, P::COUNT}) == Address(FullName::OfParse, false, false, 2, false), ());
  TEST(address("subway wood avenue ", 7, {P::POI, P::STREET, P::STREET}) ==
           Address(FullName::OfParse, true, false, 3, false),
       ());
}

// The name of a street goes without its street type when the query has none: "santa fe" names "Avenida Santa Fe" in
// full, like the street "Santa Fe", with the signal of it; the candidates of the cut have that full name too.
UNIT_TEST(SearchV2_StreetNameWithoutType)
{
  using namespace search::v2;
  using P = PredicateT;

  class StreetsContext : public SpatialContext
  {
  public:
    std::string GetName(Type type, CommonID id) const override
    {
      return type == Type::STREET ? m_streets[id] : std::string();
    }
    std::vector<std::string> m_streets = {"Avenida Santa Fe", "Santa Fe",  "Red Lion Street",
                                          "Avenida",          "14 Street", "34th Avenue"};
  };
  StreetsContext context;

  using FullName = SearchResult::FullName;
  // {the full name, the name start, the name without its street type}
  using Name = std::tuple<FullName, NameStart, bool>;
  auto const name = [&](std::string const & query, uint32_t id, SearchResult::Parse const & parse)
  {
    TEST(context.m_tokenizer.Set(query), (query));
    SearchResult::Street street;
    street.m_id = id;
    street.Calc(SearchResult::PreResult::Match{}, parse, context);
    auto const & s = street.m_signals;
    // The cut reads the same full name.
    TEST_EQUAL(SearchResult::GetFullName(context, Type::STREET, id, parse, true /* withoutTypes */), s.m_fullName,
               (query, id));
    return Name(s.m_fullName, s.m_nameStart, s.m_nameWithoutType);
  };

  SearchResult::Parse const twoWords{P::STREET, P::STREET};
  TEST(name("santa fe ", 0, twoWords) == Name(FullName::OfQuery, NameStart::Whole, true), ());
  TEST(name("santa fe ", 1, twoWords) == Name(FullName::OfQuery, NameStart::Whole, false), ());
  TEST(name("red lion ", 2, twoWords) == Name(FullName::OfQuery, NameStart::Whole, true), ());
  // The street type of the query names the street with it.
  SearchResult::Parse const threeWords{P::STREET, P::STREET, P::STREET};
  TEST(name("avenida santa fe ", 0, threeWords) == Name(FullName::OfQuery, NameStart::Whole, false), ());
  // So does a type which the reading leaves out: "avenida" is not "Santa Fe" without a type.
  TEST(std::get<2>(name("avenida santa fe ", 1, {P::COUNT, P::STREET, P::STREET})) == false, ());
  // A name of a street type only has no name without it, and a number goes with its type.
  TEST(std::get<2>(name("avenida ", 3, {P::STREET})) == false, ());
  TEST(name("14 ", 4, {P::STREET}) == Name(FullName::No, NameStart::Start, false), ());
  // So does an ordinal: "34" and "34th" are no name of "34th Avenue" without its type, while "34 avenue" names it.
  TEST(name("34 ", 5, {P::STREET}) == Name(FullName::No, NameStart::Start, false), ());
  TEST(name("34th ", 5, {P::STREET}) == Name(FullName::No, NameStart::Start, false), ());
  TEST(name("34 avenue ", 5, twoWords) == Name(FullName::OfQuery, NameStart::Whole, false), ());
}

}  // namespace search_v2_tests
