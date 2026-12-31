#include "testing/testing.hpp"

#include "generator/altitude_generator.hpp"
#include "generator/generator_tests_support/test_generator.hpp"
#include "generator/transit_generator.hpp"

#include "routing/index_router.hpp"
#include "routing/route.hpp"
#include "routing/routing_options.hpp"
#include "routing/world_graph.hpp"

#include "indexer/feature.hpp"

#include "storage/country_info_getter.hpp"

#include "platform/local_country_file.hpp"
#include "platform/platform.hpp"

#include "geometry/mercator.hpp"

#include "base/file_name_utils.hpp"

#include "traffic/traffic_cache.hpp"

#include <algorithm>
#include <functional>
#include <iterator>
#include <map>
#include <utility>

namespace routing_preference_tests
{
using namespace routing;

class RoutingPreferenceFixture : public generator::tests_support::TestRawGenerator
{
public:
  FrozenDataSource m_data;
  traffic::TrafficCache m_traffic;
  std::shared_ptr<NumMwmIds> m_ids = std::make_shared<NumMwmIds>();
  std::shared_ptr<m4::Tree<NumMwmId>> m_tree = std::make_shared<m4::Tree<NumMwmId>>();
  m2::RectD m_bounds;
  std::function<void()> m_onFirstCountryLookup;

  explicit RoutingPreferenceFixture(std::string const & fixture = "routing_options.osm",
                                    AltitudeGetter * altitudes = nullptr)
  {
    BuildFB(GetPlatform().ReadPathForFile("test_data/osm/" + fixture), "Germany");
    BuildFeatures("Germany");
    BuildRouting("Germany", "Germany");
    BuildCrossMwm("Germany", "Germany");
    if (altitudes)
      BuildRoadAltitudes(GetMwmPath("Germany"), *altitudes);
    auto const file = platform::LocalCountryFile::MakeTemporary(GetMwmPath("Germany"));
    auto const [id, status] = m_data.RegisterMap(file);
    CHECK_EQUAL(status, MwmSet::RegResult::Success, ());
    m_ids->RegisterFile(file.GetCountryFile());
    auto const handle = m_data.GetMwmHandleById(id);
    m_bounds = handle.GetValue()->GetHeader().GetBounds();
    m_tree->Add(m_ids->GetId(file.GetCountryFile()), m_bounds);
  }

  std::unique_ptr<IndexRouter> Router(VehicleType vehicle, bool loadAltitudes = false)
  {
    return std::make_unique<IndexRouter>(vehicle, loadAltitudes, [](std::string const &) { return std::string(); },
                                         [this](m2::PointD const &)
    {
      if (m_onFirstCountryLookup)
        std::exchange(m_onFirstCountryLookup, {})();
      return "Germany";
    }, [this](std::string const &) { return m_bounds; }, m_ids, m_tree, m_traffic, m_data);
  }

  static bool UsesRoadType(RouteBase const & route, RoutingOptions::Road road)
  {
    for (auto const & segment : route.GetRouteSegments())
      if (segment.GetRoadTypes().Has(road))
        return true;
    return false;
  }

  static RoadRoutingPreferences const & Preferences(RouteBase const & route)
  {
    auto const & preferences = route.GetRoadRoutingPreferences();
    TEST(preferences, ());
    return *preferences;
  }

  static RouterResultCode Calculate(IndexRouter & router, RoutesResult & result, RouterDelegate const & delegate = {},
                                    bool adjust = false, bool alternatives = false, bool intermediate = false)
  {
    // The finish is over 10 km away so an unchanged request can reuse the adjustment cache.
    // The cached first leg ends at a road vertex so off-road connector costs stay within the
    // five-minute adjustment budget.
    std::vector<m2::PointD> points = {intermediate
                                          ? mercator::FromLatLon(adjust ? 0.9999 : 1.0001, adjust ? 1.0103 : 1.0101)
                                          : mercator::FromLatLon(1, 1.01)};
    if (intermediate)
      points.push_back(mercator::FromLatLon(1.0001, 1.0105));
    points.push_back(mercator::FromLatLon(1, 1.49));
    return router.CalculateRoute(Checkpoints(std::move(points)), {}, adjust, alternatives, delegate, result);
  }

private:
  RoutingOptionSetter m_car{0, VehicleType::Car};
  RoutingOptionSetter m_bicycle{0, VehicleType::Bicycle};
  RoutingOptionSetter m_pedestrian{0, VehicleType::Pedestrian};
};

class SurfaceRoutingFixture : public RoutingPreferenceFixture
{
public:
  explicit SurfaceRoutingFixture(AltitudeGetter * altitudes = nullptr)
    : RoutingPreferenceFixture("routing_surfaces.osm", altitudes)
  {
    ForEachFeature("Germany", [this](auto const & feature)
    { m_features.emplace(feature->GetDefaultName(), feature->GetID().m_index); });
  }

  Segment NamedSegment(std::string const & name) const { return Segment(0, m_features.at(name), 0, true); }

  static RouterResultCode CalculateRequiredRoad(IndexRouter & router, RoutesResult & result)
  {
    return router.CalculateRoute(Checkpoints(mercator::FromLatLon(2, 1.01), mercator::FromLatLon(2, 1.09)), {}, false,
                                 true, {}, result);
  }

private:
  std::map<std::string, uint32_t> m_features;
};

UNIT_TEST(Routing_PreservesRoadAltitudesAndNumericFallbacks)
{
  class RoadAltitudes : public AltitudeGetter
  {
  public:
    explicit RoadAltitudes(bool omitFinish) : m_omitFinish(omitFinish) {}

    geometry::Altitude GetAltitude(m2::PointD const & point) override
    {
      // The last road has the same numeric heights when its samples are replaced by the section minimum.
      if (m_omitFinish && point.x > 1.095)
        return geometry::kInvalidAltitude;
      return point.x < 1.02 ? 100 : 0;
    }

  private:
    bool m_omitFinish;
  };

  auto const calculate = [](SurfaceRoutingFixture & fixture, bool loadAltitudes)
  {
    auto router = fixture.Router(VehicleType::Bicycle, loadAltitudes);
    RoutesResult result;
    TEST_EQUAL(SurfaceRoutingFixture::CalculateRequiredRoad(*router, result), RouterResultCode::NoError, ());
    return Route(result.GetActive());
  };

  RoadAltitudes completeHeights(false);
  SurfaceRoutingFixture completeMap(&completeHeights);
  auto const complete = calculate(completeMap, true /* loadAltitudes */);
  TEST(complete.HaveAltitudes(), ());
  geometry::Altitudes altitudes;
  complete.GetAltitudes(altitudes);
  TEST_GREATER(altitudes.front(), 75, ());
  TEST_LESS(altitudes.front(), 85, ());
  TEST_EQUAL(altitudes.back(), 0, ());
  auto const disabled = calculate(completeMap, false /* loadAltitudes */);
  TEST(!disabled.HaveAltitudes(), ());
  disabled.GetAltitudes(altitudes);
  TEST(std::ranges::all_of(altitudes, [](auto altitude) { return altitude == geometry::kInvalidAltitude; }), ());

  RoadAltitudes partialHeights(true);
  SurfaceRoutingFixture partialMap(&partialHeights);
  auto const partial = calculate(partialMap, true /* loadAltitudes */);
  TEST(!partial.HaveAltitudes(), ());
  partial.GetAltitudes(altitudes);
  TEST_EQUAL(altitudes.front(), complete.GetSubrouteAttrs(0).GetStart().GetAltitude(), ());
  TEST(std::ranges::find(altitudes, 0) != altitudes.end(), ());
  TEST_EQUAL(altitudes.back(), geometry::kInvalidAltitude, ());
  TEST_EQUAL(partial.GetSubrouteAttrs(0).GetFinish().GetAltitude(), geometry::kInvalidAltitude, ());
  TEST_EQUAL(partial.GetPoly().GetPoints(), complete.GetPoly().GetPoints(), ());
  TEST_ALMOST_EQUAL_ABS(partial.GetTotalTimeSec(), complete.GetTotalTimeSec(), 1e-8, ());
}

UNIT_TEST(Routing_UsesAltitudeFromTheSelectedSnap)
{
  class RoadAltitudes : public AltitudeGetter
  {
  public:
    explicit RoadAltitudes(bool omitSideRoad) : m_omitSideRoad(omitSideRoad) {}

    geometry::Altitude GetAltitude(m2::PointD const & point) override
    {
      if (m_omitSideRoad && mercator::YToLat(point.y) > 2.00005)
        return geometry::kInvalidAltitude;
      return point.x < 1.05 ? 100 : 200;
    }

  private:
    bool const m_omitSideRoad;
  };

  auto const calculate = [](bool omitSideRoad)
  {
    RoadAltitudes altitudes(omitSideRoad);
    RoutingPreferenceFixture fixture("routing_altitude_snap.osm", &altitudes);
    auto router = fixture.Router(VehicleType::Bicycle, true /* loadAltitudes */);
    RoutesResult result;
    Checkpoints const checkpoints(mercator::FromLatLon(2, 1.01), mercator::FromLatLon(2, 1.09));
    TEST_EQUAL(router->CalculateRoute(checkpoints, {}, false, false, {}, result), RouterResultCode::NoError, ());
    return Route(result.GetActive());
  };

  auto const complete = calculate(false /* omitSideRoad */);
  auto const partial = calculate(true /* omitSideRoad */);
  TEST(partial.HaveAltitudes(), ());
  geometry::Altitudes expected, actual;
  complete.GetAltitudes(expected);
  partial.GetAltitudes(actual);
  TEST_EQUAL(actual, expected, ());
  TEST_EQUAL(actual.front(), 100, ());
  TEST_EQUAL(actual.back(), 200, ());
  TEST_EQUAL(partial.GetPoly().GetPoints(), complete.GetPoly().GetPoints(), ());
  TEST_ALMOST_EQUAL_ABS(partial.GetTotalTimeSec(), complete.GetTotalTimeSec(), 1e-8, ());
}

UNIT_CLASS_TEST(SurfaceRoutingFixture, WalkingAndCyclingAvoidOnlyMappedUnpavedSurfaces)
{
  std::pair<char const *, bool> const cases[] = {{"Paved track", false},          {"Unknown track", false},
                                                 {"Generic road", false},         {"Paved road", false},
                                                 {"Unpaved cycleway", true},      {"Bad unpaved cycleway", true},
                                                 {"Unpaved road", true},          {"Smoothness track", true},
                                                 {"Tracktype-only track", false}, {"Trail without surface", false},
                                                 {"Compacted cycleway", true},    {"Rough paved track", false}};
  for (auto const vehicle : {VehicleType::Bicycle, VehicleType::Pedestrian})
  {
    auto router = Router(vehicle);
    auto graph = router->MakeSingleMwmWorldGraph(RoutingOptions(RoutingOptions::Dirty));
    for (auto const & [name, unpaved] : cases)
    {
      auto const segment = NamedSegment(name);
      TEST_EQUAL(graph->GetRoutingOptions(segment).Has(RoutingOptions::Dirty), unpaved, (vehicle, name));
      TEST_EQUAL(graph->IsRoutingOptionsGood(segment), !unpaved, (vehicle, name));
    }
  }
}

UNIT_CLASS_TEST(SurfaceRoutingFixture, CarDirtyMatchesRoadClassesAndSurfaces)
{
  auto router = Router(VehicleType::Car);
  auto graph = router->MakeSingleMwmWorldGraph(RoutingOptions(RoutingOptions::Dirty));
  std::pair<char const *, bool> const cases[] = {
      {"Paved track", true},  {"Unknown track", true},    {"Generic road", true},         {"Paved road", false},
      {"Unpaved road", true}, {"Smoothness track", true}, {"Tracktype-only track", true}, {"Rough paved track", true}};
  for (auto const & [name, dirty] : cases)
  {
    auto const segment = NamedSegment(name);
    TEST_EQUAL(graph->GetRoutingOptions(segment).Has(RoutingOptions::Dirty), dirty, (name));
    TEST_EQUAL(graph->IsRoutingOptionsGood(segment), !dirty, (name));
  }
}

UNIT_CLASS_TEST(SurfaceRoutingFixture, WalkingAndCyclingUnpavedAvoidanceIsReversible)
{
  for (auto const vehicle : {VehicleType::Bicycle, VehicleType::Pedestrian})
  {
    auto router = Router(vehicle);
    for (bool const avoid : {false, true, false})
    {
      RoutingOptions::SaveToSettings(vehicle, RoutingOptions(avoid ? RoutingOptions::Dirty : 0));
      RoutesResult result;
      TEST_EQUAL(Calculate(*router, result, {}, true, true), RouterResultCode::NoError, (vehicle, avoid));
      if (avoid)
        for (auto const & route : result.m_routes)
          TEST(!UsesRoadType(route, RoutingOptions::Dirty), (vehicle));
      else
        TEST(UsesRoadType(result.GetActive(), RoutingOptions::Dirty), (vehicle));
    }
  }
}

UNIT_CLASS_TEST(SurfaceRoutingFixture, RequiredUnpavedRoadFailsOnlyForTheProfileAvoidingIt)
{
  auto const vehicles = {VehicleType::Car, VehicleType::Bicycle, VehicleType::Pedestrian};
  for (auto const avoided : vehicles)
  {
    RoutingOptionSetter guard(RoutingOptions::Dirty, avoided);
    for (auto const vehicle : vehicles)
    {
      auto router = Router(vehicle);
      RoutesResult result;
      auto const code = CalculateRequiredRoad(*router, result);
      if (vehicle != avoided)
      {
        TEST_EQUAL(code, RouterResultCode::NoError, (vehicle, avoided));
        TEST(UsesRoadType(result.GetActive(), RoutingOptions::Dirty), (vehicle, avoided));
        continue;
      }
      // Avoidance can fail during endpoint snapping or path search.
      TEST(code == RouterResultCode::StartPointNotFound || code == RouterResultCode::EndPointNotFound ||
               code == RouterResultCode::RouteNotFound,
           (vehicle, code));
      TEST(result.m_routes.empty(), (vehicle));
    }
  }
}

UNIT_CLASS_TEST(SurfaceRoutingFixture, WalkingDoesNotSnapAcrossAvoidedUnpavedPaths)
{
  auto router = Router(VehicleType::Pedestrian);
  auto const calculate = [&](double lon, RoutesResult & result)
  {
    return router->CalculateRoute(Checkpoints(mercator::FromLatLon(4, lon), mercator::FromLatLon(4.009, 1.0003)), {},
                                  false, false, {}, result);
  };

  RoutesResult before;
  TEST_EQUAL(calculate(1, before), RouterResultCode::NoError, ());
  TEST(UsesRoadType(before.GetActive(), RoutingOptions::Dirty), ());
  RoutingOptions::SaveToSettings(VehicleType::Pedestrian, RoutingOptions(RoutingOptions::Dirty));
  // The paved street is only 33 m away, but reaching it requires crossing the gravel loop.
  RoutesResult inside;
  TEST_EQUAL(calculate(1, inside), RouterResultCode::StartPointNotFound, ());
  TEST(inside.m_routes.empty(), ());
  RoutesResult street;
  TEST_EQUAL(calculate(1.0003, street), RouterResultCode::NoError, ());
  TEST(!UsesRoadType(street.GetActive(), RoutingOptions::Dirty), ());
}

UNIT_CLASS_TEST(RoutingPreferenceFixture, FerryAvoidanceIsIndependent)
{
  auto const vehicles = {VehicleType::Car, VehicleType::Bicycle, VehicleType::Pedestrian};
  for (auto const avoided : vehicles)
  {
    RoutingOptionSetter guard(RoutingOptions::Ferry, avoided);
    for (auto const vehicle : vehicles)
    {
      auto router = Router(vehicle);
      RoutesResult result;
      TEST_EQUAL(Calculate(*router, result), RouterResultCode::NoError, (vehicle));
      auto const & route = result.GetActive();
      TEST_EQUAL(UsesRoadType(route, RoutingOptions::Ferry), vehicle != avoided, (vehicle, avoided));
      auto const & preferences = Preferences(route);
      TEST_EQUAL(preferences.m_vehicleType, vehicle, ());
      TEST_EQUAL(preferences.m_avoidances.GetOptions(), vehicle == avoided ? RoutingOptions::Ferry : 0,
                 (vehicle, avoided));
    }
  }
}

UNIT_CLASS_TEST(RoutingPreferenceFixture, ChangedAvoidanceInvalidatesCachedSuffix)
{
  auto router = Router(VehicleType::Car);
  RoutesResult before;
  TEST_EQUAL(Calculate(*router, before, {}, false /* adjust */, true /* alternatives */, true /* intermediate */),
             RouterResultCode::NoError, ());
  TEST_EQUAL(before.m_routes.size(), 2, ());
  router->SwapAltRouteToActive();

  // The submitted options still allow the ferry, so adjustment can reuse the selected alternative.
  RoutingOptions::SaveToSettings(VehicleType::Car, RoutingOptions(RoutingOptions::Ferry));
  RouterDelegate const allowFerry{RoutingOptions{}};
  RoutesResult unchanged;
  TEST_EQUAL(Calculate(*router, unchanged, allowFerry, true, true, true), RouterResultCode::NoError, ());
  TEST_EQUAL(unchanged.m_routes.size(), 1, ());
  TEST(UsesRoadType(unchanged.GetActive(), RoutingOptions::Ferry), ());
  TEST(!Preferences(unchanged.GetActive()).m_avoidances.Has(RoutingOptions::Ferry), ());

  // Applying the saved settings must discard the cached ferry leg and keep the selected strategy.
  RoutesResult after;
  TEST_EQUAL(Calculate(*router, after, {}, true, true, true), RouterResultCode::NoError, ());
  TEST_EQUAL(after.m_routes.size(), 2, ());
  TEST_EQUAL(Preferences(after.GetActive()).m_strategy, RoadRoutingStrategy::DistanceBiased, ());
  for (auto const & route : after.m_routes)
    TEST(!UsesRoadType(route, RoutingOptions::Ferry), ());
}

UNIT_CLASS_TEST(RoutingPreferenceFixture, ChangedMaxSpeedConstraintInvalidatesCachedSuffix)
{
  MaxSpeedConstraintSetter guard(0.0);
  auto router = Router(VehicleType::Car);

  RoutesResult before;
  TEST_EQUAL(Calculate(*router, before, {}, false, true, true), RouterResultCode::NoError, ());
  TEST(UsesRoadType(before.GetActive(), RoutingOptions::Ferry), ());

  RoutesResult unchanged;
  TEST_EQUAL(Calculate(*router, unchanged, {}, true, false, true), RouterResultCode::NoError, ());
  TEST(UsesRoadType(unchanged.GetActive(), RoutingOptions::Ferry), ());

  RoutingOptions::SaveMaxSpeedToSettings(50.0);
  RoutesResult after;
  TEST_EQUAL(Calculate(*router, after, {}, true, true, true), RouterResultCode::NoError, ());
}

UNIT_CLASS_TEST(RoutingPreferenceFixture, RecreatedGraphsUseTheRequestSnapshot)
{
  auto router = Router(VehicleType::Car);
  // Change settings after the active graph is built, before routing the alternative.
  m_onFirstCountryLookup = []
  { RoutingOptions::SaveToSettings(VehicleType::Car, RoutingOptions(RoutingOptions::Ferry)); };
  RoutesResult result;
  TEST_EQUAL(Calculate(*router, result, {}, false, true), RouterResultCode::NoError, ());
  TEST(RoutingOptions::LoadFromSettings(VehicleType::Car).Has(RoutingOptions::Ferry), ());
  TEST_EQUAL(result.m_routes.size(), 2, ());
  for (auto const & route : result.m_routes)
  {
    TEST(UsesRoadType(route, RoutingOptions::Ferry), ());
    TEST(!Preferences(route).m_avoidances.Has(RoutingOptions::Ferry), ());
  }
}

UNIT_CLASS_TEST(RoutingPreferenceFixture, TransitGateAccessIsIndependentOfWalkingAvoidance)
{
  routing::transit::GraphData data;
  data.DeserializeFromJson(R"({"gates":[
    {"osm_id":"1","entrance":true,"exit":true,"weight":60,"stop_ids":[1],"point":{"x":1.098,"y":1.009}},
    {"osm_id":"2","entrance":true,"exit":true,"weight":60,"stop_ids":[2],"point":{"x":1.0988,"y":1.009}},
    {"osm_id":"3","entrance":true,"exit":true,"weight":60,"stop_ids":[3],"point":{"x":1.2,"y":0.98}}
  ]})",
                           {});
  auto const & gates = data.GetGates();
  TEST_EQUAL(gates.size(), 3, ());
  auto const ways = LoadFID2OsmID("Germany");

  // Without stairs the first gate loses access and the second can only reach the farther road (way 13).
  auto router = Router(VehicleType::Pedestrian);
  RoutingOptions const avoidSteps(RoutingOptions::Steps);
  auto graph = router->MakeSingleMwmWorldGraph(avoidSteps);
  std::vector<Edge> edges;
  TEST(!router->GetBestOutgoingEdges(gates[0].GetPoint(), *graph, edges), ());
  TEST(router->GetBestOutgoingEdges(gates[1].GetPoint(), *graph, edges), ());
  TEST_EQUAL(ways.at(edges.front().GetFeatureId().m_index).GetSerialId(), 13, ());

  // The generator must use the closer footway (way 16) for both gates and leave the isolated gate unsnapped.
  RoutingOptions::SaveToSettings(VehicleType::Pedestrian, avoidSteps);
  storage::CountryInfoGetterForTesting countries({{"Germany", m_bounds}});
  routing::transit::CalculateBestPedestrianSegments(GetMwmPath("Germany"), countries, data);
  for (size_t i = 0; i < 2; ++i)
  {
    auto const & segment = gates[i].GetBestPedestrianSegment();
    TEST(segment.IsValid(), (i));
    TEST_EQUAL(ways.at(segment.GetFeatureId()).GetSerialId(), 16, (i));
  }
  TEST(!gates[2].GetBestPedestrianSegment().IsValid(), ());
}

UNIT_CLASS_TEST(RoutingPreferenceFixture, MapUpdateBeforeAlternativeCancelsCalculation)
{
  auto router = Router(VehicleType::Car);
  RouterDelegate delegate;
  bool updated = false;
  // The 1st lookup starts the active route, the 2nd one the alternative.
  m_onFirstCountryLookup = [&]
  {
    m_onFirstCountryLookup = [&]
    {
      // A map update resets the routing session, which cancels the calculation, and then registers
      // the new version.
      delegate.Cancel();
      platform::LocalCountryFile const file(base::GetDirectory(GetMwmPath("Germany")), platform::CountryFile("Germany"),
                                            1 /* version */);
      // A TEST that fails here would throw into the router, which reports it as Cancelled.
      updated = m_data.RegisterMap(file).second == MwmSet::RegResult::Success;
    };
  };

  RoutesResult cancelled;
  auto const code = Calculate(*router, cancelled, delegate, false /* adjust */, true /* alternatives */);
  TEST(updated, ());
  TEST_EQUAL(code, RouterResultCode::Cancelled, ());

  RoutesResult result;
  TEST_EQUAL(Calculate(*router, result), RouterResultCode::NoError, ());
}

class StepsRoutingFixture : public RoutingPreferenceFixture
{
public:
  StepsRoutingFixture() : RoutingPreferenceFixture("routing_steps.osm") {}
};

UNIT_CLASS_TEST(StepsRoutingFixture, StepsAvoidanceIsIndependent)
{
  auto const vehicles = {VehicleType::Bicycle, VehicleType::Pedestrian};
  for (auto const avoided : vehicles)
  {
    RoutingOptionSetter guard(RoutingOptions::Steps, avoided);
    for (auto const vehicle : vehicles)
    {
      auto router = Router(vehicle);
      RoutesResult result;
      TEST_EQUAL(Calculate(*router, result, {}, false, true), RouterResultCode::NoError, (vehicle));
      TEST_EQUAL(UsesRoadType(result.GetActive(), RoutingOptions::Steps), vehicle != avoided, (vehicle, avoided));
      if (vehicle == avoided)
        for (auto const & route : result.m_routes)
          TEST(!UsesRoadType(route, RoutingOptions::Steps), (vehicle));
    }
  }
}

UNIT_CLASS_TEST(StepsRoutingFixture, SubmittedOptionsOverrideSettingsForTheWholeRequest)
{
  auto const vehicle = VehicleType::Pedestrian;
  auto router = Router(vehicle);
  for (bool const avoid : {false, true, false})
  {
    RoutingOptions::SaveToSettings(vehicle, RoutingOptions(avoid ? 0 : RoutingOptions::Steps));
    RouterDelegate const delegate{RoutingOptions(avoid ? RoutingOptions::Steps : 0)};
    RoutesResult result;
    TEST_EQUAL(Calculate(*router, result, delegate, true, true), RouterResultCode::NoError, (avoid));
    auto const & route = result.GetActive();
    TEST_EQUAL(UsesRoadType(route, RoutingOptions::Steps), !avoid, (avoid));
    TEST_EQUAL(Preferences(route).m_avoidances.Has(RoutingOptions::Steps), avoid, ());
  }
}

UNIT_CLASS_TEST(StepsRoutingFixture, RequiredStepsFailTheRoute)
{
  // Small isolated approaches fail endpoint snapping; larger components reach the path search.
  std::pair<double, RouterResultCode> const cases[] = {{2, RouterResultCode::StartPointNotFound},
                                                       {3, RouterResultCode::RouteNotFound}};
  for (auto const vehicle : {VehicleType::Bicycle, VehicleType::Pedestrian})
  {
    for (auto const & [latitude, expected] : cases)
    {
      RoutingOptions::SaveToSettings(vehicle, {});
      auto router = Router(vehicle);
      auto const calculate = [&](RoutesResult & result)
      {
        return router->CalculateRoute(
            Checkpoints(mercator::FromLatLon(latitude, 1.01), mercator::FromLatLon(latitude, 1.09)), {}, false, true,
            {}, result);
      };
      RoutesResult before;
      TEST_EQUAL(calculate(before), RouterResultCode::NoError, (vehicle, latitude));
      TEST(UsesRoadType(before.GetActive(), RoutingOptions::Steps), (vehicle, latitude));
      RoutingOptions::SaveToSettings(vehicle, RoutingOptions(RoutingOptions::Steps));
      RoutesResult after;
      TEST_EQUAL(calculate(after), expected, (vehicle, latitude));
      TEST(after.m_routes.empty(), (vehicle, latitude));
    }
  }
}

class TrailDifficultyFixture : public RoutingPreferenceFixture
{
public:
  TrailDifficultyFixture() : RoutingPreferenceFixture("routing_trail_difficulty.osm") {}
};

UNIT_CLASS_TEST(TrailDifficultyFixture, WalkingRouteRetainsTrailGrades)
{
  auto router = Router(VehicleType::Pedestrian);
  RoutesResult result;
  TEST_EQUAL(Calculate(*router, result), RouterResultCode::NoError, ());
  auto const & route = result.GetActive();
  // The direct route uses both graded trails even though each has an ordinary detour.
  TEST(UsesRoadType(route, RoutingOptions::DifficultTrail), ());
  TEST(UsesRoadType(route, RoutingOptions::ExpertTrail), ());

  bool unpavedDifficultTrail = false;
  for (auto const & segment : route.GetRouteSegments())
  {
    auto const types = segment.GetRoadTypes();
    if (!types.Has(RoutingOptions::DifficultTrail))
      continue;
    TEST(!types.Has(RoutingOptions::ExpertTrail), ());
    unpavedDifficultTrail |= types.Has(RoutingOptions::Dirty);
  }
  // Trail classification preserves the separately mapped gravel surface.
  TEST(unpavedDifficultTrail, ());
}

UNIT_CLASS_TEST(TrailDifficultyFixture, WalkingCanAvoidBothTrailGrades)
{
  auto router = Router(VehicleType::Pedestrian);
  // The expert trail ends 16 m from the start, inside the initial snapping radius. With avoidance on,
  // the route should start on an ordinary path and take the detour around each grade.
  Checkpoints const checkpoints(mercator::FromLatLon(0.9999, 1.1401), mercator::FromLatLon(1, 1.01));
  for (bool const avoid : {false, true, false})
  {
    RoutingOptions::SaveToSettings(VehicleType::Pedestrian, RoutingOptions(avoid ? RoutingOptions::DifficultTrail : 0));
    RoutesResult result;
    TEST_EQUAL(router->CalculateRoute(checkpoints, {}, true, true, {}, result), RouterResultCode::NoError, (avoid));
    for (auto const grade : {RoutingOptions::DifficultTrail, RoutingOptions::ExpertTrail})
    {
      if (avoid)
        for (auto const & variant : result.m_routes)
          TEST(!UsesRoadType(variant, grade), (grade));
      else
        TEST(UsesRoadType(result.GetActive(), grade), (grade));
    }
  }
}

UNIT_CLASS_TEST(TrailDifficultyFixture, WalkingStartOnAvoidedTrailKeepsPartialSegment)
{
  RoutingOptions::SaveToSettings(VehicleType::Pedestrian, RoutingOptions(RoutingOptions::DifficultTrail));
  auto router = Router(VehicleType::Pedestrian);
  struct Trail
  {
    RoutingOptions::Road grade;
    double midpointLon;
    double exitLon;
  };
  // Walk from the middle of each graded way to its junction with an ordinary path.
  Trail const trails[] = {{RoutingOptions::DifficultTrail, 1.11, 1.10}, {RoutingOptions::ExpertTrail, 1.13, 1.14}};
  for (auto const & [grade, midpointLon, exitLon] : trails)
  {
    auto const onTrail = mercator::FromLatLon(1, midpointLon);
    auto const onPath = mercator::FromLatLon(1, exitLon);
    // Try the trail itself and points 39 m and 41 m away, on either side of the initial search radius.
    for (double const latitude : {1.0, 0.99965, 0.99963})
    {
      auto const start = mercator::FromLatLon(latitude, midpointLon);
      RoutesResult result;
      TEST_EQUAL(router->CalculateRoute(Checkpoints(start, onPath), {}, false, false, {}, result),
                 RouterResultCode::NoError, (grade, latitude));
      auto const & segments = result.GetActive().GetRouteSegments();
      auto const trail =
          std::ranges::find_if(segments, [grade](auto const & s) { return s.GetRoadTypes().Has(grade); });
      TEST(trail != segments.end(), (grade, latitude));
      double const approachM = trail == segments.begin() ? 0.0 : std::prev(trail)->GetDistFromBeginningMeters();
      TEST_ALMOST_EQUAL_ABS(approachM, mercator::DistanceOnEarth(start, onTrail), 0.5, (grade, latitude));
    }
  }
}

UNIT_CLASS_TEST(TrailDifficultyFixture, RequiredExpertTrailFailsWithAvoidanceOn)
{
  auto router = Router(VehicleType::Pedestrian);
  auto const calculate = [&](RoutesResult & result)
  {
    return router->CalculateRoute(Checkpoints(mercator::FromLatLon(2, 1.01), mercator::FromLatLon(2, 1.09)), {}, false,
                                  true, {}, result);
  };
  RoutesResult before;
  TEST_EQUAL(calculate(before), RouterResultCode::NoError, ());
  TEST(UsesRoadType(before.GetActive(), RoutingOptions::ExpertTrail), ());

  RoutingOptions::SaveToSettings(VehicleType::Pedestrian, RoutingOptions(RoutingOptions::DifficultTrail));
  RoutesResult after;
  // A required expert trail currently produces a generic endpoint error.
  TEST_EQUAL(calculate(after), RouterResultCode::StartPointNotFound, ());
  TEST(after.m_routes.empty(), ());
}

class MaxSpeedRoutingFixture : public RoutingPreferenceFixture
{
public:
  MaxSpeedRoutingFixture() : RoutingPreferenceFixture("routing_maxspeed.osm")
  {
    ForEachFeature("Germany", [this](auto const & feature)
    { m_features.emplace(feature->GetDefaultName(), feature->GetID().m_index); });
  }

  bool UsesFeature(RouteBase const & route, std::string const & name) const
  {
    uint32_t const fid = m_features.at(name);
    for (auto const & segment : route.GetRouteSegments())
      if (segment.GetSegment().GetFeatureId() == fid)
        return true;
    return false;
  }

private:
  std::map<std::string, uint32_t> m_features;
};

UNIT_CLASS_TEST(MaxSpeedRoutingFixture, MaxSpeedSteersOntoPostedSpeedLimitDetours)
{
  MaxSpeedConstraintSetter guard(0.0);
  auto router = Router(VehicleType::Car);
  Checkpoints const checkpoints(mercator::FromLatLon(1, 1.01), mercator::FromLatLon(1, 1.49));

  // Unconstrained: takes the direct 100 km/h primary road.
  RoutesResult normal;
  TEST_EQUAL(router->CalculateRoute(checkpoints, {}, false, false, {}, normal), RouterResultCode::NoError, ());
  TEST(UsesFeature(normal.GetActive(), "FastPrimary100"), ());

  // Capped at 70 km/h: avoids 100 km/h primary and takes 60 km/h secondary.
  RoutingOptions::SaveMaxSpeedToSettings(70.0);
  RoutesResult cap70;
  TEST_EQUAL(router->CalculateRoute(checkpoints, {}, false, false, {}, cap70), RouterResultCode::NoError, ());
  TEST(!UsesFeature(cap70.GetActive(), "FastPrimary100"), ());
  TEST(UsesFeature(cap70.GetActive(), "MediumSecondary60"), ());

  // Capped at 55 km/h: posted maxspeed=60 on secondary (even though post-factor weight speed is
  // 60 * 0.85 = 51 km/h) must still be penalized, steering onto the 40 km/h tertiary detour.
  RoutingOptions::SaveMaxSpeedToSettings(55.0);
  RoutesResult cap55;
  TEST_EQUAL(router->CalculateRoute(checkpoints, {}, false, false, {}, cap55), RouterResultCode::NoError, ());
  TEST(!UsesFeature(cap55.GetActive(), "FastPrimary100"), ());
  TEST(!UsesFeature(cap55.GetActive(), "MediumSecondary60"), ());
  TEST(UsesFeature(cap55.GetActive(), "SlowTertiary40"), ());
}

UNIT_CLASS_TEST(MaxSpeedRoutingFixture, MaxSpeedSoleConnectorRemainsRoutableWithAccurateETA)
{
  MaxSpeedConstraintSetter guard(0.0);
  auto router = Router(VehicleType::Car);
  Checkpoints const checkpoints(mercator::FromLatLon(2, 1.01), mercator::FromLatLon(2, 1.09));

  RoutesResult normal;
  TEST_EQUAL(router->CalculateRoute(checkpoints, {}, false, false, {}, normal), RouterResultCode::NoError, ());
  TEST(UsesFeature(normal.GetActive(), "SoleMotorway110"), ());

  // Even when capped at 50 km/h, the unavoidable 110 km/h sole connector still routes and keeps ETA accurate.
  RoutingOptions::SaveMaxSpeedToSettings(50.0);
  RoutesResult capped;
  TEST_EQUAL(router->CalculateRoute(checkpoints, {}, false, false, {}, capped), RouterResultCode::NoError, ());
  TEST(UsesFeature(capped.GetActive(), "SoleMotorway110"), ());
  TEST_ALMOST_EQUAL_ABS(capped.GetActive().GetTotalTimeSec(), normal.GetActive().GetTotalTimeSec(), 1.0, ());
}
}  // namespace routing_preference_tests
