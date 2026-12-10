#include "testing/testing.hpp"

#include "search-v2/results_aggregator.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>

namespace search_v2_results_aggregator_tests
{
using namespace search::v2;
using PreResult = SearchResult::PreResult;
using FullName = SearchResult::FullName;

// The most which a full name adds to the score of the cut: the gaps of the tests are parts of it.
double FullNameScore()
{
  return std::max(RankingSignals::GetFullNameScore(FullName::OfParse),
                  RankingSignals::GetFullNameScore(FullName::OfQuery));
}

PreResult Make(uint32_t id, double preScore, uint32_t distance = 0, uint32_t parse = 0)
{
  PreResult pre{.m_id = id, .m_cellDistance = distance};
  pre.m_matches[0] = {.m_parse = parse, .m_preScore = static_cast<float>(preScore)};
  pre.m_matchesCount = 1;
  return pre;
}

std::set<uint32_t> GetIds(PreResultAggregator & aggregator)
{
  std::set<uint32_t> ids;
  aggregator.Finish(Type::POI);
  aggregator.ForEach(Type::POI, [&](PreResult const & pre) { ids.insert(pre.m_id); });
  return ids;
}

UNIT_TEST(SearchV2_FullNameScore)
{
  TEST_GREATER(FullNameScore(), 0, ("A full name ranks higher"));
}

// A candidate which the query names in full stays when the ones of higher pre-scores take all the places; the ones
// which a full name could not keep are not asked.
UNIT_TEST(SearchV2_CutKeepsFullName)
{
  size_t constexpr kMaxCount = 20;
  double const step = FullNameScore() / 1000;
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
  // More candidates than the buffer takes: the cut is made many times. The candidates of a much lower pre-score come
  // first.
  for (uint32_t id = 6000; id < 9000; ++id)
    aggregator.Push(Type::POI, Make(id, -2 * FullNameScore()));
  for (uint32_t id = 0; id < 600; ++id)
    aggregator.Push(Type::POI, Make(id, -step * id, id));

  auto const ids = GetIds(aggregator);
  TEST_EQUAL(ids.size(), kMaxCount, ());
  TEST(ids.contains(400) && ids.contains(450), ());
  for (uint32_t id = 0; id + 2 < kMaxCount; ++id)
    TEST(ids.contains(id), (id));
  TEST(!ids.contains(6001), ());

  // A name is read once, and not for the candidates which always have their places, nor for the ones which a full
  // name does not keep.
  for (auto const & [id, count] : asked)
    TEST_EQUAL(count, 1, (id));
  TEST(!asked.contains(0) && !asked.contains(17), ());
  TEST(asked.contains(18) && asked.contains(599), ());
  TEST(!asked.contains(6001), ());
}

// A candidate which was cut comes again by another reading of a higher pre-score: it is asked again, and is named in
// full by that reading.
UNIT_TEST(SearchV2_CutCandidateComesAgain)
{
  size_t constexpr kMaxCount = 20;
  double const step = FullNameScore() / 10000;
  size_t asked = 0;
  auto const fullName = [&asked](Type, PreResult const & pre)
  {
    asked += pre.m_id == 3000 ? 1 : 0;
    return pre.m_id == 3000 && pre.GetBest().m_parse == 1 ? FullName::OfParse : FullName::No;
  };

  PreResultAggregator aggregator;
  aggregator.Init(kMaxCount, fullName);
  aggregator.Push(Type::POI, Make(3000, -step * 2000));
  // The cut is made before the candidate comes again.
  for (uint32_t id = 0; id < 1024; ++id)
    aggregator.Push(Type::POI, Make(id, -step * id, id));
  TEST_EQUAL(asked, 1, ());
  aggregator.Push(Type::POI, Make(3000, -step * 1500, 0, 1 /* parse */));

  auto const ids = GetIds(aggregator);
  TEST_EQUAL(ids.size(), kMaxCount, ());
  TEST(ids.contains(3000), ());
  TEST_EQUAL(asked, 2, ());
}

// A query with too many candidates reads a limited number of names.
UNIT_TEST(SearchV2_CutReadsLimitedNames)
{
  size_t constexpr kMaxCount = 20;
  double const step = FullNameScore() / 100000;
  size_t asked = 0;
  auto const fullName = [&asked](Type, PreResult const &)
  {
    ++asked;
    return FullName::No;
  };
  PreResultAggregator aggregator;
  aggregator.Init(kMaxCount, fullName);
  for (uint32_t id = 0; id < 20000; ++id)
    aggregator.Push(Type::POI, Make(id, -step * id, id));
  TEST_EQUAL(GetIds(aggregator).size(), kMaxCount, ());
  TEST_EQUAL(asked, PreResultAggregator::kMaxNamesRead, ());

  // The next query reads again.
  aggregator.Init(kMaxCount, fullName);
  for (uint32_t id = 0; id < 100; ++id)
    aggregator.Push(Type::POI, Make(id, -step * id, id));
  TEST_EQUAL(GetIds(aggregator).size(), kMaxCount, ());
  TEST_EQUAL(asked, PreResultAggregator::kMaxNamesRead + 80, ());
}

// A full name takes the place of a candidate of a higher pre-score when it adds more than their difference.
// A candidate whose reading has no name reads no name: more of them than the names which the cut reads do not hide
// a full name after them.
UNIT_TEST(SearchV2_CutSkipsReadingsWithoutName)
{
  size_t constexpr kMaxCount = 20;
  double const step = FullNameScore() / 100000;
  uint32_t constexpr kNamed = 5000;
  size_t asked = 0;
  auto const fullName = [&](Type, PreResult const & pre) -> std::optional<FullName>
  {
    if (pre.m_id != kNamed)
      return {};
    ++asked;
    return FullName::OfParse;
  };

  PreResultAggregator aggregator;
  aggregator.Init(kMaxCount, fullName);
  for (uint32_t id = 0; id < 2 * PreResultAggregator::kMaxNamesRead; ++id)
    aggregator.Push(Type::POI, Make(id, -step * id, id));
  aggregator.Push(Type::POI, Make(kNamed, -step * kNamed, kNamed));

  TEST(GetIds(aggregator).contains(kNamed), ());
  TEST_EQUAL(asked, 1, ());
}

UNIT_TEST(SearchV2_CutByScoreWithFullName)
{
  size_t constexpr kMaxCount = 20;
  double const fullNameScore = FullNameScore();
  auto const fullName = [](Type, PreResult const & pre)
  {
    return pre.m_id == 1000 ? FullName::OfParse : pre.m_id == 1001 ? FullName::OfQuery : FullName::No;
  };

  PreResultAggregator aggregator;
  aggregator.Init(kMaxCount, fullName);
  for (uint32_t id = 0; id < kMaxCount; ++id)
    aggregator.Push(Type::POI, Make(id, 0.01 * fullNameScore - id * 1e-6, 100000 + id));
  for (uint32_t id = 100; id < 400; ++id)
    aggregator.Push(Type::POI, Make(id, -0.001 * fullNameScore * id / 400, id));
  aggregator.Push(Type::POI, Make(1000, 0, 5000));
  aggregator.Push(Type::POI, Make(1001, 0, 5000));

  auto const ids = GetIds(aggregator);
  TEST_EQUAL(ids.size(), kMaxCount, ());
  TEST(ids.contains(1001), ());
  TEST(ids.contains(1000), ());
  // The full names take the places of the candidates of the lowest pre-scores.
  for (uint32_t id = 0; id + 2 < kMaxCount; ++id)
    TEST(ids.contains(id), (id));
  TEST(!ids.contains(kMaxCount - 2), ());
  TEST(!ids.contains(kMaxCount - 1), ());
}

// The candidates and the results of an equal score have one order on every platform: an unstable sort does not
// choose which of them the cut keeps.
UNIT_TEST(SearchV2_EqualScoresOrder)
{
  TEST(Make(1, 0.5).Compare(Make(2, 0.5)), ());
  TEST(!Make(2, 0.5).Compare(Make(1, 0.5)), ());
  TEST(Make(2, 0.5, 10 /* distance */).Compare(Make(1, 0.5, 20)), ("The distance goes before the id"));

  SearchResult::Item near, far;
  near.m_id = 2;
  far.m_id = 1;
  near.m_relevance = far.m_relevance = 1.0;
  near.m_distance = 10;
  far.m_distance = 20;
  TEST_LESS(near.Compare(far), 0, ());
  TEST_GREATER(far.Compare(near), 0, ());
  far.m_distance = near.m_distance;
  TEST_LESS(far.Compare(near), 0, ("The id is the last"));
  TEST_EQUAL(near.Compare(near), 0, ());
}

// A result keeps its distinct readings, the best pre-score first: the final rank scores each of them. A reading of
// another sample with the same parse keeps the better one; the errors and the distance follow the best reading.
UNIT_TEST(SearchV2_CandidateKeepsReadings)
{
  PreResultAggregator aggregator;
  aggregator.Init(20 /* maxCount */, [](Type, PreResult const &) { return FullName::No; });

  idset::Errors structural;
  structural.AddStructural(1);
  auto first = Make(1, -1.0, 100, 0 /* parse */);
  first.m_matches[0].m_errorsCount = 1;
  auto house = Make(1, -0.5, 50, 1);
  house.m_matches[0].m_errors = structural;
  house.m_matches[0].m_errorsCount = 1;
  house.m_matches[0].m_hnIndex = 2;
  aggregator.Push(Type::POI, first);
  aggregator.Push(Type::POI, house);
  aggregator.Push(Type::POI, Make(1, -0.7, 70, 0));
  for (uint32_t parse = 2; parse < 2 + PreResult::kMaxMatches; ++parse)
    aggregator.Push(Type::POI, Make(1, -2.0 - parse, 10, parse));

  TEST_EQUAL(aggregator.Finish(Type::POI), 1, ());
  aggregator.ForEach(Type::POI, [](PreResult const & pre)
  {
    TEST_EQUAL(pre.m_matchesCount, PreResult::kMaxMatches, ());
    TEST_EQUAL(pre.GetBest().m_parse, 1, ());
    TEST_EQUAL(pre.GetBest().m_hnIndex, 2, ());
    TEST_EQUAL(pre.GetBest().m_errors.GetStructural(), 1, ());
    TEST_EQUAL(pre.m_cellDistance, 50, ());
    TEST_EQUAL(pre.GetBest().m_errorsCount, 1, ());
    TEST_EQUAL(pre.m_matches[1].m_parse, 0, ());
    TEST_ALMOST_EQUAL_ABS(pre.m_matches[1].m_preScore, -0.7f, 1e-6f, ());
    TEST_EQUAL(pre.m_matches[2].m_parse, 2, ());
    TEST_EQUAL(pre.m_matches[3].m_parse, 3, ());
  });

  // More readings of one pre-score than a candidate keeps: the kept ones and the best of them are the same in any
  // order of the merges, the ones of the first parses. An unstable sort of the candidates of one id gives the order.
  for (bool const reversed : {false, true})
  {
    uint32_t constexpr kCount = PreResult::kMaxMatches + 1;
    auto tied = Make(3, -1.0, 100, reversed ? kCount - 1 : 0);
    for (uint32_t i = 1; i < kCount; ++i)
      tied.Merge(Make(3, -1.0, 100, reversed ? kCount - 1 - i : i));
    TEST_EQUAL(tied.m_matchesCount, PreResult::kMaxMatches, (reversed));
    for (uint32_t i = 0; i < PreResult::kMaxMatches; ++i)
      TEST_EQUAL(tied.m_matches[i].m_parse, i, (reversed));
  }

  // The full name is of the readings of a candidate: one more reading asks for it again, the same ones keep it.
  auto pre = Make(2, -1.0, 100, 0 /* parse */);
  pre.m_fullName = FullName::No;
  pre.Merge(Make(2, -2.0, 100, 0));
  TEST(pre.m_fullName.has_value(), ());
  pre.Merge(Make(2, -1.0, 100, 1));
  TEST(!pre.m_fullName.has_value(), ());
  auto asked = Make(2, -1.0, 100, 1);
  asked.m_fullName = FullName::OfParse;
  pre.Merge(asked);
  TEST(pre.m_fullName == FullName::OfParse, ());
}
}  // namespace search_v2_results_aggregator_tests
