#include "testing/testing.hpp"

#include "routing/routing_callbacks.hpp"

#include "routing/routing_integration_tests/routing_test_tools.hpp"

#include "platform/platform_tests_support/helpers.hpp"

#include "geometry/mercator.hpp"

#include <algorithm>

namespace pedestrian_route_test
{
using namespace routing;
using namespace routing::turns;
using namespace integration;
using mercator::FromLatLon;

UNIT_TEST(GermanyBremenJunctionToCycleway)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(52.41947, 10.75148), {0., 0.},
                                                mercator::FromLatLon(52.41868, 10.75274), 137.);
}

UNIT_TEST(Zgrad424aTo1207)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.9963, 37.2036), {0., 0.},
                                                mercator::FromLatLon(55.9955, 37.1948), 659.213);
}

UNIT_TEST(Zgrad924aTo418)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.9844, 37.1808), {0., 0.},
                                                mercator::FromLatLon(55.9999, 37.2021), 2447.75);
}

UNIT_TEST(Zgrad924aToFilaretovskyChurch)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.9844, 37.1808), {0., 0.},
                                                mercator::FromLatLon(55.9915, 37.1808), 1194.84);
}

UNIT_TEST(Zgrad924aTo1145)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.9844, 37.1808), {0., 0.},
                                                mercator::FromLatLon(55.9924, 37.1853), 1162.74);
}

UNIT_TEST(MoscowMuzeonToLebedinoeOzeroGorkyPark)
{
  // Fountain is under construction now. Update after finish.
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.7348, 37.606), {0., 0.},
                                                mercator::FromLatLon(55.724, 37.5956), 1763.5);
}

UNIT_TEST(Zgrad315parkingToMusicSchoolBus_BadRoute)
{
  /// @todo Bad route, goes through a highway-tertiary and fake edge.
  // integration::CalculateRouteAndTestRouteLength(
  //     integration::GetVehicleComponents(VehicleType::Pedestrian),
  //     mercator::FromLatLon(55.9996, 37.2174), {0., 0.},
  //     mercator::FromLatLon(55.999963, 37.2179159), 164.);

  // A bit far end point and the route is ok.
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.9996, 37.2174), {0., 0.},
                                                mercator::FromLatLon(55.9999757, 37.217925), 165.423);
}

UNIT_TEST(Zgrad924aToKrukovo)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.9844, 37.1808), {0., 0.},
                                                mercator::FromLatLon(55.9802, 37.1736), 954.346);
}

UNIT_TEST(MoscowMailRuStarbucksToPetrovskoRazumovskyAlley)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.7971, 37.5376), {0., 0.},
                                                mercator::FromLatLon(55.7953, 37.5597), 1802.31);
}

UNIT_TEST(AustraliaMelburn_AvoidMotorway)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(-37.7936, 144.985), {0., 0.},
                                                mercator::FromLatLon(-37.7892861, 145.025694), 4540.39);
}

UNIT_TEST(AustriaWein_AvoidTrunk)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(48.233, 16.3562), {0., 0.},
                                                mercator::FromLatLon(48.2458, 16.3704), 2172.23);
}

UNIT_TEST(FranceParis_AvoidBridleway)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(48.859, 2.25452), {0., 0.},
                                                mercator::FromLatLon(48.8634, 2.24315), 1049.);
}

UNIT_TEST(HungaryBudapest_AvoidMotorway)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(47.56566, 19.14942), {0., 0.},
                                                mercator::FromLatLon(47.593, 19.24018), 10179.6);
}

UNIT_TEST(PolandWarshaw_AvoidCycleway)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(52.2487, 21.0173), {0., 0.},
                                                mercator::FromLatLon(52.25, 21.0164), 177.626);
}

UNIT_TEST(SwedenStockholmSlussenHiltonToMaritimeMuseum)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(59.32046, 18.06924), {0.0, 0.0},
                                                mercator::FromLatLon(59.32751, 18.09092), 3445.22);
}

UNIT_TEST(SwedenStockholmSlussenHiltonToAfChapmanHostel)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(59.32045, 18.06928), {0., 0.},
                                                mercator::FromLatLon(59.3254, 18.08022), 2170.87);
}

UNIT_TEST(EstoniaTallinnRadissonHiltonToCatherdalChurch)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(59.4362, 24.7682), {0., 0.},
                                                mercator::FromLatLon(59.437, 24.7392), 1972.54);
}

UNIT_TEST(EstoniaTallinnRadissonHiltonToSkypeOffice)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(59.4362, 24.7682), {0., 0.},
                                                mercator::FromLatLon(59.3971, 24.661), 8673.);
}

UNIT_TEST(BelarusMinksHotelYubileyniToChurchSaintsSimonAndHelen)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(53.9112, 27.5466), {0., 0.},
                                                mercator::FromLatLon(53.8965, 27.5476), 2151.28);
}

UNIT_TEST(BelarusMinksBarURatushiToMoscowBusStation)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(53.9045, 27.5569), {0., 0.},
                                                mercator::FromLatLon(53.889, 27.5466), 2395.3);
}

UNIT_TEST(BelarusBobruisk50LetVlksmToSanatoryShinnik)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(53.1638, 29.1804), {0., 0.},
                                                mercator::FromLatLon(53.179, 29.1682), 2400.);
}

UNIT_TEST(BelarusBobruisk50LetVlksmToArena)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(53.1638, 29.1804), {0., 0.},
                                                mercator::FromLatLon(53.1424, 29.2467), 6123.0);
}

UNIT_TEST(RussiaTaganrogSyzranov10k3ToSoftech)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(47.2183, 38.8634), {0., 0.},
                                                mercator::FromLatLon(47.2, 38.8878), 3752.68);
}

UNIT_TEST(RussiaTaganrogSyzranov10k3ToTruseE)
{
  // In the end prefers longer footway instead of secondary (no other tags).
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(47.2183, 38.8634), {0., 0.},
                                                mercator::FromLatLon(47.2048, 38.9441), 7536.52);
}

UNIT_TEST(RussiaTaganrogSyzranov10k3ToLazo5k2)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(47.2183, 38.8634), {0., 0.},
                                                mercator::FromLatLon(47.2584, 38.9128), 7748);
}

UNIT_TEST(RussiaTaganrogJukova2ToBolBulvarnaya8)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(47.2768, 38.9282), {0., 0.},
                                                mercator::FromLatLon(47.2412, 38.8902), 6239.);
}

UNIT_TEST(RussiaTaganrogCheckhova267k2ToKotlostroy33)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(47.2200, 38.8906), {0., 0.},
                                                mercator::FromLatLon(47.2459, 38.8937), 3485.);
}

UNIT_TEST(RussiaTaganrogCheckhova267k2ToBolBulvarnaya8)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(47.2200, 38.8906), {0., 0.},
                                                mercator::FromLatLon(47.2412, 38.8902), 2834.47);
}

UNIT_TEST(RussiaRostovOnDonPrKosmonavtovToDneprovsky120b)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(47.2811, 39.7178), {0., 0.},
                                                mercator::FromLatLon(47.2875, 39.759), 4300.);
}

UNIT_TEST(TurkeyKemerPalmetResortToYachtClub)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(36.6143, 30.5572), {0., 0.},
                                                mercator::FromLatLon(36.6004, 30.576), 2992.);
}

UNIT_TEST(CzechPragueNode5ToHilton)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(50.0653, 14.4031), {0., 0.},
                                                mercator::FromLatLon(50.0933, 14.4397), 5106.);
}

/// @todo Here maybe some +-100m differencies. OM workd like OSRM here.
/// @{
UNIT_TEST(CzechPragueHiltonToKarlovMost)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(50.0933, 14.4397), {0., 0.},
                                                mercator::FromLatLon(50.0864, 14.4124), 2427);
}

UNIT_TEST(CzechPragueHiltonToNicholasChurch)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(50.0933, 14.4397), {0., 0.},
                                                mercator::FromLatLon(50.088, 14.4032), 3196);
}
/// @}

UNIT_TEST(CzechPragueHiltonToKvetniceViewpoint)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(50.0933, 14.4397), {0., 0.},
                                                mercator::FromLatLon(50.0806, 14.3973), 4649.68);
}

/// @todo Aborts in Debug: the ASSERT in CorrectCandidatesSegmentByOutgoing() (turns_generator.cpp) fires for the last
/// turn before the finish of the 2260.88 m route. The same ASSERT fires for this approach to the finish without
/// the route change, e.g. from 59.9382486, 30.3169028.
UNIT_TEST(RussiaSaintPetersburgMoyka93ToAlexanderColumn)
{
  // Should use "Большая Морская улица" as a final street segment.
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(59.9241, 30.323), {0., 0.},
                                                mercator::FromLatLon(59.939, 30.3159), 2240.88);
}

UNIT_TEST(RussiaSaintPetersburgMoyka93ToMarsovoPole)
{
  // OM follows left bank of Griboedova, while can keep right bank and make a small detour around church.
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(59.9241, 30.323), {0., 0.},
                                                mercator::FromLatLon(59.9436, 30.3318), 2755);
}

// Good test to check access:conditional (through bridges)
UNIT_TEST(Russia_SaintPetersburg_Bridge_Access_Conditional)
{
  using namespace platform::tests_support;

  auto const from = mercator::FromLatLon(59.9241, 30.323);
  auto const to = mercator::FromLatLon(59.9556857, 30.33764);

  auto components = CreateAllMapsComponents(VehicleType::Pedestrian, {});
  time_t currentTime;
  components->SetCurrentTimeGetter([&currentTime] { return currentTime; });

  currentTime = GetUnixtimeByDate(2025, Month::Oct, 27, 12, 00);
  integration::CalculateRouteAndTestRouteLength(*components, from, {0., 0.}, to, 4655.73);

  // no @ (Apr-Nov 01:20-04:50)
  currentTime = GetUnixtimeByDate(2025, Month::Oct, 27, 03, 00);
  integration::CalculateRouteAndTestRouteLength(*components, from, {0., 0.}, to, 7051.32);
}

UNIT_TEST(RussiaSaintPetersburgPetrPaulChurchToDolphins)
{
  using namespace platform::tests_support;

  // The route crosses drawbridges with access:conditional, see Russia_SaintPetersburg_Bridge_Access_Conditional.
  auto components = CreateAllMapsComponents(VehicleType::Pedestrian, {});
  time_t currentTime = GetUnixtimeByDate(2025, Month::Oct, 27, 12, 00);
  components->SetCurrentTimeGetter([&currentTime] { return currentTime; });

  integration::CalculateRouteAndTestRouteLength(*components, mercator::FromLatLon(59.9502, 30.3165), {0., 0.},
                                                mercator::FromLatLon(59.973, 30.2702), 4770.68);
}

UNIT_TEST(RussiaPetergofEntranceToErmitagePalace)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(59.8806, 29.904), {0., 0.},
                                                mercator::FromLatLon(59.8889, 29.9034), 1073.);
}

UNIT_TEST(RussiaPetergofMarlyPalaceToTrainStation)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(59.8887, 29.8963), {0., 0.},
                                                mercator::FromLatLon(59.8648, 29.9251), 3885.);
}

UNIT_TEST(RussiaMoscowMailRuToTsarCannon)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.79703, 37.53761), {0., 0.},
                                                mercator::FromLatLon(55.75146, 37.61792), 7989.);
}

UNIT_TEST(RussiaMoscowHovrinoStationToKasperskyLab)
{
  // Prefers longer park footways, OSRM, GraphHopper, Valhalla and the OM alternative are 5.1-5.4 km.
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.8701, 37.50833), {0., 0.},
                                                mercator::FromLatLon(55.83715, 37.48132), 5558.4);
}

UNIT_TEST(ItalyRome_WalkOverStreetWithSidewalkBoth)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(41.9052, 12.4106), {0., 0.},
                                                mercator::FromLatLon(41.9226, 12.4216), 2413.);
}

UNIT_TEST(USARedlandsEsriHQToRedlandsCommunity)
{
  // OM makes like OSRM with footway.
  // Valhalla uses shorter South San Mateo + West Olive.
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(34.0556, -117.19567), {0., 0.},
                                                mercator::FromLatLon(34.03682, -117.20649), 3212.65);
}

UNIT_TEST(USANewYorkEmpireStateBuildingToUnitedNations)
{
  /// @todo Fancy route, using pedestrian-area.
  /// Probably, the whole idea of routing using area borders is not good :)
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(40.74844, -73.98566), {0., 0.},
                                                mercator::FromLatLon(40.75047, -73.96759), 2265.);
}

// Test on walking around a ford on an mwm border.
UNIT_TEST(CrossMwmRussiaPStaiToBelarusDrazdy)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.014, 30.95552), {0., 0.},
                                                mercator::FromLatLon(55.01437, 30.8858), 4835.76);
}

UNIT_TEST(Russia_ZgradPanfilovskyUndergroundCrossing_TurnTest)
{
  TRouteResult const routeResult = integration::CalculateRoute(
      integration::GetVehicleComponents(VehicleType::Pedestrian), mercator::FromLatLon(55.98401, 37.17979), {0., 0.},
      mercator::FromLatLon(55.98419, 37.17938));

  Route const & route = *routeResult.first;
  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  integration::TestRouteLength(route, 151.0);

  std::vector<turns::TurnItem> t;
  route.GetTurnsForTesting(t);
  TEST_EQUAL(t.size(), 3, ());

  TEST_EQUAL(t[0].m_pedestrianTurn, PedestrianDirection::TurnRight, ());
  TEST_EQUAL(t[1].m_pedestrianTurn, PedestrianDirection::TurnRight, ());
  TEST_EQUAL(t[2].m_pedestrianTurn, PedestrianDirection::ReachedYourDestination, ());
}

UNIT_TEST(Russia_Moscow_HydroprojectBridgeCrossing_TurnTest)
{
  TRouteResult const routeResult = integration::CalculateRoute(
      integration::GetVehicleComponents(VehicleType::Pedestrian), mercator::FromLatLon(55.80867, 37.50575), {0., 0.},
      mercator::FromLatLon(55.80884, 37.50668));

  Route const & route = *routeResult.first;
  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  // I don't see any bad routing sections here. Make actual value.
  integration::TestRouteLength(route, 261.349);

  std::vector<turns::TurnItem> t;
  route.GetTurnsForTesting(t);
  TEST_EQUAL(t.size(), 7, ());

  TEST_EQUAL(t[0].m_pedestrianTurn, PedestrianDirection::TurnLeft, ());
  TEST_EQUAL(t[1].m_pedestrianTurn, PedestrianDirection::TurnRight, ());
  TEST_EQUAL(t[2].m_pedestrianTurn, PedestrianDirection::TurnLeft, ());
  TEST_EQUAL(t[3].m_pedestrianTurn, PedestrianDirection::TurnLeft, ());
  TEST_EQUAL(t[4].m_pedestrianTurn, PedestrianDirection::TurnLeft, ());
  TEST_EQUAL(t[5].m_pedestrianTurn, PedestrianDirection::TurnRight, ());
  TEST_EQUAL(t[6].m_pedestrianTurn, PedestrianDirection::ReachedYourDestination, ());
}

UNIT_TEST(Belarus_Minsk_RenaissanceHotelUndergroundCross_TurnTest)
{
  TRouteResult const routeResult = integration::CalculateRoute(
      integration::GetVehicleComponents(VehicleType::Pedestrian), mercator::FromLatLon(53.89296, 27.52775), {0., 0.},
      mercator::FromLatLon(53.89262, 27.52838));

  Route const & route = *routeResult.first;
  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  integration::TestRouteLength(route, 129.0);

  std::vector<turns::TurnItem> t;
  route.GetTurnsForTesting(t);
  TEST_EQUAL(t.size(), 6, ());

  TEST_EQUAL(t[0].m_pedestrianTurn, PedestrianDirection::TurnRight, ());
  TEST_EQUAL(t[1].m_pedestrianTurn, PedestrianDirection::TurnRight, ());
  TEST_EQUAL(t[2].m_pedestrianTurn, PedestrianDirection::TurnRight, ());
  TEST_EQUAL(t[3].m_pedestrianTurn, PedestrianDirection::TurnRight, ());
  TEST_EQUAL(t[4].m_pedestrianTurn, PedestrianDirection::TurnRight, ());
  TEST_EQUAL(t[5].m_pedestrianTurn, PedestrianDirection::ReachedYourDestination, ());
}

UNIT_TEST(MoscowVodnyStadiumHighwayPlatform)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.83955, 37.48692), {0., 0.},
                                                mercator::FromLatLon(55.84061, 37.48636), 136.115);
}

UNIT_TEST(Russia_Moscow_SevTushinoParkPedestrianOnePoint_TurnTest)
{
  m2::PointD const point = mercator::FromLatLon(55.8719, 37.4464);
  TRouteResult const routeResult =
      integration::CalculateRoute(integration::GetVehicleComponents(VehicleType::Pedestrian), point, {0.0, 0.0}, point);

  Route const & route = *routeResult.first;
  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  integration::TestRouteLength(route, 0.0);

  integration::TestTurnCount(route, 0 /* expectedTurnCount */);
}

UNIT_TEST(MoscowKashirskoe16ToVorobeviGori)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.66230, 37.63214), {0., 0.},
                                                mercator::FromLatLon(55.70934, 37.54232), 9232.81);
}

// Test on building pedestrian route past ferry.
UNIT_TEST(SwitzerlandSaintBlaisePedestrianPastFerry)
{
  // New value has bigger ditance (+100 meters), but better ETA (-1 minute).
  // Check with intermediate point {47.0098, 6.9770}

  /// @todo After reducing GetFerryLandingPenalty, the app takes ferry here (1184 meters, 708 seconds).
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(47.010336, 6.982954), {0.0, 0.0},
                                                mercator::FromLatLon(47.005817, 6.970227), 1662.43);
}

// Test on building pedestrian route past ferry.
UNIT_TEST(NetherlandsAmsterdamPedestrianPastFerry)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(52.38075, 4.89938), {0.0, 0.0},
                                                mercator::FromLatLon(52.40194, 4.89038), 2553.18);
}

// Test on building pedestrian route past ferry.
UNIT_TEST(ItalyVenicePedestrianPastFerry)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(45.4375, 12.33549), {0.0, 0.0},
                                                mercator::FromLatLon(45.44057, 12.33393), 725.4);
}

// Test on climbing from Priut11 to Elbrus mountain.
UNIT_TEST(RussiaPriut11Elbrus)
{
  integration::CalculateRouteAndTestRouteTime(
      integration::GetVehicleComponents(VehicleType::Pedestrian), mercator::FromLatLon(43.31475, 42.46035), {0., 0.},
      mercator::FromLatLon(43.35254, 42.43788), 37753.4 /* expectedTimeSeconds */);
}

// Test on going down from Elbrus mountain to Priut11.
UNIT_TEST(RussiaElbrusPriut11)
{
  integration::CalculateRouteAndTestRouteTime(
      integration::GetVehicleComponents(VehicleType::Pedestrian), mercator::FromLatLon(43.35254, 42.43788), {0., 0.},
      mercator::FromLatLon(43.31475, 42.46035), 15878.9 /* expectedTimeSeconds */);
}

// Test on going straight forward on primary road.
UNIT_TEST(BudvaPrimaryRoad)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(42.2884527, 18.8456794), {0., 0.},
                                                mercator::FromLatLon(42.2880575, 18.8492896), 412.66);
}

// Test on start and finish route which lies on a feature crossed by a mwm border and a ford.
UNIT_TEST(RussiaSmolenskAriaFeatureCrossingBorderWithFord)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(55.01727, 30.91566), {0., 0.},
                                                mercator::FromLatLon(55.01867, 30.91285), 298.6);
}

UNIT_TEST(NoTurnOnForkingRoad_TurnTest)
{
  TRouteResult const routeResult = integration::CalculateRoute(
      integration::GetVehicleComponents(VehicleType::Pedestrian), mercator::FromLatLon(55.67505, 37.51851), {0.0, 0.0},
      mercator::FromLatLon(55.6748507, 37.5177359));

  Route const & route = *routeResult.first;
  RouterResultCode const result = routeResult.second;
  TEST_EQUAL(result, RouterResultCode::NoError, ());

  integration::TestRouteLength(route, 64.655);

  /// @todo t[1].m_pedestrianTurn, PedestrianDirection::TurnRight is redundant here.
  std::vector<turns::TurnItem> t;
  route.GetTurnsForTesting(t);
  TEST_EQUAL(t.size(), 2, ());
  TEST_EQUAL(t[0].m_pedestrianTurn, PedestrianDirection::TurnLeft, ());
}

UNIT_TEST(NoTurnOnForkingRoad2_TurnTest)
{
  TRouteResult const routeResult = integration::CalculateRoute(
      integration::GetVehicleComponents(VehicleType::Pedestrian), mercator::FromLatLon(55.68336, 37.49492), {0.0, 0.0},
      mercator::FromLatLon(55.68488, 37.49789));

  TEST_EQUAL(routeResult.second, RouterResultCode::NoError, ());
  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;

  integration::TestRouteLength(route, 300.0);

  // Unfortunatelly, we don't have SlightRight for pedestrians, but current turns are OK.
  // https://www.openstreetmap.org/directions?engine=graphhopper_foot&route=55.68336%2C37.49492%3B55.68488%2C37.49789
  std::vector<turns::TurnItem> t;
  route.GetTurnsForTesting(t);
  TEST_EQUAL(t.size(), 3, (t));

  TEST_EQUAL(t[0].m_pedestrianTurn, PedestrianDirection::TurnRight, ());
  TEST_EQUAL(t[1].m_pedestrianTurn, PedestrianDirection::TurnRight, ());
}

UNIT_TEST(Hungary_UseFootways)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(45.8587043, 18.2863972), {0., 0.},
                                                mercator::FromLatLon(45.858625, 18.285348), 95.7657);
}

UNIT_TEST(France_Uphill_Downlhill)
{
  // https://www.openstreetmap.org/directions?engine=fossgis_osrm_foot&route=45.3211%2C3.6954%3B45.2353%2C3.8575
  // Same as OSRM.

  double timeDownhill, timeUphill;
  {
    TRouteResult const routeResult =
        CalculateRoute(GetVehicleComponents(VehicleType::Pedestrian), FromLatLon(45.32111, 3.69535), {0., 0.},
                       FromLatLon(45.235327, 3.857533));

    TEST_EQUAL(routeResult.second, RouterResultCode::NoError, ());
    TEST(routeResult.first, ());
    Route const & route = *routeResult.first;

    TestRouteLength(route, 19771);
    timeDownhill = route.GetTotalTimeSec();
    TEST_GREATER(timeDownhill, 4 * 3600, ());
  }

  {
    TRouteResult const routeResult =
        CalculateRoute(GetVehicleComponents(VehicleType::Pedestrian), FromLatLon(45.235327, 3.857533), {0., 0.},
                       FromLatLon(45.32111, 3.69535));

    TEST_EQUAL(routeResult.second, RouterResultCode::NoError, ());
    TEST(routeResult.first, ());
    Route const & route = *routeResult.first;

    TestRouteLength(route, 19771);
    timeUphill = route.GetTotalTimeSec();
    TEST_GREATER(timeUphill, 4 * 3600, ());
  }

  TEST_GREATER(timeUphill - timeDownhill, 900, ());
}

// https://github.com/organicmaps/organicmaps/issues/1342
UNIT_TEST(Crimea_Altitude_Mountains)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(44.7600296, 34.3247698), {0., 0.},
                                                mercator::FromLatLon(44.7632754, 34.313077), 1303.43);
}

// https://github.com/organicmaps/organicmaps/issues/2803
UNIT_TEST(Italy_Rome_Altitude_Footway)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(41.899384, 12.4980887), {0., 0.},
                                                mercator::FromLatLon(41.9007759, 12.4994956), 203.861);
}

UNIT_TEST(Romania_Mountains_ETA)
{
  TRouteResult const routeResult = CalculateRoute(GetVehicleComponents(VehicleType::Pedestrian),
                                                  FromLatLon(45.5450, 25.2584), {0., 0.}, FromLatLon(45.5223, 25.2806));

  TEST_EQUAL(routeResult.second, RouterResultCode::NoError, ());
  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;

  TestRouteLength(route, 4712.19);
  route.GetTotalTimeSec();
  TEST_LESS(route.GetTotalTimeSec(), 2.5 * 3600, ());
}

// Check piligrim routes here: www santiago.nl/downloads/
UNIT_TEST(Spain_N634_Piligrim_Road)
{
  integration::CalculateRouteAndTestRouteLength(integration::GetVehicleComponents(VehicleType::Pedestrian),
                                                mercator::FromLatLon(43.5488528, -6.4696861), {0., 0.},
                                                mercator::FromLatLon(43.5435194, -6.5340694), 7217.93);
}

// https://github.com/organicmaps/organicmaps/issues/5410
UNIT_TEST(Australia_Mountains_Downlhill)
{
  TRouteResult const routeResult =
      CalculateRoute(GetVehicleComponents(VehicleType::Pedestrian), FromLatLon(-33.7374169, 150.283131), {0., 0.},
                     FromLatLon(-33.7375786, 150.283347));

  TEST_EQUAL(routeResult.second, RouterResultCode::NoError, ());
  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;

  TestRouteLength(route, 34.0359);
  // Altitudes diff is (817 -> 803). Raw SRTM has a cliff here (898 -> 799).
  double const eta = route.GetTotalTimeSec();
  TEST(2 * 60 < eta && eta < 4 * 60, (eta));
}

UNIT_TEST(Turkey_UsePrimary)
{
  // Use detour with residential + sidewalk instead of primary. Primary as the alt route.
  /// @todo OSRM, GH, Valhalla use primary, and for Turkey it looks acceptable.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Pedestrian), FromLatLon(38.7352697, 35.516104),
                                   {0., 0.}, FromLatLon(38.7398797, 35.5170627), 679.702);

  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Pedestrian), FromLatLon(38.7168708, 35.4903164),
                                   {0., 0.}, FromLatLon(38.7207386, 35.4811178), 1050.39);
}

UNIT_TEST(Georgia_UsePrimary)
{
  TRouteResult const routeResult =
      CalculateRoute(GetVehicleComponents(VehicleType::Pedestrian), FromLatLon(42.7175722, 42.0496444), {0., 0.},
                     FromLatLon(43.0451, 42.3742778));

  TEST_EQUAL(routeResult.second, RouterResultCode::NoError, ());
  TEST(routeResult.first, ());
  Route const & route = *routeResult.first;

  TestRouteLength(route, 68595);
  double const eta = route.GetTotalTimeSec();
  TEST(19 * 3600 < eta && eta < 21 * 3600, (eta));
}

UNIT_TEST(Belarus_PedestrianArea)
{
  // No dedicated ways around, only pedestrian relation.
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Pedestrian), FromLatLon(53.91226, 27.7738853),
                                   {0., 0.}, FromLatLon(53.911506, 27.7723211), 281.0);
}

UNIT_TEST(UK_HighwayPlatform)
{
  // highway=platform tag is routable
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Pedestrian), FromLatLon(51.498581, -0.069292),
                                   {0., 0.}, FromLatLon(51.498604, -0.069994), 63.5389);
}

UNIT_TEST(Argentina_BuenosAires_FinishInsideIsolatedFootwayArea)
{
  // The finish is inside a walkway ring around a carousel: a footway area (relation 20961175) that has no
  // common node with other roads. It must not be the only finish candidate, fencing off the connected
  // footway loop around it (way 679617125).
  auto const finish = FromLatLon(-34.5885056, -58.3973944);
  auto const res = CalculateRoute(GetVehicleComponents(VehicleType::Pedestrian), FromLatLon(-34.5903938, -58.4017671),
                                  {0., 0.}, finish);
  TEST_EQUAL(res.second, RouterResultCode::NoError, ());
  auto const & segments = res.first->GetRouteSegments();
  auto const last =
      std::find_if(segments.rbegin(), segments.rend(), [](auto const & s) { return s.GetSegment().IsRealSegment(); });
  TEST(last != segments.rend(), ());
  TEST_LESS(mercator::DistanceOnEarth(last->GetJunction().GetPoint(), finish), 10.0, ());
}

// The point is in an isolated cluster of footways (~280 segments, too big for the dead-end check)
// near Centre Pompidou. Both the start and the finish must be snapped out of it.
// https://github.com/organicmaps/organicmaps/issues/4939
UNIT_TEST(FranceParis_EndingInIsolatedCluster)
{
  auto const isolated = FromLatLon(48.8605222, 2.3524389);
  auto const cityHall = FromLatLon(48.8566, 2.3522);
  CalculateRouteAndTestRouteLength(GetVehicleComponents(VehicleType::Pedestrian), isolated, {0., 0.}, cityHall,
                                   635.935);

  // The first subroute finishes in the cluster. The second one starts from its end, which can't be moved,
  // and finishes in the cluster too.
  TRouteResult const res =
      CalculateRoute(GetVehicleComponents(VehicleType::Pedestrian),
                     Checkpoints({cityHall, isolated, FromLatLon(48.86058, 2.35250)}), {} /* guides */);
  TEST_EQUAL(res.second, RouterResultCode::NoError, ());
  TestRouteLength(*res.first, 689.907);
}
}  // namespace pedestrian_route_test
