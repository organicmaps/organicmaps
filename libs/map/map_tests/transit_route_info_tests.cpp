#include "testing/testing.hpp"

#include "map/transit/transit_display.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace transit_route_info_tests
{
uint32_t constexpr kRed = 0xFFFF0000;
uint32_t constexpr kBlue = 0xFF0000FF;

void AddRide(TransitRouteInfo & info, std::string const & line, uint32_t color, std::string_view from,
             std::string_view to, bool allowMerge = true)
{
  info.AddStep({TransitType::Subway, 100.0 /* distance */, 60 /* time */, line, color}, allowMerge)
      .AddEdgeStops(from, to);
}

TransitStepInfo MakePedestrianStep(double distance, int time)
{
  return TransitStepInfo(TransitType::Pedestrian, distance, time);
}

UNIT_TEST(TransitRouteInfo_AddStep_SingleEdge)
{
  TransitRouteInfo info;
  AddRide(info, "5", kRed, "A", "B");

  TEST_EQUAL(info.m_steps.size(), 1, ());
  auto const & step = info.m_steps.front();
  TEST_EQUAL(step.m_stopNames, std::vector<std::string>({"A", "B"}), ());
}

UNIT_TEST(TransitRouteInfo_AddStep_MergesSameLine)
{
  TransitRouteInfo info;
  AddRide(info, "5", kRed, "A", "B");
  AddRide(info, "5", kRed, "B", "C");
  AddRide(info, "5", kRed, "C", "D");

  TEST_EQUAL(info.m_steps.size(), 1, ());
  auto const & step = info.m_steps.front();
  TEST_EQUAL(step.m_stopNames, std::vector<std::string>({"A", "B", "C", "D"}), ());
  TEST_ALMOST_EQUAL_ABS(step.m_distanceInMeters, 300.0, 1e-9, ());
  TEST_EQUAL(step.m_timeInSec, 180, ());
}

UNIT_TEST(TransitRouteInfo_AddStep_DifferentLinesDoNotMerge)
{
  TransitRouteInfo info;
  AddRide(info, "5", kRed, "A", "B");
  AddRide(info, "6", kRed, "B", "C");

  TEST_EQUAL(info.m_steps.size(), 2, ());
  TEST_EQUAL(info.m_steps[0].m_stopNames, std::vector<std::string>({"A", "B"}), ());
  TEST_EQUAL(info.m_steps[1].m_stopNames, std::vector<std::string>({"B", "C"}), ());
}

UNIT_TEST(TransitRouteInfo_AddStep_LineChangeWithSameBadgeDoesNotMerge)
{
  TransitRouteInfo info;
  AddRide(info, "5", kRed, "A", "B");
  AddRide(info, "5", kRed, "B", "C", false /* allowMerge */);

  TEST_EQUAL(info.m_steps.size(), 2, ());
  TEST_EQUAL(info.m_steps[0].m_stopNames, std::vector<std::string>({"A", "B"}), ());
  TEST_EQUAL(info.m_steps[1].m_stopNames, std::vector<std::string>({"B", "C"}), ());
}

UNIT_TEST(TransitRouteInfo_AddStep_SameNumberDifferentColorDoNotMerge)
{
  TransitRouteInfo info;
  AddRide(info, "5", kRed, "A", "B");
  AddRide(info, "5", kBlue, "B", "C");

  TEST_EQUAL(info.m_steps.size(), 2, ());
}

UNIT_TEST(TransitRouteInfo_AddStep_PedestrianBreaksMerge)
{
  TransitRouteInfo info;
  AddRide(info, "5", kRed, "A", "B");
  info.AddStep(MakePedestrianStep(50.0, 30));
  AddRide(info, "5", kRed, "C", "D");

  TEST_EQUAL(info.m_steps.size(), 3, ());
  TEST_EQUAL(info.m_steps[0].m_stopNames, std::vector<std::string>({"A", "B"}), ());
  TEST(info.m_steps[1].m_stopNames.empty(), ());
  TEST_EQUAL(info.m_steps[2].m_stopNames, std::vector<std::string>({"C", "D"}), ());
}

UNIT_TEST(TransitRouteInfo_AddStep_PedestrianAggregates)
{
  TransitRouteInfo info;
  info.AddStep(MakePedestrianStep(40.0, 20));
  info.AddStep(MakePedestrianStep(60.0, 30));

  TEST_EQUAL(info.m_steps.size(), 1, ());
  TEST(info.m_steps.front().m_stopNames.empty(), ());
  TEST_ALMOST_EQUAL_ABS(info.m_totalPedestrianDistInMeters, 100.0, 1e-9, ());
  TEST_EQUAL(info.m_totalPedestrianTimeInSec, 50, ());
}

UNIT_TEST(TransitRouteInfo_AddStep_EmptyEndStopNameDoesNotCorruptLeg)
{
  TransitRouteInfo info;
  AddRide(info, "5", kRed, "A", "B");
  AddRide(info, "5", kRed, "", "");
  AddRide(info, "5", kRed, "C", "D");

  TEST_EQUAL(info.m_steps.size(), 1, ());
  auto const & step = info.m_steps.front();
  TEST_EQUAL(step.m_stopNames, std::vector<std::string>({"A", "B", "", "D"}), ());
}

UNIT_TEST(TransitRouteInfo_AddStep_UnnamedExitStillAdvances)
{
  TransitRouteInfo info;
  AddRide(info, "5", kRed, "A", "B");
  AddRide(info, "5", kRed, "B", "");

  TEST_EQUAL(info.m_steps.size(), 1, ());
  auto const & step = info.m_steps.front();
  TEST_EQUAL(step.m_stopNames, std::vector<std::string>({"A", "B", ""}), ());
}
}  // namespace transit_route_info_tests
