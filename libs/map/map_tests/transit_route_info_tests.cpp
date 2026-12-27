#include "testing/testing.hpp"

#include "map/transit/transit_display.hpp"

namespace transit_route_info_tests
{
UNIT_TEST(TransitRouteInfo_WalkingSteps)
{
  TransitRouteInfo info;
  info.AddPedestrianStep(40.0, 20);
  info.AddPedestrianStep(60.0, 30);
  info.m_steps.emplace_back().m_type = TransitType::IntermediatePoint;
  info.AddPedestrianStep(10.0, 5);

  TEST_EQUAL(info.m_steps.size(), 3, ());
  TEST_EQUAL(info.m_steps.front().m_distanceInMeters, 100.0, ());
  TEST_EQUAL(info.m_steps.front().m_timeInSec, 50, ());
  TEST_EQUAL(info.m_steps.back().m_distanceInMeters, 10.0, ());
  TEST_EQUAL(info.m_totalPedestrianDistInMeters, 110.0, ());
  TEST_EQUAL(info.m_totalPedestrianTimeInSec, 55, ());
}
}  // namespace transit_route_info_tests
