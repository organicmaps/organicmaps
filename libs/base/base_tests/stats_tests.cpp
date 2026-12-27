#include "testing/testing.hpp"

#include "base/stats.hpp"

namespace stats_tests
{
UNIT_TEST(AverageStats_EmptyAndNegativeSamples)
{
  base::AverageStats<int> stats;
  TEST_EQUAL(stats.GetCount(), 0, ());
  TEST_EQUAL(stats.GetTotal(), 0, ());
  TEST_EQUAL(stats.GetMin(), 0, ());
  TEST_EQUAL(stats.GetMax(), 0, ());
  TEST_EQUAL(stats.GetAverage(), 0.0, ());

  stats(-8);
  stats(-2);
  stats(-5);
  TEST_EQUAL(stats.GetCount(), 3, ());
  TEST_EQUAL(stats.GetTotal(), -15, ());
  TEST_EQUAL(stats.GetMin(), -8, ());
  TEST_EQUAL(stats.GetMax(), -2, ());
  TEST_EQUAL(stats.GetAverage(), -5.0, ());
}
}  // namespace stats_tests
