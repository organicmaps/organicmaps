#include "testing/testing.hpp"

#include "map/map_tests/transit_test_helpers.hpp"

namespace transit_accounting_tests
{
UNIT_TEST(TransitDisplay_GatesAndTransfersCountAsWalking)
{
  transit_tests::Fixture fixture;
  auto display = fixture.MakeDisplay();
  auto const segments = transit_tests::MakeMixedSegments({10, 70, 190, 230, 350, 410, 420}, true);
  auto const info = transit_tests::ProcessSubroutes(display, segments, {segments.size()});

  TEST_EQUAL(info.m_totalTimeInSec, 420, ());
  TEST_EQUAL(transit_tests::StepTimeSum(info), info.m_totalTimeInSec, ());
  TEST_EQUAL(info.m_totalDistInMeters, 70, ());
  TEST_EQUAL(info.m_totalPedestrianTimeInSec, 180, ());
  TEST_EQUAL(info.m_totalPedestrianDistInMeters, 50, ());
  TEST_EQUAL(info.m_steps.size(), 5, ());
  TEST_EQUAL(info.m_steps[0].m_timeInSec, 70, ());
  TEST_EQUAL(info.m_steps[2].m_type, TransitType::Pedestrian, ());
  TEST_EQUAL(info.m_steps[2].m_timeInSec, 40, ());
  TEST_EQUAL(info.m_steps[4].m_timeInSec, 70, ());
}

UNIT_TEST(TransitDisplay_WaypointBeforeExitPreservesWalking)
{
  transit_tests::Fixture fixture;
  auto const segments = transit_tests::MakeMixedSegments({10, 70, 190, 230, 350, 410, 420}, true);
  auto wholeDisplay = fixture.MakeDisplay();
  auto const whole = transit_tests::ProcessSubroutes(wholeDisplay, segments, {segments.size()});
  auto splitDisplay = fixture.MakeDisplay();
  auto const split = transit_tests::ProcessSubroutes(splitDisplay, segments, {5, 7});

  TEST_EQUAL(split.m_totalTimeInSec, whole.m_totalTimeInSec, ());
  TEST_EQUAL(transit_tests::StepTimeSum(split), split.m_totalTimeInSec, ());
  TEST_EQUAL(split.m_totalPedestrianTimeInSec, whole.m_totalPedestrianTimeInSec, ());
  TEST_EQUAL(split.m_totalPedestrianDistInMeters, whole.m_totalPedestrianDistInMeters, ());
  TEST_EQUAL(split.m_steps.size(), 6, ());
  TEST_EQUAL(split.m_steps[4].m_type, TransitType::IntermediatePoint, ());
  TEST_EQUAL(split.m_steps[4].m_intermediateIndex, 0, ());
  TEST_EQUAL(split.m_steps[5].m_timeInSec, 70, ());
}

UNIT_TEST(TransitDisplay_ZeroDurationConnectionsKeepTheirDistance)
{
  transit_tests::Fixture fixture;
  auto display = fixture.MakeDisplay();
  auto const segments = transit_tests::MakeMixedSegments({10, 10, 130, 130, 250, 250, 260}, true);
  auto const info = transit_tests::ProcessSubroutes(display, segments, {segments.size()});
  TEST_EQUAL(transit_tests::StepTimeSum(info), 260, ());
  TEST_EQUAL(info.m_totalPedestrianTimeInSec, 20, ());
  TEST_EQUAL(info.m_totalPedestrianDistInMeters, 50, ());
  TEST_EQUAL(info.m_steps.size(), 5, ());
  TEST_EQUAL(info.m_steps[2].m_type, TransitType::Pedestrian, ());
  TEST_EQUAL(info.m_steps[2].m_timeInSec, 0, ());
  TEST_EQUAL(info.m_steps[2].m_distanceInMeters, 10, ());
}
}  // namespace transit_accounting_tests
