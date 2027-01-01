#include "testing/testing.hpp"

#include "routing/base/astar_progress.hpp"

#include <vector>

namespace routing_test
{
using namespace routing;

UNIT_TEST(DirectedAStarProgressCheck)
{
  ms::LatLon start = ms::LatLon(0.0, 1.0);
  ms::LatLon finish = ms::LatLon(0.0, 3.0);
  ms::LatLon middle = ms::LatLon(0.0, 2.0);

  AStarProgress progress;
  progress.AppendSubProgress({start, finish, 1.0 /* contributionCoef */});
  TEST_LESS(progress.UpdateProgress(start, finish), 0.1, ());
  TEST_LESS(progress.UpdateProgress(middle, finish), 51.0, ());
  TEST_GREATER(progress.UpdateProgress(middle, finish), 49.0, ());

  static auto constexpr kEps = 0.001;
  TEST_GREATER(progress.UpdateProgress(finish, finish), AStarProgress::kMaxPercent - kEps, ());

  progress.PushAndDropLastSubProgress();
}

UNIT_TEST(DirectedAStarDegradationCheck)
{
  ms::LatLon start = ms::LatLon(0.0, 1.0);
  ms::LatLon finish = ms::LatLon(0.0, 3.0);
  ms::LatLon middle = ms::LatLon(0.0, 2.0);

  AStarProgress progressFirst;
  progressFirst.AppendSubProgress({start, finish, 1.0 /* contributionCoef */});
  auto value1 = progressFirst.UpdateProgress(middle, finish);
  auto value2 = progressFirst.UpdateProgress(start, finish);
  TEST_LESS_OR_EQUAL(value1, value2, ());

  AStarProgress progressSecond;
  progressSecond.AppendSubProgress({start, finish, 1.0 /* contributionCoef */});
  auto value3 = progressSecond.UpdateProgress(start, finish);
  TEST_GREATER_OR_EQUAL(value1, value3, ());

  progressFirst.PushAndDropLastSubProgress();
  progressSecond.PushAndDropLastSubProgress();
}

UNIT_TEST(RangeCheckTest)
{
  ms::LatLon start = ms::LatLon(0.0, 1.0);
  ms::LatLon finish = ms::LatLon(0.0, 3.0);
  ms::LatLon preStart = ms::LatLon(0.0, 0.0);
  ms::LatLon postFinish = ms::LatLon(0.0, 6.0);

  AStarProgress progress;
  progress.AppendSubProgress({start, finish, 1.0 /* contributionCoef */});
  TEST_EQUAL(progress.UpdateProgress(preStart, finish), 0.0, ());
  TEST_EQUAL(progress.UpdateProgress(postFinish, finish), 0.0, ());
  TEST_EQUAL(progress.UpdateProgress(finish, finish), AStarProgress::kMaxPercent, ());

  progress.PushAndDropLastSubProgress();
}

// The finished stages are reported too, and their small shares are not lost.
UNIT_TEST(AStarProgress_ReportFinishedStages)
{
  AStarProgress progress;
  TEST(!progress.GetPercentToReport(), ());

  std::vector<double> reported;
  for (size_t i = 0; i < 10; ++i)
  {
    progress.AppendSubProgress(AStarSubProgress(0.004 /* contributionCoef */));
    progress.PushAndDropLastSubProgress();
    if (auto const percent = progress.GetPercentToReport())
      reported.push_back(*percent);
    TEST(!progress.GetPercentToReport(), ());
  }

  TEST_EQUAL(reported.size(), 5, (reported));
  TEST_ALMOST_EQUAL_ABS(reported.back(), 0.04 * AStarProgress::kMaxPercent, 1e-9, ());
}

UNIT_TEST(BidirectedAStarProgressCheck)
{
  ms::LatLon start = ms::LatLon(0.0, 0.0);
  ms::LatLon finish = ms::LatLon(0.0, 4.0);
  ms::LatLon fWave = ms::LatLon(0.0, 1.0);
  ms::LatLon bWave = ms::LatLon(0.0, 3.0);

  AStarProgress progress;
  progress.AppendSubProgress({start, finish, 1.0 /* contributionCoef */});
  progress.UpdateProgress(fWave, finish);
  float result = progress.UpdateProgress(bWave, start);
  TEST_GREATER(result, 49.0, ());
  TEST_LESS(result, 51.0, ());

  progress.PushAndDropLastSubProgress();
}
}  //  namespace routing_test
