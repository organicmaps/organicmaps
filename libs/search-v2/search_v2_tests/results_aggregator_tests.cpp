#include "testing/testing.hpp"

#include "search-v2/results_aggregator.hpp"

#include <cstdint>
#include <map>
#include <set>

namespace search_v2_results_aggregator_tests
{
using namespace search::v2;
using PreResult = SearchResult::PreResult;
using FullName = SearchResult::FullName;

PreResult Make(uint32_t id, uint32_t relevance, uint32_t distance, uint8_t errors = 0)
{
  return {.m_id = id, .m_relevance = relevance, .m_cellDistance = distance, .m_errorsCount = errors, .m_hnIndex = -1};
}

std::set<uint32_t> GetIds(PreResultAggregator & aggregator)
{
  std::set<uint32_t> ids;
  aggregator.Finish(Type::POI);
  aggregator.ForEach(Type::POI, [&](PreResult const & pre) { ids.insert(pre.m_id); });
  return ids;
}

// A candidate which the query names in full stays when the nearer ones take all the places.
UNIT_TEST(SearchV2_CutKeepsFullName)
{
  size_t constexpr kMaxCount = 20;
  // The far 400 and 450 are named in full, 6001 too but with an error.
  std::map<uint32_t, size_t> asked;
  auto const fullName = [&](Type, PreResult const & pre)
  {
    ++asked[pre.m_id];
    switch (pre.m_id)
    {
    case 400: return FullName::OfQuery;
    case 450:
    case 6001: return FullName::OfParse;
    default: return FullName::No;
    }
  };

  PreResultAggregator aggregator;
  aggregator.Init(kMaxCount, fullName);
  // More candidates than the buffer takes: the cut is made many times. The ones with an error come first.
  for (uint32_t id = 6000; id < 9000; ++id)
    aggregator.Push(Type::POI, Make(id, 4, 0 /* distance */, 1 /* errors */));
  for (uint32_t id = 0; id < 600; ++id)
    aggregator.Push(Type::POI, Make(id, 4 /* relevance */, id /* distance */));

  auto const ids = GetIds(aggregator);
  TEST_EQUAL(ids.size(), kMaxCount, ());
  TEST(ids.contains(400) && ids.contains(450), ());
  for (uint32_t id = 0; id + 2 < kMaxCount; ++id)
    TEST(ids.contains(id), (id));

  // A name is read once, and not for the candidates which always have their places.
  for (auto const & [id, count] : asked)
    TEST_EQUAL(count, 1, (id));
  TEST(!asked.contains(0) && !asked.contains(17), ());
  TEST(asked.contains(18) && asked.contains(599), ());
}

// A candidate which was cut comes again from another sample and is asked again: now it is named in full.
UNIT_TEST(SearchV2_CutCandidateComesAgain)
{
  size_t constexpr kMaxCount = 20;
  size_t asked = 0;
  auto const fullName = [&asked](Type, PreResult const & pre)
  {
    asked += pre.m_id == 3000 ? 1 : 0;
    return pre.m_id == 3000 && pre.m_nameParse == 1 ? FullName::OfParse : FullName::No;
  };

  PreResultAggregator aggregator;
  aggregator.Init(kMaxCount, fullName);
  aggregator.Push(Type::POI, Make(3000, 4, 5000));
  // The cut is made before the candidate comes again.
  for (uint32_t id = 0; id < 1024; ++id)
    aggregator.Push(Type::POI, Make(id, 4, id));
  TEST_EQUAL(asked, 1, ());
  auto candidate = Make(3000, 4, 5000);
  candidate.m_parse = candidate.m_nameParse = 1;
  aggregator.Push(Type::POI, candidate);

  auto const ids = GetIds(aggregator);
  TEST_EQUAL(ids.size(), kMaxCount, ());
  TEST(ids.contains(3000), ());
  TEST_EQUAL(asked, 2, ());
}

// A query with too many candidates reads a limited number of names.
UNIT_TEST(SearchV2_CutReadsLimitedNames)
{
  size_t constexpr kMaxCount = 20;
  size_t asked = 0;
  PreResultAggregator aggregator;
  aggregator.Init(kMaxCount, [&asked](Type, PreResult const &)
  {
    ++asked;
    return FullName::No;
  });
  for (uint32_t id = 0; id < 20000; ++id)
    aggregator.Push(Type::POI, Make(id, 4, id));
  TEST_EQUAL(GetIds(aggregator).size(), kMaxCount, ());
  TEST_EQUAL(asked, PreResultAggregator::kMaxNamesRead, ());

  // The next query reads again.
  aggregator.Init(kMaxCount, [&asked](Type, PreResult const &)
  {
    ++asked;
    return FullName::No;
  });
  for (uint32_t id = 0; id < 100; ++id)
    aggregator.Push(Type::POI, Make(id, 4, id));
  TEST_EQUAL(GetIds(aggregator).size(), kMaxCount, ());
  TEST_EQUAL(asked, PreResultAggregator::kMaxNamesRead + 80, ());
}

// The full name is asked of the candidates with the fewest errors.
UNIT_TEST(SearchV2_CutAsksBestCandidates)
{
  size_t constexpr kMaxCount = 20;
  std::set<uint32_t> asked;
  auto const fullName = [&asked](Type, PreResult const & pre)
  {
    asked.insert(pre.m_id);
    return pre.m_id == 150 ? FullName::OfQuery : FullName::No;
  };

  // All the candidates have an error: the far one named in full stays.
  PreResultAggregator aggregator;
  aggregator.Init(kMaxCount, fullName);
  for (uint32_t id = 100; id < 200; ++id)
    aggregator.Push(Type::POI, Make(id, 4, id, 1 /* errors */));
  TEST(GetIds(aggregator).contains(150), ());
  // The ones which are cut, with the one whose place the named candidate takes.
  TEST_EQUAL(asked.size(), 81, ());
  TEST(asked.contains(119) && asked.contains(199), ());

  // Some candidates have no errors: the other ones are cut by the distance.
  asked.clear();
  aggregator.Init(kMaxCount, fullName);
  for (uint32_t id = 0; id < 3; ++id)
    aggregator.Push(Type::POI, Make(id, 4, id));
  for (uint32_t id = 100; id < 200; ++id)
    aggregator.Push(Type::POI, Make(id, 4, id, 1 /* errors */));
  auto const ids = GetIds(aggregator);
  TEST_EQUAL(ids.size(), kMaxCount, ());
  TEST(!ids.contains(150), ());
  TEST(asked.empty(), ());
}

// A full name is above any sample, a name of the whole query above a name of a part of it.
UNIT_TEST(SearchV2_CutByRelevanceWithFullName)
{
  size_t constexpr kMaxCount = 20;
  auto const fullName = [](Type, PreResult const & pre)
  {
    return pre.m_id == 1000 ? FullName::OfParse : pre.m_id == 1001 ? FullName::OfQuery : FullName::No;
  };

  PreResultAggregator aggregator;
  aggregator.Init(kMaxCount, fullName);
  // The samples of the far candidates rank higher.
  uint32_t constexpr kRelevance = 4;
  for (uint32_t id = 0; id < kMaxCount; ++id)
    aggregator.Push(Type::POI, Make(id, kRelevance + 100, 100000 + id));
  for (uint32_t id = 100; id < 400; ++id)
    aggregator.Push(Type::POI, Make(id, kRelevance, id));
  aggregator.Push(Type::POI, Make(1000, kRelevance, 5000));
  aggregator.Push(Type::POI, Make(1001, kRelevance, 5000));

  auto const ids = GetIds(aggregator);
  TEST_EQUAL(ids.size(), kMaxCount, ());
  TEST(ids.contains(1001), ());
  TEST(ids.contains(1000), ());
  // The full names take the places of the farthest candidates.
  for (uint32_t id = 0; id + 2 < kMaxCount; ++id)
    TEST(ids.contains(id), (id));
  TEST(!ids.contains(kMaxCount - 2), ());
  TEST(!ids.contains(kMaxCount - 1), ());

  // Names of the whole query take the places however higher the samples of the kept candidates rank: the nearest of
  // the dropped candidates are asked, and the kept ones, not all of them.
  size_t asked = 0;
  aggregator.Init(kMaxCount, [&asked](Type, PreResult const & pre)
  {
    ++asked;
    return pre.m_id >= 100 ? FullName::OfQuery : FullName::No;
  });
  for (uint32_t id = 0; id < kMaxCount; ++id)
    aggregator.Push(Type::POI, Make(id, kRelevance + 20000, 100000 + id));
  for (uint32_t id = 100; id < 400; ++id)
    aggregator.Push(Type::POI, Make(id, kRelevance, id));
  auto const named = GetIds(aggregator);
  TEST_EQUAL(named.size(), kMaxCount, ());
  for (uint32_t id = 100; id < 100 + kMaxCount; ++id)
    TEST(named.contains(id), (id));
  TEST_LESS_OR_EQUAL(asked, 2 * kMaxCount, ());
}

// The full name is the one of the parse which names the candidate best.
UNIT_TEST(SearchV2_CutAsksFullNameOfNameParse)
{
  size_t constexpr kMaxCount = 20;
  auto const fullName = [](Type, PreResult const & pre)
  { return pre.m_id == 1000 && pre.m_nameParse == 1 ? FullName::OfQuery : FullName::No; };

  PreResultAggregator aggregator;
  aggregator.Init(kMaxCount, fullName);
  for (uint32_t id = 0; id < 100; ++id)
    aggregator.Push(Type::POI, Make(id, 4, id));
  // The same far candidate by two samples: the second parse gives it more tokens.
  auto candidate = Make(1000, 4, 5000);
  candidate.m_ownTokens = 1;
  aggregator.Push(Type::POI, candidate);
  candidate.m_relevance = 2;
  candidate.m_parse = candidate.m_nameParse = 1;
  candidate.m_ownTokens = 2;
  aggregator.Push(Type::POI, candidate);

  TEST(GetIds(aggregator).contains(1000), ());
}

// A POI of a category query comes from the sample of the category and from the sample of its name, which has
// a bigger relevance: the sample of the category stands for it, unless it has more errors.
UNIT_TEST(SearchV2_CategorySampleStandsForResult)
{
  PreResultAggregator aggregator;
  aggregator.Init(20 /* maxCount */, [](Type, PreResult const &) { return FullName::No; });

  auto const push = [&](uint32_t id, uint32_t relevance, uint8_t errors, bool pureCategory)
  {
    auto pre = Make(id, relevance, 0 /* distance */, errors);
    pre.m_pureCategory = pureCategory;
    aggregator.Push(Type::POI, pre);
  };
  push(1, 9 /* relevance */, 0 /* errors */, false /* pureCategory */);
  push(1, 4, 0, true);
  push(2, 9, 0, false);
  push(2, 4, 1, true);

  TEST_EQUAL(aggregator.Finish(Type::POI), 2, ());
  aggregator.ForEach(Type::POI, [](PreResult const & pre)
  {
    TEST_EQUAL(pre.m_pureCategory, pre.m_id == 1, (pre.m_id));
    TEST_EQUAL(pre.m_relevance, pre.m_id == 1 ? 4 : 9, (pre.m_id));
    TEST_EQUAL(pre.m_errorsCount, 0, (pre.m_id));
  });
}
}  // namespace search_v2_results_aggregator_tests
