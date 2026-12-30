#include "testing/testing.hpp"

#include "generator/cross_mwm_osm_ways_collector.hpp"
#include "generator/generator_tests_support/test_generator.hpp"

#include "routing/base/astar_progress.hpp"
#include "routing/index_router.hpp"
#include "routing/route.hpp"
#include "routing/router_delegate.hpp"
#include "routing/routing_options.hpp"

#include "routing_common/num_mwm_id.hpp"

#include "traffic/traffic_cache.hpp"

#include "indexer/data_source.hpp"

#include "platform/local_country_file.hpp"
#include "platform/platform.hpp"

#include "geometry/latlon.hpp"
#include "geometry/mercator.hpp"
#include "geometry/tree4d.hpp"

#include "base/file_name_utils.hpp"

#include "defines.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace cross_mwm_routing_tests
{
using namespace routing;

/// Three maps in a row (West, Middle, East), so a car route from West to East is built in the LeapsOnly mode.
/// FarEast is the 4th one for the tests which need it.
class CrossMwmMaps : public generator::tests_support::TestRawGenerator
{
  FrozenDataSource m_dataSource;
  traffic::TrafficCache m_traffic;
  std::shared_ptr<NumMwmIds> m_ids = std::make_shared<NumMwmIds>();
  std::shared_ptr<m4::Tree<NumMwmId>> m_tree = std::make_shared<m4::Tree<NumMwmId>>();
  std::map<std::string, m2::RectD> m_rects;

  void AddCountry(std::string const & name, double minLon, double maxLon)
  {
    platform::CountryFile const file(name);
    m_ids->RegisterFile(file);
    m_rects[name] = {mercator::FromLatLon(0, minLon), mercator::FromLatLon(2, maxLon)};
    m_tree->Add(m_ids->GetId(file), m_rects[name]);
  }

public:
  using Tags = std::map<std::string, std::string>;
  struct Way
  {
    uint64_t m_id;
    std::vector<ms::LatLon> m_points;
    Tags m_tags = {{"highway", "primary"}};
  };

  /// A segment of a way, which crosses the border.
  struct Crossing
  {
    /// The crossing segment is the 2nd one of the way by default.
    Crossing(bool forwardIsEnter, uint32_t segmentIdx = 1) : m_segmentIdx(segmentIdx), m_forwardIsEnter(forwardIsEnter)
    {}

    uint32_t m_segmentIdx;
    /// True if the forward direction of the segment enters the map.
    bool m_forwardIsEnter;
  };
  /// Way id -> its crossings.
  using Crossings = std::map<uint64_t, std::vector<Crossing>>;

  /// Called when the router looks for the neighbors of a map.
  std::function<void()> m_onNeighborsLookup;
  m2::PointD m_startDirection = m2::PointD::Zero();
  bool m_needAlternatives = false;

  CrossMwmMaps()
  {
    AddCountry("West", 0, 2);
    AddCountry("Middle", 2, 4);
    AddCountry("East", 4, 6);
    AddCountry("FarEast", 6, 8);
    // A neighbor of all the maps, which is not downloaded.
    AddCountry("Absent", 0, 6);
  }

  void BuildMap(std::string const & name, std::vector<Way> const & ways, Crossings const & crossings)
  {
    auto const & info = GetGenInfo();

    std::string const osmPath = base::JoinPath(info.m_cacheDir, name + ".osm");
    {
      std::ofstream osm(osmPath);
      osm << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<osm version=\"0.6\">\n";
      std::map<ms::LatLon, size_t> nodes;
      for (auto const & way : ways)
        for (auto const & pt : way.m_points)
          if (auto const [it, inserted] = nodes.emplace(pt, nodes.size() + 1); inserted)
            osm << "<node id=\"" << it->second << "\" lat=\"" << pt.m_lat << "\" lon=\"" << pt.m_lon << "\"/>\n";
      for (auto const & way : ways)
      {
        osm << "<way id=\"" << way.m_id << "\">";
        for (auto const & pt : way.m_points)
          osm << "<nd ref=\"" << nodes.at(pt) << "\"/>";
        for (auto const & [key, value] : way.m_tags)
          osm << "<tag k=\"" << key << "\" v=\"" << value << "\"/>";
        osm << "</way>\n";
      }
      osm << "</osm>\n";
    }

    BuildFB(osmPath, name);
    BuildFeatures(name);
    BuildRouting(name, name);

    std::string const crossingsDir = base::JoinPath(info.m_intermediateDir, CROSS_MWM_OSM_WAYS_DIR);
    CHECK(Platform::MkDirChecked(crossingsDir), ());
    {
      std::ofstream file(base::JoinPath(crossingsDir, name));
      for (auto const & [id, wayCrossings] : crossings)
      {
        generator::CrossMwmOsmWaysCollector::CrossMwmInfo info(id);
        for (auto const & c : wayCrossings)
          info.m_crossMwmSegments.emplace_back(c.m_segmentIdx, c.m_forwardIsEnter);
        generator::CrossMwmOsmWaysCollector::CrossMwmInfo::Dump(info, file);
      }
    }
    BuildCrossMwm(name, name);

    auto const res = m_dataSource.RegisterMap(platform::LocalCountryFile::MakeTemporary(GetMwmPath(name)));
    CHECK_EQUAL(res.second, MwmSet::RegResult::Success, (name));
  }

  RouterResultCode Calculate(Checkpoints const & checkpoints, RouterDelegate const & delegate, RoutesResult & result)
  {
    // Maps of one country: no penalty for crossing the borders.
    auto const parentCountry = [](std::string const & name) -> std::string
    {
      if (name == COUNTRIES_ROOT)
        return {};
      return name == "Country" ? COUNTRIES_ROOT : "Country";
    };

    IndexRouter router(VehicleType::Car, false /* loadAltitudes */, parentCountry,
                       [this](m2::PointD const & pt)
    {
      for (auto const * name : {"West", "Middle", "East", "FarEast"})
        if (m_rects.at(name).IsPointInside(pt))
          return std::string(name);
      return std::string();
    }, [this](std::string const & name)
    {
      if (m_onNeighborsLookup)
        m_onNeighborsLookup();
      return m_rects.at(name);
    }, m_ids, m_tree, m_traffic, m_dataSource);

    return router.CalculateRoute(checkpoints, m_startDirection, false /* adjustToPrevRoute */, m_needAlternatives,
                                 delegate, result);
  }

  RouterResultCode Calculate(ms::LatLon const & start, ms::LatLon const & finish, RouterDelegate const & delegate,
                             double expectedDistanceM)
  {
    RoutesResult result;
    auto const code =
        Calculate(Checkpoints(mercator::FromLatLon(start), mercator::FromLatLon(finish)), delegate, result);
    if (code == RouterResultCode::NoError)
    {
      auto const & route = result.GetActive().GetRouteSegments();
      TEST_ALMOST_EQUAL_ABS(route.back().GetDistFromBeginningMeters(), expectedDistanceM, 2000.0, ());
      TEST_ALMOST_EQUAL_ABS(route.front().GetJunction().GetPoint(), mercator::FromLatLon(start),
                            mercator::kPointEqualityEps, ());
    }
    return code;
  }
};

///       West      |       Middle        |     East
///  S -----------  1 --+---------------- E ---------- F
///            ---  2 --+                 |
///            ---  3 --+                 |
///                ...
///
/// Only one border road is connected with the start inside West. The leaps from the start to the other ones are
/// calculated in the Joints mode, i.e. through the neighbor maps.
class CrossMwmFixture : public CrossMwmMaps
{
  static double GetLat(uint64_t borderRoad) { return 1 - 0.01 * (borderRoad - 1); }

  double m_startLat;

public:
  struct Params
  {
    uint64_t m_borderRoadsCount = 2;
    /// The border road, connected with the start.
    uint64_t m_startRoad = 1;
    Tags m_borderTags = {{"highway", "primary"}};
  };

  CrossMwmFixture() : CrossMwmFixture(Params{}) {}
  explicit CrossMwmFixture(Params const & params) : m_startLat(GetLat(params.m_startRoad))
  {
    // The border roads are in both maps, the others are in one map only.
    std::vector<Way> west, middle;
    Crossings westCrossings, middleCrossings;
    Way connector{100, {{1, 3.8}}};
    for (uint64_t id = 1; id <= params.m_borderRoadsCount; ++id)
    {
      double const lat = GetLat(id);
      Way const border{id, {{lat, 1.8}, {lat, 1.9}, {lat, 2.1}, {lat, 2.2}}, params.m_borderTags};
      west.push_back(border);
      middle.push_back(border);
      westCrossings[id] = {false};
      middleCrossings[id] = {true};
      connector.m_points.push_back(border.m_points.back());
    }

    uint64_t constexpr kEastBorderId = 101;
    Way const eastBorder{kEastBorderId, {{1, 3.8}, {1, 3.9}, {1, 4.1}, {1, 4.2}}, params.m_borderTags};

    west.push_back({102, {{m_startLat, 0.5}, {m_startLat, 1.8}}});
    middle.insert(middle.end(), {connector, eastBorder});
    middleCrossings[kEastBorderId] = {false};

    BuildMap("West", west, westCrossings);
    BuildMap("Middle", middle, middleCrossings);
    BuildMap("East", {eastBorder, {103, {{1, 4.2}, {1, 5.5}}}}, {{kEastBorderId, {true}}});
  }

  RouterResultCode Calculate(RouterDelegate const & delegate)
  {
    // The straight way from the start to the finish and the connector of the border roads.
    return CrossMwmMaps::Calculate({m_startLat, 0.6}, {1, 5.4}, delegate, 534'000.0 + (1 - m_startLat) * 111'000.0);
  }
};

// A cancelled calculation throws when it takes a new map handle, see MwmDataSource. The exception must be safe
// for every stage of the calculation: ~AStarProgress() checks that all the stages dropped their sub-progresses.
UNIT_CLASS_TEST(CrossMwmFixture, CancelOnNeighborsLookup)
{
  RoutingOptions const options;

  size_t lookups = 0;
  m_onNeighborsLookup = [&lookups] { ++lookups; };
  TEST_EQUAL(Calculate(RouterDelegate(options)), RouterResultCode::NoError, ());

  TEST_GREATER(lookups, 0, ());

  for (size_t i = 1; i <= lookups; ++i)
  {
    RouterDelegate delegate(options);
    size_t count = 0;
    m_onNeighborsLookup = [&]
    {
      if (++count == i)
        delegate.Cancel();
    };

    TEST_EQUAL(Calculate(delegate), RouterResultCode::Cancelled, (i, lookups));
  }
}

// The car model accepts these roads, but they have no highway category.
UNIT_TEST(CrossMwm_BorderRoadsWithoutCategory)
{
  CrossMwmFixture fixture({.m_borderTags = {{"highway", "path"}, {"motorcar", "yes"}}});
  TEST_EQUAL(fixture.Calculate(RouterDelegate(RoutingOptions())), RouterResultCode::NoError, ());
}

// The leap from the start is estimated by the straight line with a low speed, so the leaps search goes from the start
// to the border road 2 through the roads 1 and 3. The direct road from the start is a better variant of this route.
// The start is off the road: its connector must be in every variant.
UNIT_CLASS_TEST(CrossMwmMaps, LoopAtStart)
{
  Tags const fast = {{"highway", "trunk"}, {"maxspeed", "120"}};
  auto const border = [&fast](uint64_t id, double lat, double lon)
  { return Way{id, {{lat, lon - 0.05}, {lat, lon - 0.02}, {lat, lon + 0.02}, {lat, lon + 0.05}}, fast}; };
  Way const border1 = border(1, 1.8, 2), border2 = border(2, 0.2, 2), border3 = border(3, 1, 2),
            border4 = border(4, 1, 4);

  BuildMap("West",
           {border1,
            border2,
            border3,
            {10, {{1.8, 1.5}, {1.8, 1.95}}, fast},
            {11, {{1.8, 1.95}, {1, 1.7}, {0.2, 1.95}}, fast},
            {12, {{1, 1.95}, {0.2, 1.95}}, fast}},
           {{1, {false}}, {2, {false}}, {3, {false}}});
  BuildMap(
      "Middle",
      {border1, border2, border3, border4, {13, {{1.8, 2.05}, {1, 2.05}}, fast}, {14, {{0.2, 2.05}, {1, 3.95}}, fast}},
      {{1, {true}}, {2, {true}}, {3, {true}}, {4, {false}}});
  BuildMap("East", {border4, {15, {{1, 4.05}, {1, 5.5}}, fast}}, {{4, {true}}});

  TEST_EQUAL(Calculate({1.802, 1.9}, {1, 5.4}, RouterDelegate(RoutingOptions()), 594'000.0), RouterResultCode::NoError,
             ());
}

std::vector<float> CollectProgress(std::function<RouterResultCode(RouterDelegate const &)> const & calculate)
{
  std::vector<float> progress = {0};
  RouterDelegate delegate{RoutingOptions()};
  delegate.SetProgressCallback([&progress](float percent) { progress.push_back(percent); });
  TEST_EQUAL(calculate(delegate), RouterResultCode::NoError, ());
  return progress;
}

/// The way from West to East and back, so an alternative route can be calculated too. The way back is shorter:
/// the progress of one route doesn't stop at 50%.
Checkpoints GetWayBackCheckpoints()
{
  auto const start = mercator::FromLatLon(1, 0.6), middle = mercator::FromLatLon(1, 5.4);
  return Checkpoints({start, middle, mercator::FromLatLon(1, 0.7)});
}

UNIT_CLASS_TEST(CrossMwmFixture, CancelOnProgress)
{
  auto const checkpoints = GetWayBackCheckpoints();
  m_needAlternatives = true;

  auto const progress = CollectProgress([&](RouterDelegate const & delegate)
  {
    RoutesResult result;
    return CrossMwmMaps::Calculate(checkpoints, delegate, result);
  });

  // The alternative route continues the progress of the active one.
  TEST(std::ranges::is_sorted(progress), (progress));
  TEST(std::ranges::any_of(progress, [](double p) { return AlmostEqualAbs(p, AStarProgress::kMaxPercent / 2, 0.01); }),
       (progress));
  TEST_ALMOST_EQUAL_ABS(double(progress.back()), AStarProgress::kMaxPercent, 0.01, (progress));

  for (size_t i = 1; i < progress.size(); ++i)
  {
    RouterDelegate delegate{RoutingOptions()};
    size_t count = 0;
    delegate.SetProgressCallback([&](float)
    {
      if (++count == i)
        delegate.Cancel();
    });

    RoutesResult result;
    auto const code = CrossMwmMaps::Calculate(checkpoints, delegate, result);
    TEST_EQUAL(code, RouterResultCode::Cancelled, (i, progress));
  }
}

// The way to the first checkpoint is passed, so it's not counted in the progress.
UNIT_CLASS_TEST(CrossMwmFixture, ProgressOfRebuild)
{
  auto checkpoints = GetWayBackCheckpoints();
  checkpoints.PassNextPoint();

  auto const progress = CollectProgress([&](RouterDelegate const & delegate)
  {
    RoutesResult result;
    return CrossMwmMaps::Calculate(checkpoints, delegate, result);
  });
  TEST_ALMOST_EQUAL_ABS(double(progress.back()), AStarProgress::kMaxPercent, 0.01, (progress));
}

// The first two candidates are rejected: the start is connected with the last border road only.
UNIT_TEST(CrossMwm_OnlyLastBorderRoadIsReachable)
{
  uint64_t constexpr kRoadsCount = 5;
  CrossMwmFixture fixture({.m_borderRoadsCount = kRoadsCount,
                           .m_startRoad = kRoadsCount,
                           .m_borderTags = {{"highway", "primary"}, {"oneway", "yes"}}});
  TEST_EQUAL(fixture.Calculate(RouterDelegate(RoutingOptions())), RouterResultCode::NoError, ());
}

// The one-way road leaves the map twice, and the start is connected with the last crossing only.
UNIT_CLASS_TEST(CrossMwmMaps, OnlyLastCrossingOfRoadIsReachable)
{
  Way const border1{
      1,
      {{1, 1.8}, {1, 1.9}, {1, 2.1}, {0.9, 2.1}, {0.85, 2.1}, {0.85, 1.9}, {0.8, 1.9}, {0.8, 2.1}, {0.8, 2.2}},
      {{"highway", "primary"}, {"oneway", "yes"}}};
  Way const border2{2, {{1, 3.8}, {1, 3.9}, {1, 4.1}, {1, 4.2}}};

  BuildMap("West", {border1, {10, {{1, 0.5}, {1, 1.7}, {0.8, 1.9}}}}, {{1, {{false, 1}, {true, 4}, {false, 6}}}});
  BuildMap("Middle", {border1, border2, {11, {{1, 2.1}, {1, 3.8}}}, {12, {{0.8, 2.2}, {1, 3.8}}}},
           {{1, {{true, 1}, {false, 4}, {true, 6}}}, {2, {false}}});
  BuildMap("East", {border2, {13, {{1, 4.2}, {1, 5.5}}}}, {{2, {true}}});

  TEST_EQUAL(Calculate({1, 0.6}, {1, 5.4}, RouterDelegate(RoutingOptions()), 545'000.0), RouterResultCode::NoError, ());
}

// The same for the finish: the one-way road enters its map twice, and only the first crossing is connected with it.
UNIT_CLASS_TEST(CrossMwmMaps, OnlyFirstCrossingOfRoadReachesFinish)
{
  Way const border1{
      1,
      {{0.8, 2.2}, {0.8, 2.1}, {0.8, 1.9}, {0.85, 1.9}, {0.85, 2.1}, {0.9, 2.1}, {1, 2.1}, {1, 1.9}, {1, 1.8}},
      {{"highway", "primary"}, {"oneway", "yes"}}};
  Way const border2{2, {{1, 3.8}, {1, 3.9}, {1, 4.1}, {1, 4.2}}};

  BuildMap("West", {border1, {10, {{1, 0.5}, {1, 1.7}, {0.8, 1.9}}}}, {{1, {{true, 1}, {false, 3}, {true, 6}}}});
  BuildMap("Middle", {border1, border2, {11, {{1, 2.1}, {1, 3.8}}}, {12, {{0.8, 2.2}, {1, 3.8}}}},
           {{1, {{false, 1}, {true, 3}, {false, 6}}}, {2, {false}}});
  BuildMap("East", {border2, {13, {{1, 4.2}, {1, 5.5}}}}, {{2, {true}}});

  TEST_EQUAL(Calculate({1, 5.4}, {1, 0.6}, RouterDelegate(RoutingOptions()), 545'000.0), RouterResultCode::NoError, ());
}

// The exit from West is the 2nd segment of the road, and the enter to Middle is the 3rd one, because the borders are
// not precise. Both segments are in the route. See CrossMwmConnector::GetTransition().
UNIT_CLASS_TEST(CrossMwmMaps, AdjacentBorderSegments)
{
  Way const border1{1, {{1, 1.8}, {1, 1.9}, {1.1, 2}, {1, 2.1}, {1, 2.2}}};
  Way const border2{2, {{1, 3.8}, {1, 3.9}, {1, 4.1}, {1, 4.2}}};

  BuildMap("West", {border1, {10, {{1, 0.5}, {1, 1.8}}}}, {{1, {{false, 1}}}});
  BuildMap("Middle", {border1, border2, {11, {{1, 2.2}, {1, 3.8}}}}, {{1, {{true, 2}}}, {2, {false}}});
  BuildMap("East", {border2, {12, {{1, 4.2}, {1, 5.5}}}}, {{2, {true}}});

  TEST_EQUAL(Calculate({1, 0.6}, {1, 5.4}, RouterDelegate(RoutingOptions()), 543'000.0), RouterResultCode::NoError, ());
}

// The reverse trip, where the borders overlap: the exit from Middle is the 2nd segment of the road, and the enter to
// West is the 3rd one, which is passed before it. The leg in West repeats both segments.
UNIT_CLASS_TEST(CrossMwmMaps, OverlappedBorderSegments)
{
  Way const border1{1, {{1, 1.8}, {1, 1.9}, {1.1, 2}, {1, 2.1}, {1, 2.2}}};
  Way const border2{2, {{1, 3.8}, {1, 3.9}, {1, 4.1}, {1, 4.2}}};

  BuildMap("West", {border1, {10, {{1, 0.5}, {1, 1.8}}}}, {{1, {{false, 2}}}});
  BuildMap("Middle", {border1, border2, {11, {{1, 2.2}, {1, 3.8}}}}, {{1, {{true, 1}}}, {2, {false}}});
  BuildMap("East", {border2, {12, {{1, 4.2}, {1, 5.5}}}}, {{2, {true}}});

  TEST_EQUAL(Calculate({1, 5.4}, {1, 0.6}, RouterDelegate(RoutingOptions()), 543'000.0), RouterResultCode::NoError, ());
}

// The same borders, but the route turns away from the border road between these two segments: only the enter is on
// the way of the leg in West.
UNIT_CLASS_TEST(CrossMwmMaps, TurnInOverlappedBorderSegments)
{
  Way const border1{1, {{1, 1.8}, {1, 1.9}, {1.1, 2}, {1, 2.1}, {1, 2.2}}};
  Way const border2{2, {{1, 3.8}, {1, 3.9}, {1, 4.1}, {1, 4.2}}};

  BuildMap("West", {border1, {10, {{1, 0.5}, {1, 1.5}, {1.1, 2}}}}, {{1, {{false, 2}}}});
  BuildMap("Middle", {border1, border2, {11, {{1, 2.2}, {1, 3.8}}}}, {{1, {{true, 1}}}, {2, {false}}});
  BuildMap("East", {border2, {12, {{1, 4.2}, {1, 5.5}}}}, {{2, {true}}});

  TEST_EQUAL(Calculate({1, 5.4}, {1, 0.6}, RouterDelegate(RoutingOptions()), 540'000.0), RouterResultCode::NoError, ());
}

// Three one-way roads from West to FarEast, which are connected in the end maps only. The two better ones have toll
// parts. The start and the finish are connected with all of them, and the leaps search doesn't know about these parts.
void TestAvoidTollInMiddle(CrossMwmMaps & maps, std::string const & freeHighway)
{
  using Way = CrossMwmMaps::Way;
  auto const border = [](uint64_t id, double lat, double lon, std::string const & highway = "primary")
  {
    return Way{id,
               {{lat, lon - 0.2}, {lat, lon - 0.1}, {lat, lon + 0.1}, {lat, lon + 0.2}},
               {{"highway", highway}, {"oneway", "yes"}}};
  };
  auto const inner = [](uint64_t id, double lat, double lon, bool isToll = false)
  {
    Way way{id, {{lat, lon - 0.8}, {lat, lon + 0.8}}};
    if (isToll)
      way.m_tags["toll"] = "yes";
    return way;
  };

  double constexpr kLat1 = 1, kLat2 = 0.9, kFreeLat = 0.8;
  Way const toll11 = border(1, kLat1, 2), toll12 = border(2, kLat1, 4), toll13 = border(3, kLat1, 6);
  Way const toll21 = border(4, kLat2, 2), toll22 = border(5, kLat2, 4), toll23 = border(6, kLat2, 6);
  Way const free1 = border(7, kFreeLat, 2, freeHighway), free2 = border(8, kFreeLat, 4, freeHighway),
            free3 = border(9, kFreeLat, 6, freeHighway);

  maps.BuildMap("West",
                {toll11,
                 toll21,
                 free1,
                 {20, {{1, 0.5}, {1, 1.7}, {1, 1.8}}},
                 {21, {{1, 1.7}, {0.9, 1.8}}},
                 {22, {{1, 1.7}, {0.8, 1.8}}}},
                {{1, {false}}, {4, {false}}, {7, {false}}});
  maps.BuildMap("Middle",
                {toll11, toll12, toll21, toll22, free1, free2, inner(10, kLat1, 3, true /* isToll */),
                 inner(11, kLat2, 3, true /* isToll */), inner(12, kFreeLat, 3)},
                {{1, {true}}, {2, {false}}, {4, {true}}, {5, {false}}, {7, {true}}, {8, {false}}});
  maps.BuildMap(
      "East",
      {toll12, toll13, toll22, toll23, free2, free3, inner(13, kLat1, 5), inner(14, kLat2, 5), inner(15, kFreeLat, 5)},
      {{2, {true}}, {3, {false}}, {5, {true}}, {6, {false}}, {8, {true}}, {9, {false}}});
  maps.BuildMap("FarEast",
                {toll13,
                 toll23,
                 free3,
                 {23, {{1, 6.2}, {1, 6.3}, {1, 7.5}}},
                 {24, {{0.9, 6.2}, {1, 6.3}}},
                 {25, {{0.8, 6.2}, {1, 6.3}}}},
                {{3, {true}}, {6, {true}}, {9, {true}}});

  ms::LatLon const start(1, 0.6), finish(1, 7.4);
  TEST_EQUAL(maps.Calculate(start, finish, RouterDelegate(RoutingOptions()), 757'000.0), RouterResultCode::NoError, ());

  // The first two candidates are rejected.
  RoutingOptions options;
  options.Add(RoutingOptions::Toll);
  TEST_EQUAL(maps.Calculate(start, finish, RouterDelegate(options), 784'000.0), RouterResultCode::NoError, ());
}

// The free road has another highway category, so it's among the first candidates: 2 per category.
UNIT_CLASS_TEST(CrossMwmMaps, AvoidTollInMiddle)
{
  TestAvoidTollInMiddle(*this, "secondary");
}

// The free road is the 3rd one of its category: it's taken with the next candidates, when the first ones are rejected.
UNIT_CLASS_TEST(CrossMwmMaps, AvoidTollInMiddle_NextCandidates)
{
  TestAvoidTollInMiddle(*this, "primary");
}

// Three one-way roads from West to East. The two better ones by the leaps weights enter East by the same border road,
// and they have long detours from the start, which the leaps search doesn't know about. Their common border road is
// counted once, so the 3rd road is the 2nd border road of its category at the finish: a candidate too, and the best.
UNIT_CLASS_TEST(CrossMwmMaps, CommonBorderRoadIsCountedOnce)
{
  auto const border = [](uint64_t id, double lat, double lon)
  {
    return Way{id,
               {{lat, lon - 0.2}, {lat, lon - 0.1}, {lat, lon + 0.1}, {lat, lon + 0.2}},
               {{"highway", "primary"}, {"oneway", "yes"}}};
  };

  Way const detour1 = border(1, 1, 2), detour2 = border(2, 0.9, 2), direct1 = border(3, 0.8, 2);
  Way const common = border(4, 1, 4), direct2 = border(5, 0.8, 4);

  BuildMap("West",
           {detour1,
            detour2,
            direct1,
            {20, {{1, 0.5}, {1, 1.7}}},
            {21, {{1, 1.7}, {1.5, 1.75}, {1, 1.8}}},
            {22, {{1, 1.7}, {0.4, 1.75}, {0.9, 1.8}}},
            {23, {{1, 1.7}, {0.8, 1.8}}}},
           {{1, {false}}, {2, {false}}, {3, {false}}});
  BuildMap("Middle",
           {detour1,
            detour2,
            direct1,
            common,
            direct2,
            {10, {{1, 2.2}, {1, 3.8}}},
            {11, {{0.9, 2.2}, {1, 3.8}}},
            {12, {{0.8, 2.2}, {0.8, 3.8}}}},
           {{1, {true}}, {2, {true}}, {3, {true}}, {4, {false}}, {5, {false}}});
  BuildMap("East", {common, direct2, {30, {{1, 4.2}, {1, 4.3}, {1, 5.5}}}, {31, {{0.8, 4.2}, {1, 4.3}}}},
           {{4, {true}}, {5, {true}}});

  TEST_EQUAL(Calculate({1, 0.6}, {1, 5.4}, RouterDelegate(RoutingOptions()), 562'000.0), RouterResultCode::NoError, ());
}

// Four one-way roads from West to East, which are connected in the end maps only. All of them have toll parts in
// Middle, so every candidate is rejected there.
UNIT_CLASS_TEST(CrossMwmMaps, AvoidTollInMiddle_NoRoute)
{
  // These roads are long enough to be not dead ends without the toll roads, see IsDeadEnd() in index_router.cpp.
  Way startRoad{100, {}}, finishRoad{101, {}};
  for (int i = 0; i <= 300; ++i)
  {
    startRoad.m_points.push_back({1, 0.5 + 0.004 * i});
    finishRoad.m_points.push_back({1, 4.3 + 0.004 * i});
  }

  std::vector<Way> west{startRoad}, middle, east{finishRoad};
  Crossings westCrossings, middleCrossings, eastCrossings;
  for (uint64_t i = 0; i < 4; ++i)
  {
    double const lat = 1 - 0.1 * i;
    // Two highway categories, otherwise only 2 roads are among the first candidates.
    Tags const tags{{"highway", i < 2 ? "primary" : "secondary"}, {"oneway", "yes"}};
    Way const border1{2 * i + 1, {{lat, 1.8}, {lat, 1.9}, {lat, 2.1}, {lat, 2.2}}, tags};
    Way const border2{2 * i + 2, {{lat, 3.8}, {lat, 3.9}, {lat, 4.1}, {lat, 4.2}}, tags};

    west.insert(west.end(), {border1, {10 + i, {{1, 1.7}, {lat, 1.8}}}});
    westCrossings[border1.m_id] = {false};
    middle.insert(middle.end(),
                  {border1, border2, {20 + i, {{lat, 2.2}, {lat, 3.8}}, {{"highway", "primary"}, {"toll", "yes"}}}});
    middleCrossings[border1.m_id] = {true};
    middleCrossings[border2.m_id] = {false};
    east.insert(east.end(), {border2, {30 + i, {{lat, 4.2}, {1, 4.3}}}});
    eastCrossings[border2.m_id] = {true};
  }
  BuildMap("West", west, westCrossings);
  BuildMap("Middle", middle, middleCrossings);
  BuildMap("East", east, eastCrossings);

  ms::LatLon const start(1, 0.6), finish(1, 5.4);
  TEST_EQUAL(Calculate(start, finish, RouterDelegate(RoutingOptions()), 534'000.0), RouterResultCode::NoError, ());

  RoutingOptions options;
  options.Add(RoutingOptions::Toll);
  TEST_EQUAL(Calculate(start, finish, RouterDelegate(options), 0.0), RouterResultCode::RouteNotFound, ());
}

// The start is on the segment, which crosses the border. This segment is in both maps, but only one of them is taken
// for the start with a direction.
UNIT_CLASS_TEST(CrossMwmFixture, StartOnBorderSegment)
{
  m_startDirection = {-1, 0};
  TEST_EQUAL(CrossMwmMaps::Calculate({1, 4.05}, {1, 0.6}, RouterDelegate(RoutingOptions()), 384'000.0),
             RouterResultCode::NoError, ());
}

// The same start, and the borders overlap like in OverlappedBorderSegments: the exit from East is the 2nd segment of
// the road, and the enter to Middle is the 3rd one. Only a part of the exit is passed from the start, and the leg in
// Middle has the whole one after the enter.
UNIT_CLASS_TEST(CrossMwmMaps, StartOnOverlappedBorderSegment)
{
  Way const border1{1, {{1, 1.8}, {1, 1.9}, {1, 2.1}, {1, 2.2}}};
  Way const border2{2, {{1, 3.8}, {1, 3.95}, {1, 4.05}, {1.1, 4.1}, {1, 4.2}}};

  BuildMap("West", {border1, {10, {{1, 0.5}, {1, 1.8}}}}, {{1, {false}}});
  BuildMap("Middle", {border1, border2, {11, {{1, 2.2}, {1, 3.8}}}}, {{1, {true}}, {2, {{false, 2}}}});
  BuildMap("East", {border2, {12, {{1, 4.2}, {1, 5.5}}}}, {{2, {{true, 1}}}});

  m_startDirection = {-1, 0};
  TEST_EQUAL(Calculate({1, 4.02}, {1, 0.6}, RouterDelegate(RoutingOptions()), 380'000.0), RouterResultCode::NoError,
             ());
}

// The stages of the route build take 15%, 55% and 30% of the progress. The search of the leaps and every leg take
// their whole shares when they are done, also if a leg is short, in the cache or its candidate is rejected. Otherwise
// the progress jumps later.
UNIT_TEST(CrossMwm_Progress)
{
  struct Case
  {
    CrossMwmFixture::Params m_params;
    size_t m_candidatesCount;
  };
  // With 1 or 2 roads, the forward wave of the leaps search is exhausted before the backward one is started.
  // 40 roads are enough for the periodic switch of the waves, and for the progress updates in the calculation of the
  // legs, see JunctionVisitor.
  // In the last case the start can't reach the road 1 of the first candidate.
  std::vector<Case> const cases = {
      {{.m_borderRoadsCount = 1}, 1},
      {{.m_borderRoadsCount = 2}, 2},
      {{.m_borderRoadsCount = 40}, 2},
      {{.m_borderRoadsCount = 40, .m_startRoad = 2, .m_borderTags = {{"highway", "primary"}, {"oneway", "yes"}}}, 2}};

  for (auto const & [params, candidatesCount] : cases)
  {
    CrossMwmFixture fixture(params);
    auto const progress =
        CollectProgress([&fixture](RouterDelegate const & delegate) { return fixture.Calculate(delegate); });

    // The largest step is the search of the leaps or a leg of a candidate: from the start or to the finish.
    // The smaller steps than 0.5 are not reported.
    double const legStep = AStarProgress::kMaxPercent * 0.55 / 2 / candidatesCount;
    double const maxStep = std::max(AStarProgress::kMaxPercent * 0.15, legStep) + 0.5;
    for (size_t i = 1; i < progress.size(); ++i)
      TEST_LESS(progress[i] - progress[i - 1], maxStep, (i, progress));
    TEST_ALMOST_EQUAL_ABS(double(progress.back()), AStarProgress::kMaxPercent, 0.01, (progress));
  }
}

// The route from the isolated road is not found, and it's built again from the other one: the progress starts again
// too.
UNIT_CLASS_TEST(CrossMwmMaps, ProgressOfSnappingVariants)
{
  // The road has enough segments for the snapping, see kDeadEndTestLimit and kIsolatedClusterLimit in the router.
  auto const zigzag = [](uint64_t id, double lat, double lonFrom, double lonTo, int count)
  {
    Way way{id, {}};
    for (int i = 0; i <= count; ++i)
      way.m_points.push_back({lat + 0.00005 * (i % 2), lonFrom + (lonTo - lonFrom) / count * i});
    return way;
  };

  Way const border1{1, {{1, 1.8}, {1, 1.9}, {1, 2.1}, {1, 2.2}}};
  Way const border2{2, {{1, 3.8}, {1, 3.9}, {1, 4.1}, {1, 4.2}}};
  // The isolated road is between the start and the connected one.
  BuildMap("West", {border1, zigzag(10, 1.0001, 0.5, 0.8, 600), {11, {{1, 0.5}, {1, 1.8}}}}, {{1, {false}}});
  BuildMap("Middle", {border1, border2, {12, {{1, 2.2}, {1, 3.8}}}}, {{1, {true}}, {2, {false}}});
  std::vector<Way> east = {border2, {13, {{1, 4.2}, {1, 5.5}}}};
  for (uint64_t i = 0; i < 20; ++i)
    east.push_back(zigzag(20 + i, 1, 5.5 + 0.02 * i, 5.52 + 0.02 * i, 300));
  BuildMap("East", east, {{2, {true}}});

  auto const progress = CollectProgress([this](RouterDelegate const & delegate)
  { return Calculate({1.00025, 0.6}, {1, 5.4}, delegate, 534'000.0); });

  auto const restart = std::ranges::is_sorted_until(progress);
  TEST(restart != progress.end(), (progress));
  TEST_LESS(*restart, AStarProgress::kMaxPercent * (0.15 + 0.55 / 2) + 0.5, (progress));
  TEST(std::is_sorted(restart, progress.end()), (progress));
  TEST_ALMOST_EQUAL_ABS(double(progress.back()), AStarProgress::kMaxPercent, 0.01, (progress));
}
}  // namespace cross_mwm_routing_tests
