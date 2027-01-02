#include "testing/testing.hpp"

#include "routing/routing_integration_tests/generated_map_test.hpp"
#include "routing/routing_integration_tests/routing_test_tools.hpp"

#include "routing/routing_callbacks.hpp"
#include "routing/vehicle_mask.hpp"

#include "platform/location.hpp"
#include "platform/measurement_utils.hpp"
#include "platform/platform_tests_support/scoped_file.hpp"

#include "geometry/mercator.hpp"

#include <set>
#include <string>

namespace samples_route_tests
{
using namespace routing;

// Synthetic Novosibirsk fragment around Магаданская улица, see data/test_data/osm/nsk_magadanskaya.osm:
//   * way 51993176 "Магаданская улица" is highway=residential and connects start and finish directly;
//   * the parallel ways 154509134, 154534181, 154534187, 445068859, 445068868, 445068875 are highway=service.
// A car route between the two ends of Магаданская should simply follow the residential street, not
// detour through the parallel service roads (the start and finish project onto the service roads,
// so leaving/arriving them must not be penalized as a non-pass-through cut-through).
UNIT_TEST(Nsk_MagadanskayaResidentialRoute)
{
  std::string const mwmName = "Russia_Novosibirsk Oblast";
  integration::GeneratedMapTest map("./data/test_data/osm/nsk_magadanskaya.osm", mwmName, VehicleType::Car);

  auto const routeResult = integration::CalculateRoute(map.GetComponents(), mercator::FromLatLon(55.074347, 82.939134),
                                                       {0.0, 0.0}, mercator::FromLatLon(55.076779, 82.935965));
  TEST_EQUAL(routeResult.second, RouterResultCode::NoError, ());
  TEST(routeResult.first, ());

  std::set<uint64_t> const usedWays = map.GetUsedOsmWays(*routeResult.first);
  TEST(usedWays.count(51993176) > 0, ("Car route should follow residential way 51993176, but used ways:", usedWays));
}

// https://github.com/organicmaps/organicmaps/issues/14801
UNIT_TEST(SpeedLimitOnFirstAndLastSegments)
{
  platform::tests_support::ScopedFile const osmFile("speed_limit.osm", R"(<osm version="0.6">
    <node id="1" lat="55.0740" lon="82.9300"/>
    <node id="2" lat="55.0740" lon="82.9400"/>
    <node id="3" lat="55.0740" lon="82.9500"/>
    <way id="1">
      <nd ref="1"/><nd ref="2"/>
      <tag k="highway" v="secondary"/><tag k="maxspeed:forward" v="40"/><tag k="maxspeed:backward" v="50"/>
    </way>
    <way id="2"><nd ref="2"/><nd ref="3"/><tag k="highway" v="secondary"/><tag k="maxspeed" v="70"/></way>
  </osm>)");
  integration::GeneratedMapTest map(osmFile.GetFullPath(), "Russia_Novosibirsk Oblast", VehicleType::Car);

  // The start and the finish are several meters away from the road.
  ms::LatLon const west(55.07403, 82.9350);
  ms::LatLon const east(55.07403, 82.9450);

  auto const checkSpeedLimits =
      [&map](ms::LatLon const & start, ms::LatLon const & finish, MaxspeedType startLimit, MaxspeedType finishLimit)
  {
    auto const [route, result] = integration::CalculateRoute(map.GetComponents(), mercator::FromLatLon(start),
                                                             {0.0, 0.0}, mercator::FromLatLon(finish));
    TEST_EQUAL(result, RouterResultCode::NoError, ());
    TEST(route, ());

    using measurement_utils::Units;
    TEST_EQUAL(route->GetCurrentSpeedLimit(), SpeedInUnits(startLimit, Units::Metric), ("Before the first location"));

    auto const checkAt = [&route](double lat, double lon, MaxspeedType limit)
    {
      location::GpsInfo info;
      info.m_latitude = lat;
      info.m_longitude = lon;
      info.m_horizontalAccuracy = 5.0;
      TEST(route->MoveIterator(info), (lat, lon));
      TEST_EQUAL(route->GetCurrentSpeedLimit(), SpeedInUnits(limit, Units::Metric), (lat, lon));
    };

    double const step = (finish.m_lon - start.m_lon) / 10;
    checkAt(start.m_lat, start.m_lon, startLimit);
    checkAt(55.0740, start.m_lon + step, startLimit);
    checkAt(55.0740, finish.m_lon - step, finishLimit);
  };

  checkSpeedLimits(west, east, 40, 70);
  checkSpeedLimits(east, west, 70, 50);
}
}  // namespace samples_route_tests
