#include "testing/testing.hpp"

#include "generator/generator_tests_support/test_with_custom_mwms.hpp"

#include "map/transit/transit_display.hpp"

#include "platform/duration.hpp"

#include "transit/transit_graph_data.hpp"

#include "coding/files_container.hpp"

#include "base/strings_bundle.hpp"

#include <numeric>
#include <vector>

namespace transit_display_tests
{
namespace
{
routing::RouteSegment MakeSegment(size_t index, double time, double lengthMeters = 10.0)
{
  routing::RouteSegment segment(routing::Segment(0, 0, index, true), routing::turns::TurnItem(),
                                geometry::PointWithAltitude({(index + 1) * 0.00001, 0}, 0),
                                routing::RouteSegment::RoadNameInfo());
  segment.SetDistancesAndTime((index + 1) * lengthMeters, (index + 1) * 0.00001, time);
  return segment;
}

class Fixture : public generator::tests_support::TestWithCustomMwms
{
public:
  Fixture()
    : m_reader(m_dataSource, [](FeatureCallback const &, std::vector<FeatureID> const &) {},
               [](m2::RectD const &) { return std::vector<MwmSet::MwmId>(); })
  {}

  void BuildTransitMap()
  {
    m_id = BuildCountry("TransitTest", [](generator::tests_support::TestMwmBuilder & builder)
    {
      builder.Finish();

      routing::transit::GraphData graph;
      graph.DeserializeFromJson(R"({
        "stops": [
          {"id": 1, "osm_id": "1", "line_ids": [1], "point": {"x": 0.00002, "y": 0}},
          {"id": 2, "osm_id": "2", "line_ids": [1], "point": {"x": 0.00003, "y": 0}},
          {"id": 3, "osm_id": "3", "line_ids": [2], "point": {"x": 0.00004, "y": 0}},
          {"id": 4, "osm_id": "4", "line_ids": [2], "point": {"x": 0.00005, "y": 0}}
        ],
        "lines": [
          {"id": 1, "interval": 60, "network_id": 1, "number": "1", "stop_ids": [1, 2],
           "type": "subway", "color": "red"},
          {"id": 2, "interval": 60, "network_id": 1, "number": "2", "stop_ids": [3, 4],
           "type": "bus", "color": "green"}
        ],
        "networks": [{"id": 1, "title": "Transit test"}]
      })",
                                {});
      FilesContainerW container(GetPlatform().WritableDir() + "TransitTest.mwm", FileWriter::OP_WRITE_EXISTING);
      auto writer = container.GetWriter(TRANSIT_FILE_TAG);
      graph.Serialize(*writer);
    });
  }

  TransitRouteDisplay MakeDisplay()
  {
    return TransitRouteDisplay(m_reader, [this](routing::NumMwmId) { return m_id; },
                               [this]() -> StringsBundle const & { return m_strings; }, nullptr, m_symbols);
  }

private:
  MwmSet::MwmId m_id;
  TransitReadManager m_reader;
  StringsBundle const m_strings;
  std::map<std::string, m2::PointF> const m_symbols;
};

std::vector<routing::RouteSegment> MakeMixedSegments(std::vector<double> const & times,
                                                     bool withGatesAndTransfer = true)
{
  TEST_EQUAL(times.size(), 7, ());
  std::vector<routing::RouteSegment> segments;
  for (size_t i = 0; i < times.size(); ++i)
    segments.push_back(MakeSegment(i, times[i]));

  using namespace routing::transit;
  segments[2].SetTransitInfo(std::make_unique<routing::TransitInfo>(Edge(1, 2, 120, 1, false, std::vector<ShapeId>{})));
  segments[4].SetTransitInfo(std::make_unique<routing::TransitInfo>(Edge(3, 4, 120, 2, false, std::vector<ShapeId>{})));
  if (withGatesAndTransfer)
  {
    segments[1].SetTransitInfo(std::make_unique<routing::TransitInfo>(Gate(), true));
    segments[3].SetTransitInfo(
        std::make_unique<routing::TransitInfo>(Edge(2, 3, 40, kInvalidLineId, true, std::vector<ShapeId>{})));
    segments[5].SetTransitInfo(std::make_unique<routing::TransitInfo>(Gate(), false));
  }
  return segments;
}

TransitRouteInfo ProcessSubroutes(TransitRouteDisplay & display, std::vector<routing::RouteSegment> const & segments,
                                  std::vector<size_t> const & ends)
{
  size_t begin = 0;
  for (auto const end : ends)
  {
    TEST_LESS_OR_EQUAL(begin, end, ());
    TEST_LESS_OR_EQUAL(end, segments.size(), ());
    df::Subroute subroute;
    subroute.m_baseDistance = begin == 0 ? 0.0 : segments[begin - 1].GetDistFromBeginningMerc();
    subroute.m_polyline.Add(begin == 0 ? m2::PointD{} : segments[begin - 1].GetJunction().GetPoint());
    TEST(display.ProcessSubroute({segments.begin() + begin, segments.begin() + end}, subroute), (begin, end));
    begin = end;
  }
  TEST_EQUAL(begin, segments.size(), ());
  return display.GetRouteInfo();
}

int StepTimeSum(TransitRouteInfo const & info)
{
  return std::accumulate(info.m_steps.begin(), info.m_steps.end(), 0,
                         [](int total, TransitStepInfo const & step) { return total + step.m_timeInSec; });
}
}  // namespace

UNIT_CLASS_TEST(Fixture, TransitDisplay_GatesAndTransfersCountAsWalking)
{
  BuildTransitMap();
  auto display = MakeDisplay();
  auto const segments = MakeMixedSegments({10, 70, 190, 230, 350, 410, 420});
  auto const whole = ProcessSubroutes(display, segments, {segments.size()});

  TEST_EQUAL(whole.m_totalTimeInSec, 420, ());
  TEST_EQUAL(StepTimeSum(whole), whole.m_totalTimeInSec, ());
  TEST_EQUAL(whole.m_totalDistInMeters, 70, ());
  TEST_EQUAL(whole.m_totalPedestrianTimeInSec, 180, ());
  TEST_EQUAL(whole.m_totalPedestrianDistInMeters, 50, ());
  TEST_EQUAL(whole.m_steps.size(), 5, ());
  TEST_EQUAL(whole.m_steps[0].m_timeInSec, 70, ());
  TEST_EQUAL(whole.m_steps[2].m_type, TransitType::Pedestrian, ());
  TEST_EQUAL(whole.m_steps[2].m_timeInSec, 40, ());
  TEST_EQUAL(whole.m_steps[4].m_timeInSec, 70, ());

  // Splitting the route at a waypoint right before the exit must leave walking unchanged.
  auto splitDisplay = MakeDisplay();
  auto const split = ProcessSubroutes(splitDisplay, segments, {5, segments.size()});
  TEST_EQUAL(split.m_totalTimeInSec, whole.m_totalTimeInSec, ());
  TEST_EQUAL(StepTimeSum(split), split.m_totalTimeInSec, ());
  TEST_EQUAL(split.m_totalPedestrianTimeInSec, whole.m_totalPedestrianTimeInSec, ());
  TEST_EQUAL(split.m_totalPedestrianDistInMeters, whole.m_totalPedestrianDistInMeters, ());
  TEST_EQUAL(split.m_steps.size(), 6, ());
  TEST_EQUAL(split.m_steps[4].m_type, TransitType::IntermediatePoint, ());
  TEST_EQUAL(split.m_steps[4].m_intermediateIndex, 0, ());
  TEST_EQUAL(split.m_steps[5].m_timeInSec, 70, ());
}

UNIT_CLASS_TEST(Fixture, TransitDisplay_ZeroDurationConnectionsKeepTheirDistance)
{
  BuildTransitMap();
  auto display = MakeDisplay();
  auto const segments = MakeMixedSegments({10, 10, 130, 130, 250, 250, 260});
  auto const info = ProcessSubroutes(display, segments, {segments.size()});
  TEST_EQUAL(StepTimeSum(info), 260, ());
  TEST_EQUAL(info.m_totalPedestrianTimeInSec, 20, ());
  TEST_EQUAL(info.m_totalPedestrianDistInMeters, 50, ());
  TEST_EQUAL(info.m_steps.size(), 5, ());
  TEST_EQUAL(info.m_steps[2].m_type, TransitType::Pedestrian, ());
  TEST_EQUAL(info.m_steps[2].m_timeInSec, 0, ());
  TEST_EQUAL(info.m_steps[2].m_distanceInMeters, 10, ());
}

UNIT_CLASS_TEST(Fixture, TransitDisplay_TotalUsesRouteDuration)
{
  struct Case
  {
    double m_timeSec;
    int m_expectedSeconds;
  };
  Case const cases[] = {{0.9, 0},       {20.75, 20},    {59.99, 59},     {1649.5, 1649},
                        {1665.0, 1665}, {2085.0, 2085}, {94485.0, 94485}};
  for (auto const & test : cases)
  {
    auto display = MakeDisplay();
    geometry::PointWithAltitude const start({0, 0}, 0);
    geometry::PointWithAltitude const middle({0.001, 0}, 0);
    geometry::PointWithAltitude const finish({0.002, 0}, 0);
    std::vector<routing::RouteSegment> segments;
    for (size_t i = 0; i < 2; ++i)
    {
      segments.emplace_back(routing::Segment(0, 0, i, true), routing::turns::TurnItem(), i == 0 ? middle : finish,
                            routing::RouteSegment::RoadNameInfo());
      segments.back().SetDistancesAndTime((i + 1) * 100, (i + 1) * 0.001, i == 0 ? test.m_timeSec / 2 : test.m_timeSec);
    }
    routing::Route route;
    route.SetRouteSegments(std::move(segments));
    route.SetSubroutes(std::vector<routing::Route::SubrouteAttrs>{{start, middle, 0, 1}, {middle, finish, 1, 2}});

    for (size_t i = 0; i < route.GetSubrouteCount(); ++i)
    {
      route.GetSubrouteInfo(i, segments);
      df::Subroute subroute;
      subroute.m_polyline.Add(route.GetSubrouteAttrs(i).GetStart().GetPoint());
      TEST(display.ProcessSubroute(segments, subroute), ());
      TEST_EQUAL(display.GetRouteInfo().m_totalTimeInSec, static_cast<int>(segments.back().GetTimeFromBeginningSec()),
                 (test.m_timeSec, i));
    }

    auto const & info = display.GetRouteInfo();
    TEST_EQUAL(info.m_totalTimeInSec, test.m_expectedSeconds, ());
    TEST_EQUAL(platform::Duration(info.m_totalTimeInSec).GetRoutingString(),
               platform::Duration(route.GetTotalTimeSec()).GetRoutingString(), ());
  }
}

UNIT_CLASS_TEST(Fixture, TransitDisplay_SegmentSplittingPreservesDuration)
{
  size_t constexpr kSegmentCount = 1000;
  std::vector<routing::RouteSegment> segments;
  segments.reserve(kSegmentCount);
  for (size_t i = 0; i < kSegmentCount; ++i)
    segments.push_back(MakeSegment(i, (i + 1) * 0.6, 1.0));

  auto wholeDisplay = MakeDisplay();
  auto const whole = ProcessSubroutes(wholeDisplay, segments, {segments.size()});
  TEST_EQUAL(whole.m_totalTimeInSec, 600, ());
  TEST_EQUAL(whole.m_totalPedestrianTimeInSec, 600, ());
  TEST_EQUAL(whole.m_totalPedestrianDistInMeters, 1000, ());
  TEST_EQUAL(whole.m_steps.size(), 1, ());
  TEST_EQUAL(whole.m_steps.front().m_timeInSec, 600, ());

  std::vector<size_t> ends(segments.size());
  std::iota(ends.begin(), ends.end(), 1);
  auto splitDisplay = MakeDisplay();
  auto const split = ProcessSubroutes(splitDisplay, segments, ends);
  TEST_EQUAL(split.m_totalTimeInSec, whole.m_totalTimeInSec, ());
  TEST_EQUAL(split.m_totalPedestrianTimeInSec, whole.m_totalPedestrianTimeInSec, ());
  TEST_EQUAL(split.m_totalPedestrianDistInMeters, whole.m_totalPedestrianDistInMeters, ());
  TEST_EQUAL(split.m_steps.size(), 2 * segments.size() - 1, ());
  for (auto const & step : split.m_steps)
  {
    TEST_GREATER_OR_EQUAL(step.m_timeInSec, 0, ());
    if (step.m_type == TransitType::IntermediatePoint)
      TEST_EQUAL(step.m_timeInSec, 0, ());
  }
  TEST_EQUAL(StepTimeSum(split), split.m_totalTimeInSec, ());
}

UNIT_CLASS_TEST(Fixture, TransitDisplay_FractionalSubrouteBoundaries)
{
  std::vector<routing::RouteSegment> const segments = {MakeSegment(0, 120.2), MakeSegment(1, 1649.5)};
  auto splitDisplay = MakeDisplay();
  auto const split = ProcessSubroutes(splitDisplay, segments, {1, 2});
  TEST_EQUAL(split.m_totalTimeInSec, 1649, ());
  TEST_EQUAL(split.m_totalPedestrianTimeInSec, 1649, ());
  TEST_EQUAL(split.m_steps.size(), 3, ());
  TEST_EQUAL(split.m_steps[0].m_timeInSec, 120, ());
  TEST_EQUAL(split.m_steps[1].m_type, TransitType::IntermediatePoint, ());
  TEST_EQUAL(split.m_steps[1].m_intermediateIndex, 0, ());
  TEST_EQUAL(split.m_steps[1].m_timeInSec, 0, ());
  TEST_EQUAL(split.m_steps[2].m_timeInSec, 1529, ());

  auto wholeDisplay = MakeDisplay();
  auto const whole = ProcessSubroutes(wholeDisplay, segments, {2});
  TEST_EQUAL(whole.m_steps.size(), 1, ());
  TEST_EQUAL(whole.m_steps.front().m_timeInSec, split.m_totalTimeInSec, ());
  TEST_EQUAL(whole.m_totalPedestrianTimeInSec, split.m_totalPedestrianTimeInSec, ());
}

UNIT_CLASS_TEST(Fixture, TransitDisplay_MixedModesFractionalWaypoints)
{
  BuildTransitMap();
  for (bool const withGatesAndTransfer : {false, true})
  {
    auto const segments = MakeMixedSegments({10.2, 20.4, 140.6, 180.8, 301.0, 311.2, 320.4}, withGatesAndTransfer);
    auto wholeDisplay = MakeDisplay();
    auto const whole = ProcessSubroutes(wholeDisplay, segments, {segments.size()});
    auto splitDisplay = MakeDisplay();
    auto const split = ProcessSubroutes(splitDisplay, segments, {2, 4, 5, segments.size()});

    for (auto const * info : {&whole, &split})
    {
      TEST_EQUAL(info->m_totalTimeInSec, 320, ());
      TEST_EQUAL(info->m_totalPedestrianTimeInSec, 79, ());
      TEST_EQUAL(info->m_totalPedestrianDistInMeters, 50, ());
      TEST_EQUAL(StepTimeSum(*info), info->m_totalTimeInSec, ());
    }
    TEST_EQUAL(whole.m_steps.size(), 5, ());
    TEST_EQUAL(whole.m_steps[1].m_type, TransitType::Subway, ());
    TEST_EQUAL(whole.m_steps[1].m_timeInSec, 120, ());
    TEST_EQUAL(whole.m_steps[3].m_type, TransitType::Bus, ());
    TEST_EQUAL(whole.m_steps[3].m_timeInSec, 121, ());
  }
}

UNIT_CLASS_TEST(Fixture, TransitDisplay_FractionalBoardingWaitsStayWithRide)
{
  BuildTransitMap();
  // Each boarding adds 45.5 seconds to the following ride's cumulative ETA.
  auto const segments = MakeMixedSegments({10.2, 20.6, 186.1, 226.3, 391.8, 402.0, 411.2});
  auto wholeDisplay = MakeDisplay();
  auto const whole = ProcessSubroutes(wholeDisplay, segments, {segments.size()});
  auto splitDisplay = MakeDisplay();
  auto const split = ProcessSubroutes(splitDisplay, segments, {2, 4, 5, segments.size()});

  for (auto const * info : {&whole, &split})
  {
    TEST_EQUAL(info->m_totalTimeInSec, 411, ());
    TEST_EQUAL(info->m_totalPedestrianTimeInSec, 80, ());
    TEST_EQUAL(StepTimeSum(*info), info->m_totalTimeInSec, ());
  }
  TEST_EQUAL(whole.m_steps.size(), 5, ());
  TEST_EQUAL(whole.m_steps[1].m_timeInSec, 166, ());
  TEST_EQUAL(whole.m_steps[3].m_timeInSec, 165, ());
}
}  // namespace transit_display_tests
