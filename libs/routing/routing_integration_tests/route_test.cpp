#include "testing/testing.hpp"

#include "routing/routing_callbacks.hpp"
#include "routing/routing_options.hpp"

#include "routing/routing_integration_tests/routing_test_tools.hpp"

#include "routing/route.hpp"

#include "platform/platform_tests_support/helpers.hpp"

#include "geometry/mercator.hpp"

#include "base/scope_guard.hpp"
#include "base/stl_helpers.hpp"

#include <algorithm>
#include <limits>
#include <set>
#include <string>
#include <vector>

namespace route_test
{
using namespace routing;
using namespace integration;
using mercator::FromLatLon;

UNIT_TEST(StrangeCaseInAfrica)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(19.20789, 30.50663), {0., 0.},
                                   FromLatLon(19.17289, 30.47315), 7645.0);
}

UNIT_TEST(MoscowKashirskoeShosseCrossing)
{
  // OSRM agrees here:
  // https://www.openstreetmap.org/directions?engine=fossgis_osrm_car&route=55.66216%2C37.63259%3B55.66237%2C37.63560
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.66216, 37.63259), {0., 0.},
                                   FromLatLon(55.66237, 37.63560), 2877.81);
}

UNIT_TEST(MoscowToSVOAirport)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.75100, 37.61790), {0.0, 0.0},
                                   FromLatLon(55.97310, 37.41460), 36070.1);

  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.97310, 37.41460), {0.0, 0.0},
                                   FromLatLon(55.75100, 37.61790), 39129.8);
}

// Restrictions tests. Check restrictions generation, if there are any errors.
UNIT_TEST(RestrictionTestNeatBaumanAndTTK)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.77398, 37.68469), {0., 0.},
                                   FromLatLon(55.77201, 37.68789), 1032.);
}

UNIT_TEST(RestrictionTestNearMetroShodnenskaya)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.85043, 37.43824), {0., 0.},
                                   FromLatLon(55.85191, 37.43910), 525.601);
}

// Strange asserts near Cupertino test
UNIT_TEST(CaliforniaCupertinoFindPhantomAssertTest)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(37.33409, -122.03458), {0., 0.},
                                   FromLatLon(37.33498, -122.03575), 1471.96);
}

// Path in the last map through the other map.
UNIT_TEST(Russia_Ufa_UstKatav)
{
  /// @todo Should use "Восточный выезд из Уфы" road in the beginning.
  /// Take into account "motorroad" tag?
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(54.7304, 55.9554), {0., 0.},
                                   FromLatLon(54.9228, 58.1469), 160565);
}

// By the service road, like OSRM, GraphHopper and Valhalla: the way around is 3140 m.
UNIT_TEST(RussiaMoscowServiceCrossing)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.77787, 37.70405), {0., 0.},
                                   FromLatLon(55.77682, 37.70391), 211.634);
}

UNIT_TEST(RussiaNskServiceEndpoints)
{
  // Service-road endpoints must allow the direct route along the public street, улица Забалуева.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(54.989101, 82.814544), {0., 0.},
                                   FromLatLon(54.988947, 82.80889), 425.484);
}

UNIT_TEST(PriceIslandLoadCrossGeometryTest)
{
  size_t constexpr kExpectedPointsNumber = 56;
  // Forward
  TRouteResult route = CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(46.16255, -63.81643), {0., 0.},
                                      FromLatLon(46.25401, -63.70213));
  TEST_EQUAL(route.second, RouterResultCode::NoError, ());
  TEST(route.first, ());
  TestRoutePointsNumber(*route.first, kExpectedPointsNumber);

  // And backward case
  route = CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(46.25401, -63.70213), {0., 0.},
                         FromLatLon(46.16255, -63.81643));
  TEST_EQUAL(route.second, RouterResultCode::NoError, ());
  TEST(route.first, ());
  TestRoutePointsNumber(*route.first, kExpectedPointsNumber);
}

UNIT_TEST(NederlandLeeuwardenToDenOeverTest)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(53.2076, 5.7082), {0., 0.},
                                   FromLatLon(52.9337, 5.0308), 59500.);
}

UNIT_TEST(RussiaMoscowGerPanfilovtsev22SolodchaPravdiRouteTest)
{
  // OSRM agrees here to use motorways instead of city roads.
  // https://www.openstreetmap.org/directions?engine=fossgis_osrm_car&route=55.858%2C37.410%3B54.794%2C39.837
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.85792, 37.40992), {0., 0.},
                                   FromLatLon(54.79390, 39.83656), 263920.);
}

UNIT_TEST(RussiaMoscowBelarusMinsk)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.750650, 37.617673), {0., 0.},
                                   FromLatLon(53.902114, 27.562020), 712649.0);
}

UNIT_TEST(UKRugbyStIvesRouteTest)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(52.37076, -1.26530), {0., 0.},
                                   FromLatLon(50.21480, -5.47994), 455902.);
}

UNIT_TEST(RussiaMoscow_ItalySienaCenter_SplittedMotorway)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.79690, 37.53759), {0., 0.},
                                   FromLatLon(43.32677, 11.32792), 2870710.);
}

UNIT_TEST(PeruSingleRoadTest)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(-14.22061, -73.35969), {0., 0.},
                                   FromLatLon(-14.22389, -73.44281), 15900.);
}

UNIT_TEST(RussiaMoscowFranceParisCenterRouteTest)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.75271, 37.62618), {0., 0.},
                                   FromLatLon(48.86123, 2.34129), 2840940.);
}

UNIT_TEST(EnglandToFranceRouteLeMansTest)
{
  TRouteResult const res = CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(51.09276, 1.11369),
                                          {0., 0.}, FromLatLon(50.93317, 1.82737));

  TestRouteLength(*res.first, 63877.4);
  // LeMans shuttle duration is 35 min.
  TEST_LESS(res.first->GetTotalTimeSec(), 3200, ());
}

UNIT_TEST(RussiaMoscowRegionToBelarusBorder)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.464182, 35.943947), {0.0, 0.0},
                                   FromLatLon(52.442467, 31.609642), 554000.);
}

UNIT_TEST(GermanyToTallinCrossMwmRoute)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(48.397416, 16.515289), {0.0, 0.0},
                                   FromLatLon(59.437214, 24.745355), 1650000.);
}

// https://github.com/organicmaps/organicmaps/issues/13346
UNIT_TEST(Canada_Lethbridge_Inuvik_NoBacktrack)
{
  std::set<std::string> const mwmNames = {
      "Canada_Alberta_Edmonton",
      "Canada_Alberta_North",
      "Canada_Alberta_South",
      "Canada_British Columbia_Central",
      "Canada_British Columbia_Far_North",
      "Canada_British Columbia_North",
      "Canada_British Columbia_Northeast",
      "Canada_Northwest Territories_North",
      "Canada_Yukon_North",
      "Canada_Yukon_Whitehorse",
  };

  // Keep the complete dataset on disk and register only the maps needed for this route in a dedicated router.
  std::vector<LocalCountryFile> localFiles;
  GetAllLocalFiles(localFiles);
  base::EraseIf(localFiles,
                [&mwmNames](LocalCountryFile const & file) { return !mwmNames.contains(file.GetCountryName()); });
  TEST_EQUAL(localFiles.size(), mwmNames.size(), (mwmNames));
  std::sort(localFiles.begin(), localFiles.end(), [](LocalCountryFile const & lhs, LocalCountryFile const & rhs)
  { return lhs.GetCountryName() < rhs.GetCountryName(); });

  VehicleRouterComponents components(localFiles, VehicleType::Car);
  CalculateRouteAndTestRouteLength(components, FromLatLon(49.6956, -112.8451), {0., 0.}, FromLatLon(68.3607, -133.7230),
                                   3'717'609, 0.05);
}

UNIT_TEST(Russia_Moscow_Leningradskiy39RepublicOfSouthAfricaCapeTownCenterRouteTest)
{
  /// @todo Interesting numbers here
  /// - GraphHopper: 13703 km, 153 h
  /// - Google: 15289 km, 198 h (via Europe?!)
  /// - OM: 14486 km, 185 h
  /// - OSRM, Valhalla are failed
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.79721, 37.53786), {0., 0.},
                                   FromLatLon(-33.9286, 18.41837), 14'493'000);
}

UNIT_TEST(AlbaniaToMontenegroCrossTest)
{
  // Road from Albania to Montenegro. Test turnaround finding at border (when start/stop
  // points are inside borders and one of segments has outside points).
  // Forward
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(42.01535, 19.40044), {0., 0.},
                                   FromLatLon(42.01201, 19.36286), 3749);

  // And backward case
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(42.01201, 19.36286), {0., 0.},
                                   FromLatLon(42.01535, 19.40044), 3753);
}

UNIT_TEST(CanadaBridgeCrossToEdwardIsland)
{
  // Forward
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(46.13418, -63.84656), {0., 0.},
                                   FromLatLon(46.26739, -63.63907), 23000.);

  // And backward case
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(46.26739, -63.63907), {0., 0.},
                                   FromLatLon(46.13418, -63.84656), 23000.);
}

UNIT_TEST(ParisCrossDestinationInForwardHeapCase)
{
  // Forward.
  // Updated after fixing primary/trunk factors. Route looks good, but it differs from Valhalla.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(49.85015, 2.24296), {0., 0.},
                                   FromLatLon(48.85458, 2.36291), 132906);

  // Backward.
  // OM makes the same as GraphHopper and Valhalla. OSRM makes a bit shorter route.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(48.85458, 2.36291), {0., 0.},
                                   FromLatLon(49.85027, 2.24283), 136653);
}

UNIT_TEST(RussiaSmolenskRussiaMoscowTimeTest)
{
  TRouteResult const routeResult = CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(54.7998, 32.05489),
                                                  {0., 0.}, FromLatLon(55.753, 37.60169));

  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;
  TestRouteLength(route, 391699);

  // https://www.openstreetmap.org/directions?engine=graphhopper_car&route=54.800%2C32.055%3B55.753%2C37.602
  // Middle between GraphHopper and OSRM
  TestRouteTime(route, 19079.5);
}

UNIT_TEST(Russia_Moscow_Leningradskiy39GeroevPanfilovtsev22TimeTest)
{
  TRouteResult const routeResult = CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(55.7971, 37.53804),
                                                  {0., 0.}, FromLatLon(55.8579, 37.40990));
  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;
  TestRouteLength(route, 14276.3);
  TestRouteTime(route, 1163.63);
}

UNIT_TEST(Russia_Moscow_Leningradskiy39GeroevPanfilovtsev22SubrouteTest)
{
  TRouteResult const routeResult = CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(55.7971, 37.53804),
                                                  {0., 0.}, FromLatLon(55.8579, 37.40990));

  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;
  TEST_EQUAL(route.GetSubrouteCount(), 1, ());
  std::vector<RouteSegment> info;
  route.GetSubrouteInfo(0, info);
  TEST_EQUAL(route.GetPoly().GetSize(), info.size() + 1, ());
  size_t constexpr kExpectedPointsNumber = 335;
  TestRoutePointsNumber(route, kExpectedPointsNumber);
}

UNIT_TEST(USALosAnglesAriaTwentyninePalmsHighwayTimeTest)
{
  TRouteResult const routeResult =
      CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(34.0739, -115.3212), {0.0, 0.0},
                     FromLatLon(34.0928, -115.5930));
  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());
  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;
  TEST_LESS(route.GetTotalTimeSec(), std::numeric_limits<double>::max() / 2.0, ());
}

// Test on routing along features with tag man_made:pier.
UNIT_TEST(CanadaVictoriaVancouverTest)
{
  TRouteResult const routeResult =
      CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(48.47831, -123.32749), {0.0, 0.0},
                     FromLatLon(49.26242, -123.11553));
  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());
}

// Test on the route with the finish near zero length edge.
UNIT_TEST(BelarusSlonimFinishNearZeroEdgeTest)
{
  TRouteResult const routeResult =
      CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(53.08279, 25.30036), {0.0, 0.0},
                     FromLatLon(53.09443, 25.34356));
  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());
}

// Test on the route with the start near zero length edge.
UNIT_TEST(BelarusSlonimStartNearZeroEdgeTest)
{
  TRouteResult const routeResult =
      CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(53.09422, 25.34411), {0.0, 0.0},
                     FromLatLon(53.09271, 25.3467));
  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());
}

// Test on roads with tag maxspeed=none.
UNIT_TEST(GermanyBerlinMunichTimeTest)
{
  TRouteResult const routeResult = CalculateRoute(
      GetVehicleComponents(VehicleType::Car), FromLatLon(52.51172, 13.39468), {0., 0.}, FromLatLon(48.13294, 11.60352));

  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;

  /// @todo New time is closer to GraphHopper timing, but still very optimistic. Compare maxspeed=none defaults.
  // https://www.openstreetmap.org/directions?engine=graphhopper_car&route=52.51172%2C13.39468%3B48.13294%2C11.60352
  TestRouteLength(route, 584960);
  TestRouteTime(route, 19173.3);
}

// Test on roads with tag route=shuttle_train. This train has defined maxspeed=100.
UNIT_TEST(GermanyShuttleTrainTest)
{
  TRouteResult const routeResult = CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(54.78370, 8.83528),
                                                  {0., 0.}, FromLatLon(54.91681, 8.31346));

  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;
  TestRouteLength(route, 44517.4);
  TestRouteTime(route, 2619.62);
}

UNIT_TEST(TolyattiFeatureThatCrossSeveralMwmsTest)
{
  TRouteResult const routeResult = CalculateRoute(
      GetVehicleComponents(VehicleType::Car), FromLatLon(52.67316, 48.22478), {0., 0.}, FromLatLon(53.49143, 49.52386));

  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;

  // GraphHopper and Valhalla agree here, but OSRM makes a short route via Syzran.
  TestRouteLength(route, 155734);
  TestRouteTime(route, 7958.85);
}

// Test on removing speed cameras from the route for maps from Jan 2019,
// and on the absence of speed cameras in maps for later maps for Switzerland.
UNIT_TEST(SwitzerlandNoSpeedCamerasInRouteTest)
{
  TRouteResult const routeResult = CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(47.5194, 8.73093),
                                                  {0., 0.}, FromLatLon(46.80592, 7.13724));

  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;
  auto const & routeSegments = route.GetRouteSegments();
  for (auto const & routeSegment : routeSegments)
    TEST(routeSegment.GetSpeedCams().empty(), (routeSegment.GetSegment()));
}

// Test on warning about speed cameras for countries where speed cameras partly prohibited.
UNIT_TEST(GermanyWarningAboutSpeedCamerasTest)
{
  TRouteResult const routeResult = CalculateRoute(
      GetVehicleComponents(VehicleType::Car), FromLatLon(52.38465, 13.41906), {0., 0.}, FromLatLon(52.67564, 13.27453));

  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;
  TEST(route.CrossMwmsPartlyProhibitedForSpeedCams(), ());
}

UNIT_TEST(Spain_RestirctionOnlyMany)
{
  // This relation https://www.openstreetmap.org/relation/7610329
  // See also Valhalla engine.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(43.38234, -5.67648), {0.0, 0.0},
                                   FromLatLon(43.38222, -5.69083), 8289.15);
}

UNIT_TEST(Russia_Moscow_RestirctionOnlyMany)
{
  // This relation https://www.openstreetmap.org/relation/581743
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.991986, 37.2131072),
                                   {0.0, 0.0}, FromLatLon(55.9918083, 37.215531), 894.853);
}

// Test that fake segments are not built from start to roads with hwtag=nocar for car routing.
UNIT_TEST(SpainBilbaoAirportNoCarTest)
{
  TRouteResult const routeResult = CalculateRoute(
      GetVehicleComponents(VehicleType::Car), FromLatLon(43.29969, -2.91312), {0., 0.}, FromLatLon(43.29904, -2.9108));
  TEST_EQUAL(routeResult.second, RouterResultCode::NoError, ());

  TEST(routeResult.first, ());
  Route const & route = *(routeResult.first);
  std::vector<RouteSegment> const & routeSegments = route.GetRouteSegments();
  TEST_GREATER(routeSegments.size(), 2, ());

  // Note. routeSegments[0] is a start segment(point). routeSegments[1] is a fake segment
  // which goes from the route start to a segment of the road graph.
  // routeSegments[1].GetDistFromBeginningMeters() is the length of the first fake segment.
  // Start point is located near a road with hwtag=no.
  // So if routeSegments[1].GetDistFromBeginningMeters() is long enough the segment
  // with hwtag=no is no used.
  TEST_GREATER(routeSegments[1].GetDistFromBeginningMeters(), 20.0, ());
}

// Test when start is located near mwm border. In that case it's possible that one of
// closest edges is a dead end within one mwm. The end of this dead end should
// be taken into account in |IndexGraphStarterJoints<Graph>::FindFirstJoints()|.
UNIT_TEST(EnglandLondonStartNearMwmBorderTest)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(51.603582, 0.266995), {0., 0.},
                                   FromLatLon(51.606785, 0.264055), 416.8);
}

// Test that toll road is not crossed by a fake edge if RouingOptions are set to Road::Toll.
// Test on necessity calling RectCoversPolyline() after DataSource::ForEachInRect() while looking for fake edges.
UNIT_TEST(RussiaMoscowNotCrossingTollRoadTest)
{
  auto & vehicleComponents = GetVehicleComponents(VehicleType::Car);

  auto const start = FromLatLon(55.93934, 37.406);
  m2::PointD finish[] = {FromLatLon(55.9414245, 37.4489627), FromLatLon(55.9421391, 37.4484832)};

  {
    // Avoid motorway toll road and build route through minor residential roads (short but slow).
    RoutingOptionSetter optionsGuard(RoutingOptions::Toll);

    // 1. End point is near the motorway toll road, but choose a minor track as end segment.
    CalculateRouteAndTestRouteLength(vehicleComponents, start, {0.0, 0.0}, finish[0], 8427.71);

    // 2. End point is near the service road via the motorway toll road, but choose a minor track as end segment.
    CalculateRouteAndTestRouteLength(vehicleComponents, start, {0.0, 0.0}, finish[1], 8361.27);
  }

  {
    // Normal route via the motorway toll road - long but fast (like Graphopper).
    // - 20595.4 is OK (Graphopper)
    // - 19203.7 is OK (OSRM)
    // - 21930.7 is OK (Valhalla)
    CalculateRouteAndTestRouteLength(vehicleComponents, start, {0.0, 0.0}, finish[0], 21930.7);
    CalculateRouteAndTestRouteLength(vehicleComponents, start, {0.0, 0.0}, finish[1], 22015.4);
  }
}

UNIT_TEST(NoCrash_RioGrandeCosmopolis)
{
  TRouteResult const route = CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(-32.17641, -52.16350),
                                            {0., 0.}, FromLatLon(-22.64374, -47.19720));

  TEST_EQUAL(route.second, RouterResultCode::NoError, ());
}

UNIT_TEST(AreMwmsNear_HelsinkiPiter)
{
  TRouteResult const route = CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(60.87083, 26.53612),
                                            {0., 0.}, FromLatLon(60.95360, 28.53979));

  TEST_EQUAL(route.second, RouterResultCode::NoError, ());
}

// Test RussiaShorterFakeEdges1 and RussiaShorterFakeEdges2 are on reducing
// |kSpeedOffroadKMpH| for car routing. This lets us make
// fake edges shorter that prevent crossing lakes, forests and so on.
UNIT_TEST(RussiaBlackLakeShorterFakeEdges1)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.62466, 39.71385), {0., 0.},
                                   FromLatLon(55.63114, 39.70979), 1469.54);
}

UNIT_TEST(RussiaShorterFakeEdges2)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.31103, 38.80954), {0., 0.},
                                   FromLatLon(55.31155, 38.8217), 2489.8);
}

// https://github.com/organicmaps/organicmaps/issues/1788
UNIT_TEST(Germany_ShortRouteWithPassThroughChanges)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(49.512076, 8.284476), {0., 0.},
                                   FromLatLon(49.523783, 8.288701), 2014.);
}

// https://github.com/organicmaps/organicmaps/issues/821
UNIT_TEST(Ukraine_UmanOdessa)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(48.7498, 30.2203), {0., 0.},
                                   FromLatLon(46.4859, 30.6837), 265163.);
}

// https://github.com/organicmaps/organicmaps/issues/1736
UNIT_TEST(Belgium_LiegeBrugge)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(50.645205, 5.573507), {0., 0.},
                                   FromLatLon(51.208479, 3.225558), 193436.);
}

// https://github.com/organicmaps/organicmaps/issues/1627
UNIT_TEST(Spain_MadridSevilla)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(40.415322, -3.703517), {0., 0.},
                                   FromLatLon(37.388667, -5.995355), 528667.);
}

UNIT_TEST(Belarus_Lithuania_MinskVilnius)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(53.902837, 27.562144), {0., 0.},
                                   FromLatLon(54.686821, 25.283189), 183231.);
}

// https://github.com/organicmaps/organicmaps/issues/338
UNIT_TEST(Russia_MendeleevoReutov)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(56.036866, 37.232630), {0., 0.},
                                   FromLatLon(55.762128, 37.856665), 66261.9);
}

// https://github.com/organicmaps/organicmaps/issues/1721
UNIT_TEST(Austria_Croatia_SalzburgZagreb)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(47.795928, 13.047597), {0., 0.},
                                   FromLatLon(45.812822, 15.977049), 414275);
}

// https://github.com/organicmaps/organicmaps/issues/1071
UNIT_TEST(Russia_MoscowDesnogorsk)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.715208, 37.396528), {0., 0.},
                                   FromLatLon(54.151853, 33.287128), 355887);
}

// https://github.com/organicmaps/organicmaps/issues/1271
UNIT_TEST(USA_DontLeaveHighway)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(34.1801345, -118.885005),
                                   {0., 0.}, FromLatLon(34.1767471, -118.869327), 1523);
}

// https://github.com/organicmaps/organicmaps/issues/2085
UNIT_TEST(USA_NorthCarolina_CrossMWMs)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(35.6233244, -78.3917262),
                                   {0., 0.}, FromLatLon(36.0081839, -81.5245347), 333425);
}

// https://github.com/organicmaps/organicmaps/issues/1565
UNIT_TEST(Cyprus_NoUTurnFromFake)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(34.70639, 33.1184951), {0., 0.},
                                   FromLatLon(34.7065239, 33.1184222), 394.096);

  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(34.7068976, 33.1199084), {0., 0.},
                                   FromLatLon(34.7070505, 33.1198391), 670.077);
}

UNIT_TEST(Crimea_UseGravelTertiary)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(45.362591, 36.471533), {0., 0.},
                                   FromLatLon(45.475055, 36.341766), 18815.6);

  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(45.470764, 36.331289), {0., 0.},
                                   FromLatLon(45.424964, 36.080336), 55220.2);
}

// https://github.com/organicmaps/organicmaps/issues/2475
UNIT_TEST(Spain_LinksJunction)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(38.8031, 0.0383), {0., 0.},
                                   FromLatLon(38.8228, 0.0357), 3479.63);
}

// https://github.com/organicmaps/organicmaps/issues/1773
UNIT_TEST(Netherlands_CrossMwm_A15)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(51.847656, 4.089189), {0., 0.},
                                   FromLatLon(51.651632, 4.725924), 70596.3);
}

// https://github.com/organicmaps/organicmaps/issues/2494
UNIT_TEST(Netherlands_CrossMwm_GoudaToApenheul)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(52.0181, 4.7111), {0., 0.},
                                   FromLatLon(52.2153, 5.9187), 103576);
}

// https://github.com/organicmaps/organicmaps/issues/2285
UNIT_TEST(Hawaii_KeepH1)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(21.277841, -157.779314), {0., 0.},
                                   FromLatLon(21.296098, -157.823823), 5289.31);
}

// https://github.com/organicmaps/organicmaps/issues/1668
/// @todo Fails: the finish projection onto the parking service road is 2 m closer than onto Большая Серпуховская,
/// and 2 m of the 0.01 km/h offroad weight outweigh the 3 min detour through the parking.
UNIT_TEST(Russia_Moscow_KeepPrimary)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.7083688, 37.6213856), {0., 0.},
                                   FromLatLon(55.724623, 37.62588), 1921.88);
}

UNIT_TEST(Russia_Moscow_KeepPrimary_WayBack)
{
  // Like OSRM and GraphHopper, without the 6.3 km detour of Valhalla.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.724623, 37.62588), {0., 0.},
                                   FromLatLon(55.7083688, 37.6213856), 4199.75);
}

// https://github.com/organicmaps/organicmaps/issues/1727
// https://github.com/organicmaps/organicmaps/issues/2020
// https://github.com/organicmaps/organicmaps/issues/2057
UNIT_TEST(DontUseLinksWhenRidingOnMotorway)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(32.16881, 34.90656), {0., 0.},
                                   FromLatLon(32.1588823, 34.9330855), 2847.33);

  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(43.587808, 1.495385), {0., 0.},
                                   FromLatLon(43.600145, 1.490489), 1457.16);

  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(34.0175371, -84.3272339),
                                   {0., 0.}, FromLatLon(34.0298011, -84.3182477), 1609.76);
}

UNIT_TEST(Russia_UseDonMotorway)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(54.5775321, 38.2206224), {0., 0.},
                                   FromLatLon(49.9315563, 40.5529881), 608031);
}

UNIT_TEST(Germany_Italy_Malcesine)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(48.4101446, 11.5892265), {0., 0.},
                                   FromLatLon(45.7662964, 10.8111554), 427135);

  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(45.7662964, 10.8111554), {0., 0.},
                                   FromLatLon(48.4101446, 11.5892265), 431341);

  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(50.8499365, 12.4662169), {0., 0.},
                                   FromLatLon(45.7662964, 10.8111554), 776000);
}

// https://github.com/organicmaps/organicmaps/issues/3363
UNIT_TEST(Belarus_UseP27_PastawyBraslaw)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.1187744, 26.8460319), {0., 0.},
                                   FromLatLon(55.6190911, 27.0938092), 86239.8);
}

// https://github.com/organicmaps/organicmaps/issues/3257
UNIT_TEST(Turkey_AvoidMountainsSecondary)
{
  TRouteResult const res = CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(41.0027, 27.6752),
                                          {0., 0.}, FromLatLon(40.6119, 27.1136));

  // GraphHopper and OSRM make a short route via the mountain secondary.
  // Valhalla makes a long route. I think it is correct.
  /// @todo Should "split" ways for better inCity/outCity classification. Now long ways are detected as outCity (wrong).
  TestRouteLength(*res.first, 100399);
  TestRouteTime(*res.first, 5207.47);
}

// https://github.com/organicmaps/organicmaps/issues/4110
UNIT_TEST(Slovenia_Croatia_CrossBorderPenalty)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(46.038579, 14.469414), {0., 0.},
                                   FromLatLon(45.22718, 13.596334), 156285);
}

UNIT_TEST(USA_Birmingham_AL_KeyWest_FL_NoMotorway)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(28.9666499, -82.127271), {0., 0.},
                                   FromLatLon(25.8633542, -80.3878891), 457734);

  auto const start = FromLatLon(33.5209837, -86.807945);
  auto const finish = FromLatLon(24.5534713, -81.7932587);
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), start, {0., 0.}, finish, 1'471'410);

  RoutingOptionSetter optionsGuard(RoutingOptions::Motorway);
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), start, {0., 0.}, finish, 1'531'210);
}

UNIT_TEST(Turkey_Salarialaca_Sanliurfa)
{
  TRouteResult const routeResult =
      CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(38.8244409, 34.0979749), {0., 0.},
                     FromLatLon(37.159585, 38.7919353));

  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;
  TestRouteLength(route, 656891);
  // Should be less than 6 hours (6 * 3600), between Valhalla and GraphHopper.
  TestRouteTime(route, 20453.5);
}

// https://github.com/organicmaps/organicmaps/issues/4924
// https://github.com/organicmaps/organicmaps/issues/4996
UNIT_TEST(UK_MiniRoundabout)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(50.4155631, -4.17201038),
                                   {0., 0.}, FromLatLon(50.4161337, -4.17226314), 114.957);

  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(50.4173675, -4.14913092),
                                   {0., 0.}, FromLatLon(50.4170013, -4.1471226), 153.223);

  /// @todo Fancy case, changing start/end point a little and the route is OK. Also check m_exitNum.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(51.5686491, -0.00590868183),
                                   {0., 0.}, FromLatLon(51.5684408, -0.00596725822), 40);
}

// https://github.com/organicmaps/organicmaps/issues/5069
UNIT_TEST(Germany_Netherlands_AvoidLoops)
{
  // https://www.openstreetmap.org/directions?engine=fossgis_osrm_car&route=51.682%2C10.220%3B51.919%2C5.845

  TRouteResult const routeResult =
      CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(51.6823791, 10.2197113), {0., 0.},
                     FromLatLon(51.9187916, 5.8452563));

  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;
  TestRouteLength(route, 405058);
  TestRouteTime(route, 13965.2);
}

UNIT_TEST(Germany_Cologne_Croatia_Zagreb)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(50.924, 6.943), {0., 0.},
                                   FromLatLon(45.806, 15.963), 1074730);
}

UNIT_TEST(Finland_Avoid_CompactedUnclassified)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(61.4677, 24.0025), {0., 0.},
                                   FromLatLon(61.4577, 24.035), 3128.31);
}

// https://github.com/orgs/organicmaps/discussions/5158#discussioncomment-5938807
UNIT_TEST(Greece_Crete_Use_EO94)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(35.5170594, 24.0938699), {0., 0.},
                                   FromLatLon(35.5446109, 24.1312439), 6333.82);
}

UNIT_TEST(Bulgaria_Rosenovo_Dobrich)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(43.6650649, 27.7826578), {0., 0.},
                                   FromLatLon(43.5690961, 27.8307318), 16556.3);
}

UNIT_TEST(Russia_UseGravelPrimary_Not_DefaultTertiary)
{
  /// @todo Actually, tertiary should be tagged as surface=unpaved.
  /// There is an idea to detect and update route if we have leave-enter for the same ref (named) >= primary road:
  /// {80K-004, some tertiary, 80K-004} in a reasonable distance. This is a signal that "some tertiary"
  /// in a middle is an error.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.8466967, 57.303653), {0., 0.},
                                   FromLatLon(55.8260004, 57.0367732), 19910);
}

// https://github.com/organicmaps/organicmaps/issues/5695
UNIT_TEST(Russia_UseGravel_NotPrimaryDetour)
{
  // OSRM, GraphHopper uses gravel, Valhalla makes a detour.

  /// @todo Should use tertiary + gravel + villages (46km) here and below instead of primary (86km)?
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.9315, 58.202), {0., 0.},
                                   FromLatLon(55.7555, 57.8348), 45788);
}

// https://github.com/organicmaps/organicmaps/issues/5695
UNIT_TEST(Russia_CrossMwm_Ferry)
{
  TRouteResult const routeResult =
      CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(55.7840398, 54.0815156), {0., 0.},
                     FromLatLon(55.7726245, 54.0752932));

  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;
  TestRouteLength(route, 1453);
  // 2 hours duration (https://www.openstreetmap.org/way/426120647) + 20 minutes ferry landing penalty.
  /// @todo Not working now, @see SingleVehicleWorldGraph::CalculateETA.
  TEST_GREATER(route.GetTotalTimeSec(), 7200 + 20 * 60, ());
}

// https://github.com/organicmaps/organicmaps/issues/6035
UNIT_TEST(Netherlands_CrossMwm_Ferry)
{
  /// @todo Should work after reducing ferry landing penalty, but nope ..
  /// Can't realize what is going on here, maybe penalty is aggregated 2 times?
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(52.3855418, 6.12969591), {0., 0.},
                                   FromLatLon(52.3924362, 6.12166998), 1322);
}

// https://github.com/organicmaps/organicmaps/issues/6278
UNIT_TEST(Turkey_PreferSecondary_NotResidential)
{
  /// @todo Now the app wrongly takes tertiary (no limits) vs primary/secondary (with maxspeed = 30).
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(41.0529, 28.9201), {0., 0.},
                                   FromLatLon(41.0731, 28.9407), 4783.85);
}

UNIT_TEST(Ireland_NorthernIreland_NoBorderPenalty)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(53.9909441, -7.36035861),
                                   {0., 0.}, FromLatLon(54.9517424, -7.73625795), 138655);
}

UNIT_TEST(Israel_Jerusalem_Palestine_NoBorderPenalty)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(31.4694833, 35.394899), {0., 0.},
                                   FromLatLon(31.7776832, 35.2236876), 76133);
}

// https://github.com/organicmaps/organicmaps/issues/6510
UNIT_TEST(EqualMaxSpeeds_PreferPrimary_NotResidential)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(46.5239, 5.6187), {0., 0.},
                                   FromLatLon(46.5240, 5.6096), 1123);
}

// https://github.com/organicmaps/organicmaps/issues/3033#issuecomment-1798343531
UNIT_TEST(Spain_NoMaxSpeeds_KeepTrunk_NotTrunkLink)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(43.3773971, -3.43177355),
                                   {0., 0.}, FromLatLon(43.3685773, -3.42580007), 1116.79);
}

// https://github.com/organicmaps/organicmaps/issues/8823
UNIT_TEST(LATAM_UsePrimary_NotTrunkDetour)
{
  // 10247 or less should be here.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(4.737768, -74.077599), {0., 0.},
                                   FromLatLon(4.684999, -74.046393), 9814.94);

  /// @todo Still have the strange detour at the end. Due to the 20/30 km/h assignment for the primary_link.
  /// Looks like it is bad to assign maxspeed for _all_ connected links if it is defined for the middle one.
}

// https://github.com/organicmaps/organicmaps/issues/8729
// https://github.com/organicmaps/organicmaps/issues/8541
UNIT_TEST(USA_UseDirt_WithMaxspeed)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(46.5361985, -111.943183),
                                   {0., 0.}, FromLatLon(46.4925409, -112.105446), 20906.5);

  // Big Belt Drive instead of the service road between two parts of Timber Trail Drive.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(46.7336967, -111.926), {0., 0.},
                                   FromLatLon(46.7467037, -111.917147), 3324.62);

  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(42.3889581, 19.7812567), {0., 0.},
                                   FromLatLon(42.3878106, 19.7831402), 247.139);
}

// https://github.com/organicmaps/organicmaps/issues/8507
UNIT_TEST(Norway_MotorVehicleBackward_No)
{
  // Hausmanns gate instead of the service road with a tunnel between Trondheimsveien and Korsgata.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(59.91734, 10.75949), {0., 0.},
                                   FromLatLon(59.91877, 10.75936), 1519.57);

  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(59.919597, 10.759392), {0., 0.},
                                   FromLatLon(59.92056, 10.759317), 419);
}

// https://github.com/organicmaps/organicmaps/issues/9620
UNIT_TEST(Germany_Avoid_Agricultural)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(47.6584463, 11.038139), {0., 0.},
                                   FromLatLon(47.6580109, 11.0432625), 1096.11);
}

// https://github.com/organicmaps/organicmaps/issues/3731
/* Not valid mapping, should be:
 * motor_vehicle = no
 * motor_vehicle:conditional = yes @ (23:00-11:00)
UNIT_TEST(Turkey_MotorVehicle_Conditional_Yes)
{
  using namespace platform::tests_support;

  auto const from = FromLatLon(41.0588601, 28.9133974);
  auto const to = FromLatLon(41.0641461, 28.9144856);

  auto components = CreateAllMapsComponents(VehicleType::Car, {});
  time_t currentTime;
  components->SetCurrentTimeGetter([&currentTime] { return currentTime; });

  currentTime = GetUnixtimeByDate(2025, Month::Oct, 28, 00, 05);
  CalculateRouteAndTestRouteLength(*components, from, {0., 0.}, to, 607);

  currentTime = GetUnixtimeByDate(2025, Month::Oct, 27, 12, 00);
  CalculateRouteAndTestRouteLength(*components, from, {0., 0.}, to, 726);
}
*/

// https://github.com/organicmaps/organicmaps/issues/5280
UNIT_TEST(Colombia_MotorVehicle_Conditional_No)
{
  using namespace platform::tests_support;

  auto const from = FromLatLon(4.70915, -74.06130);
  auto const to = FromLatLon(4.70001, -74.07174);

  auto components = CreateAllMapsComponents(VehicleType::Car, {});
  time_t currentTime;
  components->SetCurrentTimeGetter([&currentTime] { return currentTime; });

  currentTime = GetUnixtimeByWeekday(2025, Month::Oct, Weekday::Monday, 9, 30);
  CalculateRouteAndTestRouteLength(*components, from, {0., 0.}, to, 1959.77);

  // Sunday
  // no @ (Su,PH 07:00-14:00)
  currentTime = GetUnixtimeByWeekday(2025, Month::Oct, Weekday::Sunday, 9, 30);
  CalculateRouteAndTestRouteLength(*components, from, {0., 0.}, to, 2803.13);
}

UNIT_TEST(Belarus_Kopyl_Minsk)
{
  /// @todo OM now uses secondary H8544 (longer) instead of primary P61.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(53.131897, 27.018889), {0., 0.},
                                   FromLatLon(53.57253, 27.47209), 82109);
}

UNIT_TEST(Lithuania_MaxspeedConditional)
{
  using namespace platform::tests_support;

  // A1 motorway
  auto const from = FromLatLon(54.6860678, 25.0537404);
  auto const to = FromLatLon(54.7520237, 24.9163073);

  auto components = CreateAllMapsComponents(VehicleType::Car, {});
  time_t currentTime;
  components->SetCurrentTimeGetter([&currentTime] { return currentTime; });

  // maxspeed = 110 (Nov-Mar)
  currentTime = GetUnixtimeByDate(2026, Month::Feb, 20, 19, 00);
  TRouteResult result = CalculateRoute(*components, from, {0., 0.}, to);
  TEST_EQUAL(result.second, RouterResultCode::NoError, ());
  auto const eta1 = result.first->GetTotalTimeSec();

  // maxspeed = 130
  currentTime = GetUnixtimeByDate(2026, Month::Apr, 20, 14, 00);
  result = CalculateRoute(*components, from, {0., 0.}, to);
  TEST_EQUAL(result.second, RouterResultCode::NoError, ());
  auto const eta2 = result.first->GetTotalTimeSec();

  TEST_LESS(eta2 * 1.1, eta1, ());
}

// https://github.com/organicmaps/organicmaps/issues/10848
UNIT_TEST(Russia_Nsk_NoPassThrough)
{
  // Direct route via "Забалуева"
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(54.989096, 82.814513), {0., 0.},
                                   FromLatLon(54.988888, 82.808875), 418.7);
  // Detour route via "Порт-Артурская" avoiding pass through service
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(54.9886261, 82.8091597), {0., 0.},
                                   FromLatLon(54.9924478, 82.8082036), 1254.17);
  // Direct route via "Магаданская" between the start and the finish on service roads
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.074347, 82.939134), {0., 0.},
                                   FromLatLon(55.076779, 82.935965), 389.916);
}

// https://github.com/organicmaps/organicmaps/issues/3715
UNIT_TEST(USA_Salem_CustomersParking)
{
  // Around the customers parking, like GraphHopper and Valhalla.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(44.9435, -123.0331), {0., 0.},
                                   FromLatLon(44.9423, -123.0332), 489.673);
  /// @todo The way back is 589 m around the parking: its passage costs two turn penalties.
  /// GraphHopper and Valhalla go 179 m through the parking, OSRM 294 m.
}

// https://github.com/organicmaps/organicmaps/issues/7081
UNIT_TEST(UK_Scotland_Biggar_KeepMainRoad)
{
  // The main road, not the longer residential one, like OSRM, GraphHopper and Valhalla.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.49446, -3.69184), {0., 0.},
                                   FromLatLon(55.49042, -3.69469), 535.159);
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(55.49042, -3.69469), {0., 0.},
                                   FromLatLon(55.49446, -3.69184), 535.159);
}

/// @todo Fails: 847 m by two residential streets, OSRM, GraphHopper and Valhalla keep the primary road (870 m).
/// It is not about service roads: the turn penalty doesn't apply to the residential streets.
UNIT_TEST(Cyprus_Episkopi_KeepPrimary)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(34.665564, 32.906134), {0., 0.},
                                   FromLatLon(34.663808, 32.897648), 870.);
}

UNIT_TEST(Cyprus_Larnaca_Roundabout)
{
  // The way back is long by the one-way roads, like OSRM, GraphHopper and Valhalla.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(34.905396, 33.568956), {0., 0.},
                                   FromLatLon(34.907287, 33.564954), 521.9);
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(34.907287, 33.564954), {0., 0.},
                                   FromLatLon(34.905396, 33.568956), 12927.4);
}

// The destination (43.5298373, 5.44563164) lies on Rue de la Treille. The route must
// reach it along a road, not end ~120 m away (on the parallel Rue du Bon Pasteur) with a long straight
// offroad "snap" onto the destination.
// https://github.com/organicmaps/organicmaps/issues/11709
UNIT_TEST(France_RueDeLaTreille_FinishSnap)
{
  auto const finish = FromLatLon(43.5298373, 5.44563164);
  m2::PointD const starts[] = {
      FromLatLon(43.5322251, 5.44530922),  // far start (long one-way detour, but must still reach the finish).
      FromLatLon(43.5308099, 5.44491621),  // near start.
  };

  for (auto const & start : starts)
  {
    TRouteResult const res = CalculateRoute(GetVehicleComponents(VehicleType::Car), start, {0., 0.}, finish);
    TEST_EQUAL(res.second, RouterResultCode::NoError, ());

    auto const & segments = res.first->GetRouteSegments();
    TEST(!segments.empty(), ());

    // The last real road point must be next to the destination: a missing final segment shows up as a
    // long straight offroad jump from the last road point to the finish.
    m2::PointD lastRoadPoint = finish;
    for (auto it = segments.rbegin(); it != segments.rend(); ++it)
    {
      if (it->GetSegment().IsRealSegment())
      {
        lastRoadPoint = it->GetJunction().GetPoint();
        break;
      }
    }
    double const snapM = mercator::DistanceOnEarth(lastRoadPoint, finish);
    TEST_LESS(snapM, 30.0, ("Finish reached with a", snapM, "m offroad snap instead of a final road segment"));
  }
}

// The start and the finish are on a one-way pedestrian street with car access (way 28078958). The start reaches
// a few segments only (a dead end), but the finish is among them.
UNIT_TEST(France_AixEnProvence_StartInDeadEndWithFinish)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(43.5296895, 5.4457428), {0., 0.},
                                   FromLatLon(43.5299246, 5.4467409), 84.7033);
}

// The closest roads to the finish are service roads which cars reach only via motor_vehicle=private streets
// (islands of a few segments). The route must end on the closest reachable road, a parking aisle ~85 m away.
// https://github.com/organicmaps/organicmaps/issues/14034
UNIT_TEST(Georgia_Mtskheta_FinishNearIsolatedServiceRoads)
{
  auto const finish = FromLatLon(41.841579, 44.722296);
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(41.8444, 44.7210), {0., 0.},
                                   finish, 468.051);
  // These starts have no roads within 40 m, and their wider search reaches the islands. The islands must not be
  // taken as the finish, whether they give no start candidate or a start candidate 230 m away.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(41.8424, 44.7255), {0., 0.},
                                   finish, 648.077);
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(41.8421, 44.7253), {0., 0.},
                                   finish, 853.723);
}

// The finish is in a network of forest tracks (~700 segments) without a mapped connection to other roads.
// It is a real island for routing: the route is not found, and the finish must not jump onto the closest
// connected road, which is 1.4 km away (the start is on it). The second finish is in a smaller network
// (~230 segments, a dead end), 2.3 km away from a connected road.
UNIT_TEST(Georgia_FinishInIsolatedTracks_RouteNotFound)
{
  for (auto const & finish : {FromLatLon(41.8435013, 42.5053300), FromLatLon(41.8189392, 42.5520005)})
  {
    TRouteResult const res =
        CalculateRoute(GetVehicleComponents(VehicleType::Car), FromLatLon(41.8419108, 42.4884160), {0., 0.}, finish);
    TEST_EQUAL(res.second, RouterResultCode::RouteNotFound, ());
  }
}

// Regression test: forward and backward A* waves meet on a two-way feature, which used to wire a
// same-feature cycle into the connectibility "parents" graph and hang IndexGraph::IsRestricted forever.
// https://github.com/organicmaps/organicmaps/issues/13063
UNIT_TEST(India_Bangalore_ShortRoute)
{
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Car), FromLatLon(12.963008, 77.648966), {0., 0.},
                                   FromLatLon(12.9600501, 77.6451721), 1997.79);
}

// The variant the user picked must survive a rebuild: after switching to the shorter alternative,
// recalculating the route (as happens after every off-route deviation) has to keep the
// distance-biased weights instead of silently returning the fastest route again.
// https://github.com/organicmaps/organicmaps/issues/13205
UNIT_TEST(Germany_FrankfurtDarmstadt_KeepAlternativeAfterRebuild)
{
  auto & components = GetVehicleComponents(VehicleType::Car);
  // Frankfurt -> Darmstadt: A5 motorway (fastest) vs the shorter B3 (about 1.4 km less).
  Checkpoints const checkpoints(FromLatLon(50.1109, 8.6821), FromLatLon(49.8728, 8.6512));

  // The router keeps the chosen variant until the next route is built; don't leak it into the
  // tests that share these components.
  SCOPE_GUARD(clearRouter, [&components] { components.GetRouter().ClearState(); });

  auto const initial = CalculateRoutes(components, checkpoints);
  TEST_EQUAL(initial.second, RouterResultCode::NoError, ());
  TEST_EQUAL(initial.first.size(), 2, ());

  double const fastestM = initial.first[0]->GetTotalDistanceMeters();
  double const shortestM = initial.first[1]->GetTotalDistanceMeters();
  TEST_LESS(shortestM, fastestM, ());

  // The user switches to the shorter alternative, then the route is rebuilt.
  components.GetRouter().SwapAltRouteToActive();

  auto const rebuilt = CalculateRoutes(components, checkpoints);
  TEST_EQUAL(rebuilt.second, RouterResultCode::NoError, ());
  TEST_EQUAL(rebuilt.first.size(), 2, ());
  TEST_ALMOST_EQUAL_ABS(rebuilt.first[0]->GetTotalDistanceMeters(), shortestM, 1.0, ());
  TEST_ALMOST_EQUAL_ABS(rebuilt.first[1]->GetTotalDistanceMeters(), fastestM, 1.0, ());

  // Switching back to the fastest one is remembered just the same.
  components.GetRouter().SwapAltRouteToActive();

  auto const restored = CalculateRoutes(components, checkpoints);
  TEST_EQUAL(restored.second, RouterResultCode::NoError, ());
  TEST_EQUAL(restored.first.size(), 2, ());
  TEST_ALMOST_EQUAL_ABS(restored.first[0]->GetTotalDistanceMeters(), fastestM, 1.0, ());

  // A new journey resets the choice, including when the distance-biased route was active.
  components.GetRouter().SwapAltRouteToActive();
  components.GetRouter().ClearState();
  auto const newJourney = CalculateRoutes(components, checkpoints);
  TEST_EQUAL(newJourney.second, RouterResultCode::NoError, ());
  TEST_EQUAL(newJourney.first.size(), 2, ());
  TEST_ALMOST_EQUAL_ABS(newJourney.first[0]->GetTotalDistanceMeters(), fastestM, 1.0, ());

  // Move along the selected route far enough to exercise its cached suffix during adjustment.
  auto const & selected = *newJourney.first[1];
  auto const & segments = selected.GetRouteSegments();
  auto const startIt = std::find_if(segments.begin(), segments.end(), [](RouteSegment const & segment)
  { return segment.GetDistFromBeginningMeters() >= 2000.0; });
  TEST(startIt != segments.end(), ());
  Checkpoints const advanced(startIt->GetJunction().GetPoint(), checkpoints.GetFinish());
  components.GetRouter().SwapAltRouteToActive();

  RouterDelegate delegate;
  RoutesResult adjusted;
  TEST_EQUAL(components.GetRouter().CalculateRoute(advanced, {} /* startDirection */, true /* adjust */,
                                                   true /* needAlternatives */, delegate, adjusted),
             RouterResultCode::NoError, ());
  TEST_EQUAL(adjusted.m_routes.size(), 1, ());
  auto const & preferences = adjusted.GetActive().GetRoadRoutingPreferences();
  TEST(preferences, ());
  TEST_EQUAL(preferences->m_strategy, RoadRoutingStrategy::DistanceBiased, ());
  TEST_LESS(Route(adjusted.GetActive()).GetTotalDistanceMeters(), shortestM, ());

  // An adjustment publishes only the active route, but must retain its strategy for a later
  // full rebuild. Compare that rebuild with a fresh fastest-first calculation at the same start.
  auto const afterAdjust = CalculateRoutes(components, advanced);
  TEST_EQUAL(afterAdjust.second, RouterResultCode::NoError, ());
  components.GetRouter().ClearState();
  auto const reference = CalculateRoutes(components, advanced);
  TEST_EQUAL(reference.second, RouterResultCode::NoError, ());
  TEST_EQUAL(reference.first.size(), 2, ());
  TEST_EQUAL(afterAdjust.first.size(), 2, ());
  TEST_ALMOST_EQUAL_ABS(afterAdjust.first[0]->GetTotalDistanceMeters(), reference.first[1]->GetTotalDistanceMeters(),
                        1.0, ());
}

// Worldwide max speed constraint tests across 6 continents (imperial and metric).
// Reference routes verified against OSRM (normal) and Valhalla (auto with top_speed/use_highways=0
// and motor_scooter).
namespace
{
struct RouteSpeedStats
{
  double m_motorwayM = 0.0;
  double m_overCapM = 0.0;
};

RouteSpeedStats MeasureRouteSpeedStats(Route const & route, double capKmPH)
{
  RouteSpeedStats stats;
  double prevDistM = 0.0;
  for (auto const & seg : route.GetRouteSegments())
  {
    double const curDistM = seg.GetDistFromBeginningMeters();
    double const segLenM = std::max(0.0, curDistM - prevDistM);
    prevDistM = curDistM;

    if (seg.GetRoadTypes().Has(RoutingOptions::Motorway))
      stats.m_motorwayM += segLenM;

    auto const limit = seg.GetSpeedLimit(1 /* time */);
    if (limit.IsValid())
    {
      double speedKmPH = 0.0;
      if (limit.IsNumeric())
        speedKmPH = static_cast<double>(limit.GetSpeedKmPH());
      else if (limit.GetSpeed() == kNoneMaxSpeed)
        speedKmPH = 130.0;

      if (speedKmPH > capKmPH + 0.5)
        stats.m_overCapM += segLenM;
    }
  }
  return stats;
}

void TestMaxSpeedAvoidsFastRoads(ms::LatLon const & startLL, ms::LatLon const & finishLL, double capKmPH,
                                 double expectedNormalM, double expectedCappedM)
{
  auto const start = FromLatLon(startLL);
  auto const finish = FromLatLon(finishLL);

  auto const normal = CalculateRoute(GetVehicleComponents(VehicleType::Car), start, {0., 0.}, finish);
  TEST_EQUAL(normal.second, RouterResultCode::NoError, ());
  TEST(normal.first, ());
  TestRouteLength(*normal.first, expectedNormalM);
  auto const normalStats = MeasureRouteSpeedStats(*normal.first, capKmPH);
  TEST_GREATER(normalStats.m_motorwayM, 1000.0, ());
  TEST_GREATER(normalStats.m_overCapM, 1000.0, ());

  MaxSpeedConstraintSetter guard(capKmPH);
  auto const capped = CalculateRoute(GetVehicleComponents(VehicleType::Car), start, {0., 0.}, finish);
  TEST_EQUAL(capped.second, RouterResultCode::NoError, ());
  TEST(capped.first, ());
  TestRouteLength(*capped.first, expectedCappedM);
  auto const cappedStats = MeasureRouteSpeedStats(*capped.first, capKmPH);
  TEST_ALMOST_EQUAL_ABS(cappedStats.m_motorwayM, 0.0, 1.0, ());
  TEST_ALMOST_EQUAL_ABS(cappedStats.m_overCapM, 0.0, 1.0, ());
  TEST_GREATER(capped.first->GetTotalTimeSec(), normal.first->GetTotalTimeSec(), ());
}
}  // namespace

// North America (USA, imperial mph): La Jolla/UTC to Downtown San Diego.
// Normal: OSRM 21.6 km, Valhalla 21.6 km (via I-805 / CA-163 at 65 mph).
// Capped at 45 mph: Valhalla (use_highways=0 & motor_scooter) 22.8 km via surface arterials.
UNIT_TEST(USA_SanDiego_MaxSpeedConstraint)
{
  TestMaxSpeedAvoidsFastRoads({32.8700, -117.2130}, {32.7157, -117.1611}, measurement_utils::MiphToKmph(45.0),
                              21622.2, 22855.7);
}

// North America (Canada, sole connector): Confederation Bridge (80 km/h) from New Brunswick to PEI.
// Normal: OSRM 23.0 km, Valhalla 23.0 km. Capped at 50 km/h: Valhalla 25.7 km (still crosses bridge).
// Confirms soft penalty keeps unavoidable high-speed links routable.
UNIT_TEST(Canada_PEI_Bridge_MaxSpeedConstraint_SoftPenalty)
{
  auto const start = FromLatLon(46.13418, -63.84656);
  auto const finish = FromLatLon(46.26739, -63.63907);

  auto const normal = CalculateRoute(GetVehicleComponents(VehicleType::Car), start, {0., 0.}, finish);
  TEST_EQUAL(normal.second, RouterResultCode::NoError, ());
  TEST(normal.first, ());
  TestRouteLength(*normal.first, 23053.1);

  MaxSpeedConstraintSetter guard(50.0);
  auto const capped = CalculateRoute(GetVehicleComponents(VehicleType::Car), start, {0., 0.}, finish);
  TEST_EQUAL(capped.second, RouterResultCode::NoError, ());
  TEST(capped.first, ());
  TestRouteLength(*capped.first, 26212.9);
  auto const normalStats = MeasureRouteSpeedStats(*normal.first, 50.0);
  auto const cappedStats = MeasureRouteSpeedStats(*capped.first, 50.0);
  TEST_GREATER(cappedStats.m_overCapM, 10000.0, ());
  TEST_LESS(cappedStats.m_overCapM, normalStats.m_overCapM, ());
}

// Europe (Germany, metric km/h): Nikolassee to Charlottenburg in Berlin.
// Normal: OSRM 13.0 km, Valhalla 14.6 km (via A115 AVUS Autobahn).
// Capped at 60 km/h: Valhalla motor_scooter 14.9 km, Valhalla capped 16.4 km (off A115).
UNIT_TEST(Germany_Berlin_MaxSpeedConstraint)
{
  TestMaxSpeedAvoidsFastRoads({52.4216, 13.1782}, {52.5055, 13.2793}, 60.0, 13016.1, 15188.9);
}

// Europe (UK, imperial mph): High Wycombe to Oxford.
// Normal: OSRM 40.0 km, Valhalla 40.0 km (via M40 Motorway at 70 mph).
// Capped at 60 mph: avoids 70 mph M40; Valhalla capped 45.2 km via A40 / A329.
UNIT_TEST(UK_HighWycombe_Oxford_MaxSpeedConstraint)
{
  TestMaxSpeedAvoidsFastRoads({51.6286, -0.7482}, {51.7595, -1.2116}, measurement_utils::MiphToKmph(60.0),
                              39994.1, 43911.9);
}

// Asia (Japan, metric km/h): Shinjuku to Hachioji in Tokyo.
// Normal: OSRM 38.0 km, Valhalla 37.9 km (via Shuto Route 4 / Chuo Expressway).
// Capped at 50 km/h: Valhalla motor_scooter 36.3 km, Valhalla capped 41.3 km via Route 20 (Koshu Kaido).
UNIT_TEST(Japan_Tokyo_MaxSpeedConstraint)
{
  TestMaxSpeedAvoidsFastRoads({35.6896, 139.7006}, {35.6556, 139.3389}, 50.0, 38288.1, 37882.0);
}

// Oceania (Australia, metric km/h): Parramatta to Penrith in Sydney, NSW.
// Normal: OSRM 32.5 km (via M4 Western Motorway at 90-100 km/h).
// Capped at 80 km/h: Valhalla motor_scooter 31.0 km via Great Western Hwy (off M4).
UNIT_TEST(Australia_Sydney_MaxSpeedConstraint)
{
  TestMaxSpeedAvoidsFastRoads({-33.8150, 151.0011}, {-33.7510, 150.6942}, 80.0, 32518.7, 30538.0);
}

// Africa (South Africa, metric km/h): Sandton to Centurion in Gauteng.
// Normal: OSRM 33.7 km, Valhalla 33.8 km (via M1 / N1 Freeway at 120 km/h).
// Capped at 80 km/h: Valhalla capped & motor_scooter 36.1 km via R101 / M60 (off M1 / N1).
UNIT_TEST(SouthAfrica_Gauteng_MaxSpeedConstraint)
{
  TestMaxSpeedAvoidsFastRoads({-26.1076, 28.0567}, {-25.8603, 28.1894}, 80.0, 33886.0, 34515.1);
}

// South America (Argentina, metric km/h): Retiro to Olivos in Buenos Aires.
// Normal: OSRM 14.6 km, Valhalla 14.6 km (via Autopista Illia / Av. Cantilo / General Paz).
// Capped at 60 km/h: Valhalla capped 14.8 km, motor_scooter 15.1 km via Av. del Libertador.
UNIT_TEST(Argentina_BuenosAires_MaxSpeedConstraint)
{
  TestMaxSpeedAvoidsFastRoads({-34.5916, -58.3746}, {-34.5094, -58.4810}, 60.0, 14645.2, 15650.5);
}

}  // namespace route_test
