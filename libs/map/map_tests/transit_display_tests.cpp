#include "testing/testing.hpp"

#include "map/transit/transit_display.hpp"
#include "map/transit/transit_reader.hpp"

#include "drape_frontend/route_shape.hpp"

#include "routing/route.hpp"

#include "indexer/data_source.hpp"

#include "platform/duration.hpp"

#include "base/strings_bundle.hpp"

#include <vector>

namespace transit_display_tests
{
UNIT_TEST(TransitDisplay_TotalUsesRouteDuration)
{
  FrozenDataSource dataSource;
  TransitReadManager reader(dataSource, [](FeatureCallback const &, std::vector<FeatureID> const &) {},
                            [](m2::RectD const &) { return std::vector<MwmSet::MwmId>(); });
  StringsBundle const strings;
  std::map<std::string, m2::PointF> const symbols;
  auto const getMwmId = [](routing::NumMwmId) { return MwmSet::MwmId(); };
  auto const getStrings = [&strings]() -> StringsBundle const & { return strings; };

  struct Case
  {
    double m_timeSec;
    int m_expectedSeconds;
  };
  Case const cases[] = {{0.9, 0},       {20.75, 20},    {59.99, 59},     {1649.5, 1649},
                        {1665.0, 1665}, {2085.0, 2085}, {94485.0, 94485}};
  for (auto const & test : cases)
  {
    TransitRouteDisplay display(reader, getMwmId, getStrings, nullptr /* bmManager */, symbols);
    geometry::PointWithAltitude const start({0, 0}, 0);
    std::vector<routing::RouteSegment> segments;
    for (size_t i = 1; i <= 4; ++i)
    {
      segments.emplace_back(routing::Segment(0, 0, i, true), routing::turns::TurnItem(),
                            geometry::PointWithAltitude({i * 0.001, 0}, 0), routing::RouteSegment::RoadNameInfo());
      segments.back().SetDistancesAndTime(i * 100, i * 0.001, test.m_timeSec * i / 4);
    }
    auto const middle = segments[1].GetJunction();
    auto const finish = segments.back().GetJunction();
    routing::Route route;
    route.SetRouteSegments(std::move(segments));
    route.SetSubroutes(std::vector<routing::Route::SubrouteAttrs>{{start, middle, 0, 2}, {middle, finish, 2, 4}});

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
    TEST_EQUAL(info.m_totalPedestrianTimeInSec, test.m_expectedSeconds, ());
    TEST_EQUAL(info.m_steps.size(), 3, ());
    TEST_EQUAL(info.m_steps[0].m_timeInSec, test.m_expectedSeconds / 2, ());
    TEST_EQUAL(info.m_steps[1].m_type, TransitType::IntermediatePoint, ());
    TEST_EQUAL(info.m_steps[2].m_timeInSec, test.m_expectedSeconds - test.m_expectedSeconds / 2, ());
    TEST_EQUAL(platform::Duration(info.m_totalTimeInSec).GetRoutingString(),
               platform::Duration(route.GetTotalTimeSec()).GetRoutingString(), ());
  }
}
}  // namespace transit_display_tests
