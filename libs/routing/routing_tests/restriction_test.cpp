#include "testing/testing.hpp"

#include "generator/generator_tests_support/routing_helpers.hpp"

#include "routing/routing_tests/index_graph_tools.hpp"
#include "routing/routing_tests/world_graph_builder.hpp"

#include "routing/base/astar_algorithm.hpp"
#include "routing/fake_ending.hpp"
#include "routing/geometry.hpp"
#include "routing/index_graph_starter.hpp"
#include "routing/index_graph_starter_joints.hpp"
#include "routing/restriction_loader.hpp"
#include "routing/routing_helpers.hpp"

#include "geometry/point2d.hpp"

#include <algorithm>
#include <list>
#include <memory>
#include <random>
#include <utility>
#include <vector>

namespace restriction_test
{
using namespace routing;
using namespace routing_test;
using namespace std;

using Algorithm = AStarAlgorithm<Segment, SegmentEdge, RouteWeight>;

UNIT_TEST(AreWavesConnectible_LongRestrictionsAndMaps)
{
  classificator::Load();

  NumMwmId constexpr kFirstMwm = 1, kSecondMwm = 2;
  uint32_t constexpr kRoadsCount = 12;

  // The roads [0, 11] go one after another, the waves meet on the road |meeting|.
  auto const isConnectible = [&](RestrictionVec restrictionsInFirstMwm, uint32_t firstRoadInSecondMwm, uint32_t meeting)
  {
    auto estimatorPtr = CreateEstimatorForCar();
    auto const & estimator = *estimatorPtr;
    auto loader = make_unique<TestIndexGraphLoader>(std::move(estimatorPtr));
    for (auto const mwmId : {kFirstMwm, kSecondMwm})
    {
      auto graph = make_unique<IndexGraph>(make_unique<Geometry>(make_unique<TestGeometryLoader>()), estimator);
      graph->SetRestrictions(mwmId == kFirstMwm ? std::move(restrictionsInFirstMwm) : RestrictionVec());
      loader->AddGraph(mwmId, std::move(graph));
    }
    SingleVehicleWorldGraph graph(nullptr /* crossMwmGraph */, std::move(loader), estimator, MwmHierarchyHandler());

    auto const road = [&](uint32_t id)
    { return Segment(id < firstRoadInSecondMwm ? kFirstMwm : kSecondMwm, id, 0 /* segmentIdx */, true /* forward */); };
    astar::SearchTree<Segment, RouteWeight> forward, backward;
    for (uint32_t i = 1; i <= meeting; ++i)
      forward.AddParent(road(i), road(i - 1));
    for (uint32_t i = meeting; i + 1 < kRoadsCount; ++i)
      backward.AddParent(road(i), road(i + 1));
    return graph.AreWavesConnectible(forward, road(meeting), backward);
  };

  for (uint32_t meeting = 1; meeting + 1 < kRoadsCount; ++meeting)
  {
    TEST(isConnectible({}, kRoadsCount, meeting), (meeting));
    TEST(isConnectible({{2, 4, 5}, {5, 4}}, kRoadsCount, meeting), (meeting));
    // The last road of the restriction is not the road of the other map with the same id.
    TEST(isConnectible({{3, 4, 5}}, 5 /* firstRoadInSecondMwm */, meeting), (meeting));
  }

  for (uint32_t last : {4, 7, 10})
  {
    vector<uint32_t> restriction;
    for (uint32_t i = 2; i <= last; ++i)
      restriction.push_back(i);
    // The next roads can be from another map.
    for (uint32_t meeting = 3; meeting < last; ++meeting)
      for (uint32_t const firstRoadInSecondMwm : {kRoadsCount, last + 1})
        TEST(!isConnectible({restriction}, firstRoadInSecondMwm, meeting), (last, meeting, firstRoadInSecondMwm));
  }
}

using JointsStarter = IndexGraphStarterJoints<IndexGraphStarter>;
using JointsAlgorithm = AStarAlgorithm<JointSegment, JointEdge, RouteWeight>;

struct RoadPosition
{
  uint32_t m_featureId;
  uint32_t m_segmentIdx;
  m2::PointD m_point;
};

struct JointsRoute
{
  JointsAlgorithm::Result m_code;
  RouteWeight m_distance;
  // The features one after another.
  vector<uint32_t> m_roads;
};

// The search by joints with |threadsPerWave| threads for each wave, as IndexRouter runs it: each thread has its own
// world graph and its own copies of the starters. 0 is the search in one thread.
template <typename BuildGraph>
JointsRoute FindRouteByJoints(BuildGraph const & buildGraph, RoadPosition const & start, RoadPosition const & finish,
                              size_t threadsPerWave)
{
  auto const graph = buildGraph();
  auto const starter =
      MakeStarter(MakeFakeEnding(start.m_featureId, start.m_segmentIdx, start.m_point, *graph),
                  MakeFakeEnding(finish.m_featureId, finish.m_segmentIdx, finish.m_point, *graph), *graph);
  JointsStarter jointsStarter(*starter, starter->GetStartSegment(), starter->GetFinishSegment());
  JointsAlgorithm::ParamsForTests<AStarLengthChecker> params(
      jointsStarter, jointsStarter.GetStartJoint(), jointsStarter.GetFinishJoint(), AStarLengthChecker(*starter));

  vector<unique_ptr<SingleVehicleWorldGraph>> threadGraphs;
  list<IndexGraphStarter> threadStarters;
  list<JointsStarter> threadJointsStarters;
  if (threadsPerWave != 0)
    params.m_forwardGraphs = {&jointsStarter};
  for (size_t i = 1; i < 2 * threadsPerWave; ++i)
  {
    threadGraphs.push_back(buildGraph());
    auto & threadStarter =
        threadJointsStarters.emplace_back(jointsStarter, threadStarters.emplace_back(*starter, *threadGraphs.back()));
    (i <= threadsPerWave ? params.m_backwardGraphs : params.m_forwardGraphs).push_back(&threadStarter);
  }

  RoutingResult<JointSegment, RouteWeight> result;
  JointsRoute route;
  route.m_code = JointsAlgorithm().FindPathBidirectional(params, result);
  route.m_distance = result.m_distance;
  if (route.m_code == JointsAlgorithm::Result::OK)
  {
    auto & roads = route.m_roads;
    for (auto segment : jointsStarter.ReconstructPath(result.m_path))
      if (starter->ConvertToReal(segment) && (roads.empty() || roads.back() != segment.GetFeatureId()))
        roads.push_back(segment.GetFeatureId());
  }
  return route;
}

unique_ptr<SingleVehicleWorldGraph> BuildJointsGraph(unique_ptr<TestGeometryLoader> loader,
                                                     vector<Joint> const & joints, RestrictionVec restrictions)
{
  auto graph = BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
  graph->GetIndexGraphForTests(kTestNumMwmId).SetRestrictions(std::move(restrictions));
  // The test graph has no cross-mwm section.
  graph->SetMode(WorldGraphMode::JointSingleMwm);
  return graph;
}

UNIT_TEST(JointsSearchInThreads_TurnRestrictions)
{
  classificator::Load();

  // A grid of two-way roads: the rows are the features [0, kSize), the columns are the next ones.
  uint32_t constexpr kSize = 10;
  auto const point = [](double x, double y) { return m2::PointD(x * 0.001, y * 0.001); };
  auto const buildGraph = [&](RestrictionVec const & restrictions)
  {
    auto loader = make_unique<TestGeometryLoader>();
    vector<Joint> joints;
    for (uint32_t i = 0; i < kSize; ++i)
    {
      RoadGeometry::Points row, column;
      for (uint32_t j = 0; j < kSize; ++j)
      {
        row.push_back(point(j, i));
        column.push_back(point(i, j));
        joints.push_back(MakeJoint({{i, j}, {kSize + j, i}}));
      }
      loader->AddRoad(i, false /* oneWay */, 50.0 /* speed */, row);
      loader->AddRoad(kSize + i, false /* oneWay */, 50.0 /* speed */, column);
    }
    return BuildJointsGraph(std::move(loader), joints, restrictions);
  };

  // |roads| are the features of a route, one after another.
  auto const hasRestrictedTurn = [](vector<uint32_t> const & roads, RestrictionVec const & restrictions)
  {
    return ranges::any_of(restrictions, [&roads](vector<uint32_t> const & restriction)
    { return search(roads.begin(), roads.end(), restriction.begin(), restriction.end()) != roads.end(); });
  };

  uint32_t constexpr kSeeds = 20;
  uint32_t restrictedRoutes = 0, foundRoutes = 0;
  for (uint32_t seed = 0; seed < kSeeds; ++seed)
  {
    mt19937 rng(seed);
    // Forbidden turns between a row and a column.
    RestrictionVec restrictions;
    for (uint32_t i = 0; i < 100; ++i)
    {
      uint32_t const row = rng() % kSize;
      uint32_t const column = kSize + rng() % kSize;
      restrictions.push_back(i % 2 == 0 ? vector<uint32_t>{row, column} : vector<uint32_t>{column, row});
    }
    uint32_t const startRow = rng() % kSize;
    uint32_t const finishRow = rng() % kSize;

    auto const calculate = [&](RestrictionVec const & noTurns, size_t threadsPerWave)
    {
      return FindRouteByJoints([&]() { return buildGraph(noTurns); }, {startRow, 0, point(0.5, startRow)},
                               {finishRow, kSize - 2, point(kSize - 1.5, finishRow)}, threadsPerWave);
    };

    restrictedRoutes += hasRestrictedTurn(calculate({}, 0 /* threadsPerWave */).m_roads, restrictions);

    auto const expected = calculate(restrictions, 0 /* threadsPerWave */);
    TEST(!hasRestrictedTurn(expected.m_roads, restrictions), (seed, expected.m_roads));
    foundRoutes += expected.m_code == JointsAlgorithm::Result::OK;

    for (size_t const threadsPerWave : {1, 2})
    {
      auto const actual = calculate(restrictions, threadsPerWave);
      TEST_EQUAL(actual.m_code, expected.m_code, (seed, threadsPerWave));
      TEST(!hasRestrictedTurn(actual.m_roads, restrictions), (seed, threadsPerWave, actual.m_roads));
      // The path can be another one of the same weight.
      TEST_ALMOST_EQUAL_ABS(actual.m_distance.GetWeight(), expected.m_distance.GetWeight(), 1e-6,
                            (seed, threadsPerWave));
    }
  }

  // The test has no sense if the restrictions don't change the routes, or if most of the routes are not found.
  TEST_GREATER(restrictedRoutes, kSeeds / 4, ());
  TEST_GREATER(foundRoutes, kSeeds / 2, ());
}

// The turns of the restriction are allowed one by one, only the three roads together are not.
UNIT_TEST(JointsSearchInThreads_ViaWayRestrictionAtEndings)
{
  classificator::Load();

  // Start -0-> * -1-> * -2-> Finish, and the road 3 is a longer way around the road 1.
  auto const point = [](double x, double y) { return m2::PointD(x * 0.001, y * 0.001); };
  auto const buildGraph = [&](RestrictionVec const & restrictions)
  {
    auto loader = make_unique<TestGeometryLoader>();
    loader->AddRoad(0, true /* oneWay */, 50.0 /* speed */, RoadGeometry::Points({point(0, 0), point(2, 0)}));
    loader->AddRoad(1, true /* oneWay */, 50.0 /* speed */, RoadGeometry::Points({point(2, 0), point(4, 0)}));
    loader->AddRoad(2, true /* oneWay */, 50.0 /* speed */, RoadGeometry::Points({point(4, 0), point(6, 0)}));
    loader->AddRoad(3, true /* oneWay */, 50.0 /* speed */,
                    RoadGeometry::Points({point(2, 0), point(3, 3), point(4, 0)}));
    return BuildJointsGraph(std::move(loader),
                            {MakeJoint({{0, 1}, {1, 0}, {3, 0}}), MakeJoint({{1, 1}, {3, 2}, {2, 0}})}, restrictions);
  };

  for (size_t const threadsPerWave : {0, 1, 2})
  {
    auto const calculate = [&](RestrictionVec const & restrictions)
    {
      return FindRouteByJoints([&]() { return buildGraph(restrictions); }, {0, 0, point(1, 0)}, {2, 0, point(5, 0)},
                               threadsPerWave)
          .m_roads;
    };
    TEST_EQUAL(calculate({}), (vector<uint32_t>{0, 1, 2}), (threadsPerWave));
    TEST_EQUAL(calculate({{0, 1, 2}}), (vector<uint32_t>{0, 3, 2}), (threadsPerWave));
    // No way is left: each meeting of the waves is rejected, and the search stops when both have no more vertices.
    TEST(calculate({{0, 1, 2}, {0, 3, 2}}).empty(), (threadsPerWave));
  }
}

UNIT_TEST(JointsSearchInThreads_RoadTwice)
{
  classificator::Load();

  // Start -0-> * -1-> * -2-> Finish, and the roads 3, 4 go from the end of the road 1 back to its start.
  auto const point = [](double x, double y) { return m2::PointD(x * 0.001, y * 0.001); };
  auto const buildGraph = [&]()
  {
    auto loader = make_unique<TestGeometryLoader>();
    auto const addRoad = [&loader](uint32_t featureId, RoadGeometry::Points const & points)
    { loader->AddRoad(featureId, true /* oneWay */, 50.0 /* speed */, points); };
    addRoad(0, {point(0, 0), point(2, 0)});
    addRoad(1, {point(2, 0), point(4, 0)});
    addRoad(2, {point(4, 0), point(6, 0)});
    addRoad(3, {point(4, 0), point(3, 2)});
    addRoad(4, {point(3, 2), point(2, 0)});
    return BuildJointsGraph(
        std::move(loader),
        {MakeJoint({{0, 1}, {1, 0}, {4, 1}}), MakeJoint({{1, 1}, {2, 0}, {3, 0}}), MakeJoint({{3, 1}, {4, 0}})},
        {{0, 1, 2}});
  };

  // Not in one thread: the forward wave has no more vertices in this small graph before the backward one starts.
  for (size_t const threadsPerWave : {1, 2})
  {
    auto const route = FindRouteByJoints(buildGraph, {0, 0, point(1, 0)}, {2, 0, point(5, 0)}, threadsPerWave);
    TEST_EQUAL(route.m_roads, (vector<uint32_t>{0, 1, 3, 4, 1, 2}), (threadsPerWave));
  }
}

UNIT_TEST(JointsSearchInThreads_ExhaustedWave)
{
  classificator::Load();

  // Start -0-> -1-> -2-> * -4-> * -5-> Finish, and the roads 3, 7 are a longer way around the road 4.
  // The restriction 1, 2, 4: the backward wave reaches the road 2 from the road 4 and can't go to the road 1 then.
  // The road 2 is long and the road 6 is a dead end with many joints: the forward wave is there when the backward one
  // has no more vertices.
  uint32_t constexpr kDeadEndPoints = 151;
  auto const point = [](double x, double y) { return m2::PointD(x * 0.0001, y * 0.0001); };
  auto const buildGraph = [&](RestrictionVec const & restrictions)
  {
    auto loader = make_unique<TestGeometryLoader>();
    auto const addRoad = [&loader](uint32_t featureId, RoadGeometry::Points const & points)
    { loader->AddRoad(featureId, true /* oneWay */, 50.0 /* speed */, points); };
    addRoad(0, {point(0, 0), point(1, 0)});
    addRoad(1, {point(1, 0), point(2, 0)});
    addRoad(2, {point(2, 0), point(202, 0)});
    addRoad(3, {point(202, 0), point(207, 8)});
    addRoad(7, {point(207, 8), point(212, 0)});
    addRoad(4, {point(202, 0), point(212, 0)});
    addRoad(5, {point(212, 0), point(214, 0)});

    vector<Joint> joints = {MakeJoint({{0, 1}, {1, 0}}), MakeJoint({{1, 1}, {2, 0}, {6, 0}}),
                            MakeJoint({{2, 1}, {3, 0}, {4, 0}}), MakeJoint({{3, 1}, {7, 0}}),
                            MakeJoint({{7, 1}, {4, 1}, {5, 0}})};
    RoadGeometry::Points deadEnd = {point(2, 0)};
    for (uint32_t i = 1; i < kDeadEndPoints; ++i)
    {
      deadEnd.push_back(point(2, -0.5 * i));
      joints.push_back(MakeJoint({{6, i}}));
    }
    addRoad(6, deadEnd);
    return BuildJointsGraph(std::move(loader), joints, restrictions);
  };

  for (size_t const threadsPerWave : {0, 1, 2})
  {
    auto const calculate = [&](RestrictionVec const & restrictions)
    {
      return FindRouteByJoints([&]() { return buildGraph(restrictions); }, {0, 0, point(0.5, 0)}, {5, 0, point(213, 0)},
                               threadsPerWave)
          .m_roads;
    };
    TEST_EQUAL(calculate({}), (vector<uint32_t>{0, 1, 2, 4, 5}), (threadsPerWave));
    TEST_EQUAL(calculate({{1, 2, 4}}), (vector<uint32_t>{0, 1, 2, 3, 7, 5}), (threadsPerWave));
  }
}

UNIT_CLASS_TEST(RestrictionTest, CrossGraph_NoUTurn)
{
  Init(BuildCrossGraph());
  SetStarter(MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(-1, 0), *m_graph),
             MakeFakeEnding(7, 0, m2::PointD(1, 2), *m_graph));

  vector<m2::PointD> const expectedGeom = {{-1.0 /* x */, 0.0 /* y */}, {0.0, 0.0}, {1.0, 0.0}, {1.0, 1.0}, {1.0, 2.0}};
  TestRouteGeometry(*m_starter, Algorithm::Result::OK, expectedGeom);
}

UNIT_CLASS_TEST(RestrictionTest, CrossGraph_UTurn)
{
  Init(BuildCrossGraph());
  SetStarter(MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(-1, 0), *m_graph),
             MakeFakeEnding(7, 0, m2::PointD(1, 2), *m_graph));

  RestrictionVec restrictionsNo = {{1 /* feature from */, 6 /* feature to */}};
  vector<m2::PointD> const expectedGeom = {{-1.0, 0.0}, {0.0, 0.0}, {1.0, 0.0}, {1.0, -1.0},
                                           {1.0, 0.0},  {1.0, 1.0}, {1.0, 2.0}};

  TestRestrictions(6.0 /* expectedTime */,
                   MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(-1, 0), *m_graph),
                   MakeFakeEnding(7, 0, m2::PointD(1, 2), *m_graph), std::move(restrictionsNo), *this);
}

// Finish
// 3 *
//   ^
//   |
//   F4
//   |
// 2 *
//   ^ ↖
//   |   F1
//   |      ↖
// 1 |        *
//   F0         ↖
//   |            F2
//   |              ↖
// 0 *<--F3---<--F3---*<--F5--* Start
//   0        1       2       3
// Note. F0, F1 and F2 are one segment features. F3 is a two segments feature.
unique_ptr<SingleVehicleWorldGraph> BuildTriangularGraph()
{
  unique_ptr<TestGeometryLoader> loader = make_unique<TestGeometryLoader>();
  loader->AddRoad(0 /* featureId */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {0.0, 2.0}}));
  loader->AddRoad(1 /* featureId */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 1.0}, {0.0, 2.0}}));
  loader->AddRoad(2 /* featureId */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {1.0, 1.0}}));
  loader->AddRoad(3 /* featureId */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {1.0, 0.0}, {0.0, 0.0}}));
  loader->AddRoad(4 /* featureId */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 2.0}, {0.0, 3.0}}));
  loader->AddRoad(5 /* featureId */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{3.0, 0.0}, {2.0, 0.0}}));

  vector<Joint> const joints = {
      MakeJoint({{2, 0}, {3, 0}, {5, 1}}), /* joint at point (2, 0) */
      MakeJoint({{3, 2}, {0, 0}}),         /* joint at point (0, 0) */
      MakeJoint({{2, 1}, {1, 0}}),         /* joint at point (1, 1) */
      MakeJoint({{0, 1}, {1, 1}, {4, 0}}), /* joint at point (0, 2) */
      MakeJoint({{5, 0}}),                 /* joint at point (3, 0) */
      MakeJoint({{4, 1}})                  /* joint at point (0, 3) */
  };

  return BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
}

// Route through triangular graph without any restrictions.
UNIT_CLASS_TEST(RestrictionTest, TriangularGraph)
{
  Init(BuildTriangularGraph());

  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 1}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(5 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(4, 0, m2::PointD(0, 3), *m_graph), {}, *this);
}

// Route through triangular graph with restriction type no from feature 2 to feature 1.
UNIT_CLASS_TEST(RestrictionTest, TriangularGraph_RestrictionNoF2F1)
{
  Init(BuildTriangularGraph());
  RestrictionVec restrictionsNo = {{2 /* feature from */, 1 /* feature to */}};
  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 0}, {0, 0}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(5 /* featureId */, 0 /* senmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(4, 0, m2::PointD(0, 3), *m_graph), std::move(restrictionsNo), *this);
}

UNIT_CLASS_TEST(RestrictionTest, TriangularGraph_RestrictionNoF5F2)
{
  Init(BuildTriangularGraph());
  RestrictionVec restrictionsNo = {{5 /* feature from */, 2 /* feature to */}};
  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 0}, {0, 0}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(5 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(4, 0, m2::PointD(0, 3), *m_graph), std::move(restrictionsNo), *this);
}

UNIT_CLASS_TEST(RestrictionTest, TriangularGraph_RestrictionOnlyF5F3)
{
  Init(BuildTriangularGraph());
  RestrictionVec restrictionsOnly = {{{5 /* feature from */, 3 /* feature to */}}};
  RestrictionVec restrictionsNo;
  ConvertRestrictionsOnlyToNo(m_graph->GetIndexGraphForTests(kTestNumMwmId), restrictionsOnly, restrictionsNo);
  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 0}, {0, 0}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(5 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(4, 0, m2::PointD(0, 3), *m_graph), std::move(restrictionsNo), *this);
}

UNIT_CLASS_TEST(RestrictionTest, TriangularGraph_RestrictionNoF5F2RestrictionOnlyF5F3)
{
  Init(BuildTriangularGraph());
  RestrictionVec restrictionsNo = {{5 /* feature from */, 2 /* feature to */}};

  RestrictionVec restrictionsOnly = {{5 /* feature from */, 3 /* feature to */}};
  ConvertRestrictionsOnlyToNo(m_graph->GetIndexGraphForTests(kTestNumMwmId), restrictionsOnly, restrictionsNo);

  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 0}, {0, 0}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(5 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(4, 0, m2::PointD(0, 3), *m_graph), std::move(restrictionsNo), *this);
}

// Finish
// 3 *
//   |
//   F4
//   |
// 2 *
//   | ╲
//   F0  F2
//   |     ╲
// 1 *       *
//   |         ╲
//   F0         F2
//   |             ╲
// 0 *---F1--*--F1--*--F3---* Start
//   0       1      2       3
// Note. All features are two setments and two-way.
unique_ptr<SingleVehicleWorldGraph> BuildTwowayCornerGraph()
{
  unique_ptr<TestGeometryLoader> loader = make_unique<TestGeometryLoader>();
  loader->AddRoad(0 /* feature id */, false /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {0.0, 1.0}, {0.0, 2.0}}));
  loader->AddRoad(1 /* feature id */, false /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {1.0, 0.0}, {0.0, 0.0}}));
  loader->AddRoad(2 /* feature id */, false /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {1.0, 1.0}, {0.0, 2.0}}));
  loader->AddRoad(3 /* feature id */, false /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{3.0, 0.0}, {2.0, 0.0}}));
  loader->AddRoad(4 /* feature id */, false /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 2.0}, {0.0, 3.0}}));

  vector<Joint> const joints = {
      MakeJoint({{1 /* feature id */, 2 /* point id */}, {0, 0}})
      /* joint at point (0, 0) */,
      MakeJoint({{1, 0}, {2, 0}, {3, 1}}), /* joint at point (2, 0) */
      MakeJoint({{2, 2}, {0, 2}, {4, 0}}), /* joint at point (0, 2) */
      MakeJoint({{4, 1}}),                 /* joint at point (0, 3) */
      MakeJoint({{3, 0}}),                 /* joint at point (3, 0) */
  };
  return BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
}

UNIT_CLASS_TEST(RestrictionTest, TwowayCornerGraph)
{
  Init(BuildTwowayCornerGraph());
  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 1}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(3 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(4, 0, m2::PointD(0, 3), *m_graph), {}, *this);
}

UNIT_CLASS_TEST(RestrictionTest, TwowayCornerGraph_RestrictionF3F2No)
{
  Init(BuildTwowayCornerGraph());
  RestrictionVec restrictionsNo = {{3 /* feature from */, 2 /* feature to */}};
  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 0}, {0, 0}, {0, 1}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(3 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(4, 0, m2::PointD(0, 3), *m_graph), std::move(restrictionsNo), *this);
}

UNIT_CLASS_TEST(RestrictionTest, TwowayCornerGraph_RestrictionF3F1Only)
{
  Init(BuildTwowayCornerGraph());
  RestrictionVec restrictionsOnly = {{3 /* feature from */, 1 /* feature to */}};
  RestrictionVec restrictionsNo;
  ConvertRestrictionsOnlyToNo(m_graph->GetIndexGraphForTests(kTestNumMwmId), restrictionsOnly, restrictionsNo);
  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 0}, {0, 0}, {0, 1}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(3 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(4, 0, m2::PointD(0, 3), *m_graph), std::move(restrictionsNo), *this);
}

// Finish
// 3 *
//   ^
//   |
//  F11
//   |
// 2 *<---F5----*<---F6---*
//   ^ ↖        ^ ↖       ^
//   |   F7     |   F8    |
//   |     ↖   F1     ↖  F2
//   |       ↖  |       ↖ |
// 1 F0         *         *
//   |          ^  ↖      ^
//   |         F1    F9   F2
//   |          |       ↖ |
// 0 *<----F4---*<---F3----*<--F10---* Start
//   0          1          2         3
// Note. F1 and F2 are two segments features. The others are one segment ones.
unique_ptr<SingleVehicleWorldGraph> BuildTwoSquaresGraph()
{
  unique_ptr<TestGeometryLoader> loader = make_unique<TestGeometryLoader>();
  loader->AddRoad(0 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {0.0, 2.0}}));
  loader->AddRoad(1 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 0.0}, {1.0, 1.0}, {1.0, 2.0}}));
  loader->AddRoad(2 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {2.0, 1.0}, {2.0, 2.0}}));
  loader->AddRoad(3 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {1.0, 0.0}}));
  loader->AddRoad(4 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 0.0}, {0.0, 0.0}}));
  loader->AddRoad(5 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 2.0}, {0.0, 2.0}}));
  loader->AddRoad(6 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 2.0}, {1.0, 2.0}}));
  loader->AddRoad(7 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 1.0}, {0.0, 2.0}}));
  loader->AddRoad(8 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 1.0}, {1.0, 2.0}}));
  loader->AddRoad(9 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {1.0, 1.0}}));
  loader->AddRoad(10 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{3.0, 0.0}, {2.0, 0.0}}));
  loader->AddRoad(11 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 2.0}, {0.0, 3.0}}));

  vector<Joint> const joints = {
      MakeJoint({{4 /* featureId */, 1 /* pointId */}, {0, 0}}), /* joint at point (0, 0) */
      MakeJoint({{0, 1}, {5, 1}, {7, 1}, {11, 0}}),              /* joint at point (0, 2) */
      MakeJoint({{4, 0}, {1, 0}, {3, 1}}),                       /* joint at point (1, 0) */
      MakeJoint({{5, 0}, {1, 2}, {6, 1}, {8, 1}}),               /* joint at point (1, 2) */
      MakeJoint({{3, 0}, {2, 0}, {9, 0}, {10, 1}}),              /* joint at point (2, 0) */
      MakeJoint({{2, 2}, {6, 0}}),                               /* joint at point (2, 2) */
      MakeJoint({{1, 1}, {9, 1}, {7, 0}}),                       /* joint at point (1, 1) */
      MakeJoint({{2, 1}, {8, 0}}),                               /* joint at point (2, 1) */
      MakeJoint({{10, 0}}),                                      /* joint at point (3, 0) */
      MakeJoint({{11, 1}}),                                      /* joint at point (0, 3) */
  };

  return BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
}

UNIT_CLASS_TEST(RestrictionTest, TwoSquaresGraph)
{
  Init(BuildTwoSquaresGraph());
  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 1}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(10 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(11, 0, m2::PointD(0, 3), *m_graph), {}, *this);
}

UNIT_CLASS_TEST(RestrictionTest, TwoSquaresGraph_RestrictionF10F3Only)
{
  Init(BuildTwoSquaresGraph());
  RestrictionVec restrictionsOnly = {{10 /* feature from */, 3 /* feature to */}};
  RestrictionVec restrictionsNo;
  ConvertRestrictionsOnlyToNo(m_graph->GetIndexGraphForTests(kTestNumMwmId), restrictionsOnly, restrictionsNo);

  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 0}, {1, 1}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(10 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(11, 0, m2::PointD(0, 3), *m_graph), std::move(restrictionsNo), *this);
}

UNIT_CLASS_TEST(RestrictionTest, TwoSquaresGraph_RestrictionF10F3OnlyF3F4Only)
{
  Init(BuildTwoSquaresGraph());
  RestrictionVec restrictionsOnly = {{3 /* feature from */, 4 /* feature to */},
                                     {10 /* feature from */, 3 /* feature to */}};
  RestrictionVec restrictionsNo;
  ConvertRestrictionsOnlyToNo(m_graph->GetIndexGraphForTests(kTestNumMwmId), restrictionsOnly, restrictionsNo);

  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 0}, {0, 0}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(10 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(11, 0, m2::PointD(0, 3), *m_graph), std::move(restrictionsNo), *this);
}

UNIT_CLASS_TEST(RestrictionTest, TwoSquaresGraph_RestrictionF2F8NoRestrictionF9F1Only)
{
  Init(BuildTwoSquaresGraph());
  RestrictionVec restrictionsNo = {{2 /* feature from */, 8 /* feature to */}};    // Invalid restriction.
  RestrictionVec restrictionsOnly = {{9 /* feature from */, 1 /* feature to */}};  // Invalid restriction.
  ConvertRestrictionsOnlyToNo(m_graph->GetIndexGraphForTests(kTestNumMwmId), restrictionsOnly, restrictionsNo);

  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 1}, {0, 2}, {0, 3}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(10 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(11, 0, m2::PointD(0, 3), *m_graph), std::move(restrictionsNo), *this);
}

// 2      *
//        |
//        F6
//        |Finish
// 1 *-F4-*-F5-*
//   |         |
//   F2        F3
//   |         |
// 0 *---F1----*---F0---* Start
//   0         1        2
// Note 1. All features are two-way. (It's possible to std::move along any direction of the features.)
// Note 2. Any feature contains of one segment.
unique_ptr<SingleVehicleWorldGraph> BuildFlagGraph()
{
  unique_ptr<TestGeometryLoader> loader = make_unique<TestGeometryLoader>();
  loader->AddRoad(0 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {1.0, 0.0}}));
  loader->AddRoad(1 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 0.0}, {0.0, 0.0}}));
  loader->AddRoad(2 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {0.0, 1.0}}));
  loader->AddRoad(3 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 0.0}, {1.0, 1.0}}));
  loader->AddRoad(4 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 1.0}, {0.5, 1.0}}));
  loader->AddRoad(5 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.5, 1.0}, {1.0, 1.0}}));
  loader->AddRoad(6 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.5, 1.0}, {0.5, 2.0}}));

  vector<Joint> const joints = {
      MakeJoint({{1 /* feature id */, 1 /* point id */}, {2, 0}}), /* joint at point (0, 0) */
      MakeJoint({{2, 1}, {4, 0}}),                                 /* joint at point (0, 1) */
      MakeJoint({{4, 1}, {5, 0}, {6, 0}}),                         /* joint at point (0.5, 1) */
      MakeJoint({{1, 0}, {3, 0}, {0, 1}}),                         /* joint at point (1, 0) */
      MakeJoint({{3, 1}, {5, 1}}),                                 /* joint at point (1, 1) */
      MakeJoint({{6, 1}}),                                         /* joint at point (0.5, 2) */
      MakeJoint({{0, 0}}),                                         /* joint at point (2, 0) */
  };

  return BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
}

// Route through flag graph without any restrictions.
UNIT_TEST(FlagGraph)
{
  unique_ptr<WorldGraph> graph = BuildFlagGraph();
  auto starter = MakeStarter(MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(2, 0), *graph),
                             MakeFakeEnding(6, 0, m2::PointD(0.5, 1), *graph), *graph);
  vector<m2::PointD> const expectedGeom = {{2 /* x */, 0 /* y */}, {1, 0}, {1, 1}, {0.5, 1}};
  TestRouteGeometry(*starter, Algorithm::Result::OK, expectedGeom);
}

// Route through flag graph with one restriciton (type no) from F0 to F3.
UNIT_CLASS_TEST(RestrictionTest, FlagGraph_RestrictionF0F3No)
{
  Init(BuildFlagGraph());
  RestrictionVec restrictionsNo = {{0 /* feature from */, 3 /* feature to */}};
  vector<m2::PointD> const expectedGeom = {{2 /* x */, 0 /* y */}, {1, 0}, {0, 0}, {0, 1}, {0.5, 1}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(2, 0), *m_graph),
                   MakeFakeEnding(6, 0, m2::PointD(0.5, 1), *m_graph), std::move(restrictionsNo), *this);
}

UNIT_CLASS_TEST(RestrictionTest, FlagGraph_PermutationsF1F3NoF7F8OnlyF8F4OnlyF4F6Only)
{
  Init(BuildFlagGraph());
  RestrictionVec restrictionsNo = {{0 /* feature from */, 3 /* feature to */}};

  RestrictionVec restrictionsOnly = {{0 /* feature from */, 1 /* feature to */},
                                     {1 /* feature from */, 2 /* feature to */}};

  ConvertRestrictionsOnlyToNo(m_graph->GetIndexGraphForTests(kTestNumMwmId), restrictionsOnly, restrictionsNo);

  vector<m2::PointD> const expectedGeom = {{2 /* x */, 0 /* y */}, {1, 0}, {0, 0}, {0, 1}, {0.5, 1}};
  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(2, 0), *m_graph),
                   MakeFakeEnding(6, 0, m2::PointD(0.5, 1), *m_graph), std::move(restrictionsNo), *this);
}

// 1 *-F4-*-F5-*---F6---* Finish
//   |         |
//   F2        F3
//   |         |
// 0 *---F1----*---F0---* Start
//   0         1        2
// Note 1. All features except for F7 are two-way.
// Note 2. Any feature contains of one segment.
unique_ptr<SingleVehicleWorldGraph> BuildPosterGraph()
{
  unique_ptr<TestGeometryLoader> loader = make_unique<TestGeometryLoader>();
  loader->AddRoad(0 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {1.0, 0.0}}));
  loader->AddRoad(1 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 0.0}, {0.0, 0.0}}));
  loader->AddRoad(2 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {0.0, 1.0}}));
  loader->AddRoad(3 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 0.0}, {1.0, 1.0}}));
  loader->AddRoad(4 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 1.0}, {0.5, 1.0}}));
  loader->AddRoad(5 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.5, 1.0}, {1.0, 1.0}}));
  loader->AddRoad(6 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 1.0}, {2.0, 1.0}}));

  vector<Joint> const joints = {
      MakeJoint({{1 /* feature id */, 1 /* point id */}, {2, 0}}), /* joint at point (0, 0) */
      MakeJoint({{2, 1}, {4, 0}}),                                 /* joint at point (0, 1) */
      MakeJoint({{4, 1}, {5, 0}}),                                 /* joint at point (0.5, 1) */
      MakeJoint({{1, 0}, {3, 0}, {0, 1}}),                         /* joint at point (1, 0) */
      MakeJoint({{3, 1}, {5, 1}, {6, 0}}),                         /* joint at point (1, 1) */
      MakeJoint({{0, 0}}),                                         /* joint at point (2, 0) */
      MakeJoint({{6, 1}}),                                         /* joint at point (2, 1) */
  };

  return BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
}

// Route through poster graph without any restrictions.
UNIT_TEST(PosterGraph)
{
  unique_ptr<WorldGraph> graph = BuildPosterGraph();
  auto starter = MakeStarter(MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(2, 0), *graph),
                             MakeFakeEnding(6, 0, m2::PointD(2, 1), *graph), *graph);
  vector<m2::PointD> const expectedGeom = {{2 /* x */, 0 /* y */}, {1, 0}, {1, 1}, {2, 1}};

  TestRouteGeometry(*starter, Algorithm::Result::OK, expectedGeom);
}

// Route through poster graph with restrictions F0-F3 (type no).
UNIT_CLASS_TEST(RestrictionTest, PosterGraph_RestrictionF0F3No)
{
  Init(BuildPosterGraph());
  RestrictionVec restrictionsNo = {{0 /* feature from */, 3 /* feature to */}};
  vector<m2::PointD> const expectedGeom = {{2 /* x */, 0 /* y */}, {1, 0}, {0, 0}, {0, 1}, {0.5, 1}, {1, 1}, {2, 1}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(2, 0), *m_graph),
                   MakeFakeEnding(6, 0, m2::PointD(2, 1), *m_graph), std::move(restrictionsNo), *this);
}

// Route through poster graph with restrictions F0-F1 (type only).
UNIT_CLASS_TEST(RestrictionTest, PosterGraph_RestrictionF0F1Only)
{
  Init(BuildPosterGraph());

  RestrictionVec restrictionsOnly = {{0 /* feature from */, 1 /* feature to */}};
  RestrictionVec restrictionsNo;
  ConvertRestrictionsOnlyToNo(m_graph->GetIndexGraphForTests(kTestNumMwmId), restrictionsOnly, restrictionsNo);

  vector<m2::PointD> const expectedGeom = {{2 /* x */, 0 /* y */}, {1, 0}, {0, 0}, {0, 1}, {0.5, 1}, {1, 1}, {2, 1}};
  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(2, 0), *m_graph),
                   MakeFakeEnding(6, 0, m2::PointD(2, 1), *m_graph), std::move(restrictionsNo), *this);
}

// 1                        *--F1-->*
//                        ↗          ↘
//                      F1               F1
//                    ↗                   ↘
// 0 Start *---F3--->*---F0--->-------F0----->*---F2-->* Finish
//        -1         0        1       2       3        4
// Note. F0 is a two segments feature. F1 is a three segment one. F2 and F3 are one segment
// features.
unique_ptr<WorldGraph> BuildTwoWayGraph()
{
  unique_ptr<TestGeometryLoader> loader = make_unique<TestGeometryLoader>();
  loader->AddRoad(0 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {1.0, 0.0}, {3.0, 0}}));
  loader->AddRoad(1 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {1.0, 1.0}, {2.0, 1.0}, {3.0, 0.0}}));
  loader->AddRoad(2 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{3.0, 0.0}, {4.0, 0.0}}));
  loader->AddRoad(3 /* feature id */, true /* oneWay */, 1.0 /* speed */,
                  RoadGeometry::Points({{-1.0, 0.0}, {0.0, 0.0}}));

  vector<Joint> const joints = {
      MakeJoint({{0 /* feature id */, 0 /* point id */}, {1, 0}, {3, 1}}), /* joint at point (0, 0) */
      MakeJoint({{0 /* feature id */, 2 /* point id */}, {1, 3}, {2, 0}}), /* joint at point (3, 0) */
      MakeJoint({{3 /* feature id */, 0 /* point id */}}),                 /* joint at point (-1, 0) */
      MakeJoint({{2 /* feature id */, 1 /* point id */}}),                 /* joint at point (4, 0) */
  };

  return BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
}

UNIT_TEST(TwoWayGraph)
{
  unique_ptr<WorldGraph> graph = BuildTwoWayGraph();
  auto starter = MakeStarter(MakeFakeEnding(3 /* featureId */, 0 /* segmentIdx */, m2::PointD(-1, 0), *graph),
                             MakeFakeEnding(2, 0, m2::PointD(4, 0), *graph), *graph);
  vector<m2::PointD> const expectedGeom = {{-1 /* x */, 0 /* y */}, {0, 0}, {1, 0}, {3, 0}, {4, 0}};

  TestRouteGeometry(*starter, Algorithm::Result::OK, expectedGeom);
}

// 1          *---F4----*
//            |         |
//           F2        F3
//            |         |
// 0 *<--F5---*<--F1----*<--F0---* Start
// Finish
//   0        1         2        3
// Note 1. F0, F1 and F5 are one-way features. F3, F2 and F4 are two-way features.
// Note 2. Any feature contains of one segment.
unique_ptr<SingleVehicleWorldGraph> BuildSquaresGraph()
{
  unique_ptr<TestGeometryLoader> loader = make_unique<TestGeometryLoader>();
  loader->AddRoad(0 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{3.0, 0.0}, {2.0, 0.0}}));
  loader->AddRoad(1 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {1.0, 0.0}}));
  loader->AddRoad(2 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 0.0}, {1.0, 1.0}}));
  loader->AddRoad(3 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {2.0, 1.0}}));
  loader->AddRoad(4 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 1.0}, {1.0, 1.0}}));
  loader->AddRoad(5 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 0.0}, {0.0, 0.0}}));

  vector<Joint> const joints = {
      MakeJoint({{0 /* feature id */, 0 /* point id */}}), /* joint at point (3, 0) */
      MakeJoint({{0, 1}, {3, 0}, {1, 0}}),                 /* joint at point (2, 0) */
      MakeJoint({{3, 1}, {4, 0}}),                         /* joint at point (2, 1) */
      MakeJoint({{2, 1}, {4, 1}}),                         /* joint at point (1, 1) */
      MakeJoint({{1, 1}, {2, 0}, {5, 0}}),                 /* joint at point (1, 0) */
      MakeJoint({{5, 1}})                                  /* joint at point (0, 0) */
  };

  return BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
}

UNIT_TEST(SquaresGraph)
{
  unique_ptr<WorldGraph> graph = BuildSquaresGraph();
  auto starter = MakeStarter(MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *graph),
                             MakeFakeEnding(5, 0, m2::PointD(0, 0), *graph), *graph);
  vector<m2::PointD> const expectedGeom = {{3 /* x */, 0 /* y */}, {2, 0}, {1, 0}, {0, 0}};
  TestRouteGeometry(*starter, Algorithm::Result::OK, expectedGeom);
}

UNIT_CLASS_TEST(RestrictionTest, SquaresGraph_RestrictionF0F1OnlyF1F5Only)
{
  Init(BuildSquaresGraph());
  RestrictionVec restrictionsNo;
  RestrictionVec restrictionsOnly = {{0 /* feature from */, 3 /* feature to */}};

  ConvertRestrictionsOnlyToNo(m_graph->GetIndexGraphForTests(kTestNumMwmId), restrictionsOnly, restrictionsNo);

  vector<m2::PointD> const expectedGeom = {{3.0, 0.0}, {2.0, 0.0}, {2.0, 1.0}, {1.0, 1.0}, {1.0, 0.0}, {0.0, 0.0}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(3, 0), *m_graph),
                   MakeFakeEnding(5, 0, m2::PointD(0, 0), *m_graph), std::move(restrictionsNo), *this);
}

// 0 Start *--F0--->*<--F1---*---F1---*---F1--->*---F2-->* Finish
//         0        1        2        3        4        5
// Note. F0 and F2 are one segment one-way features. F1 is a 3 segment two-way feature.
unique_ptr<SingleVehicleWorldGraph> BuildLineGraph()
{
  unique_ptr<TestGeometryLoader> loader = make_unique<TestGeometryLoader>();
  loader->AddRoad(0 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {0.0, 1.0}}));
  loader->AddRoad(1 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 0.0}, {2.0, 0.0}, {3.0, 0.0}, {4.0, 0.0}}));
  loader->AddRoad(2 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{4.0, 0.0}, {5.0, 0.0}}));

  vector<Joint> const joints = {
      MakeJoint({{0 /* feature id */, 0 /* point id */}}), /* joint at point (0, 0) */
      MakeJoint({{0, 1}, {1, 0}}),                         /* joint at point (1, 0) */
      MakeJoint({{1, 3}, {2, 0}}),                         /* joint at point (4, 0) */
      MakeJoint({{2, 1}}),                                 /* joint at point (5, 0) */
  };

  return BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
}

// This test checks that despite the fact uturn on F1 is prohibited (moving from F1 to F1 is
// prohibited)
// it's still possible to std::move from F1 to F1 in straight direction.
UNIT_CLASS_TEST(RestrictionTest, LineGraph_RestrictionF1F1No)
{
  Init(BuildLineGraph());
  RestrictionVec restrictionsNo = {{1 /* feature from */, 1 /* feature to */}};
  vector<m2::PointD> const expectedGeom = {{0 /* x */, 0 /* y */}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(0, 0), *m_graph),
                   MakeFakeEnding(2, 0, m2::PointD(5, 0), *m_graph), std::move(restrictionsNo), *this);
}

// 2 *---F2-->*
//   ^
//   F0
//   |
// 1 *---F1-->* Finish
//   ^
//   F0
//   |
// 0 *
//   0        1
//  Start
unique_ptr<SingleVehicleWorldGraph> BuildFGraph()
{
  unique_ptr<TestGeometryLoader> loader = make_unique<TestGeometryLoader>();
  loader->AddRoad(0 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {0.0, 1.0}, {0.0, 2.0}}));
  loader->AddRoad(1 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 1.0}, {1.0, 1.0}}));
  loader->AddRoad(2 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 2.0}, {1.0, 2.0}}));

  vector<Joint> const joints = {
      MakeJoint({{0 /* feature id */, 0 /* point id */}}), /* joint at point (0, 0) */
      MakeJoint({{0, 1}, {1, 0}}),                         /* joint at point (0, 1) */
      MakeJoint({{0, 2}, {2, 0}}),                         /* joint at point (0, 2) */
      MakeJoint({{1, 1}}),                                 /* joint at point (1, 1) */
      MakeJoint({{2, 1}}),                                 /* joint at point (1, 2) */
  };

  return BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
}

// This test checks that having a Only restriction from F0 to F2 it's still possible std::move
// from F0 to F1.
UNIT_CLASS_TEST(RestrictionTest, FGraph_RestrictionF0F2Only)
{
  Init(BuildFGraph());
  RestrictionVec restrictionsNo;
  RestrictionVec restrictionsOnly = {{0 /* feature from */, 2 /* feature to */}};
  ConvertRestrictionsOnlyToNo(m_graph->GetIndexGraphForTests(kTestNumMwmId), restrictionsOnly, restrictionsNo);

  vector<m2::PointD> const expectedGeom = {{0 /* x */, 0 /* y */}, {0, 1}, {1, 1}};

  TestRestrictions(expectedGeom, Algorithm::Result::OK,
                   MakeFakeEnding(0 /* featureId */, 0 /* segmentIdx */, m2::PointD(0, 0), *m_graph),
                   MakeFakeEnding(1, 0, m2::PointD(1, 1), *m_graph), std::move(restrictionsNo), *this);
}

// 2                 *
//                ↗     ↘
//              F5        F4
//            ↗              ↘                  Finish
// 1         *                 *<- F3 ->*-> F8 -> *
//            ↖                         ↑
//              F6                      F2
//         Start   ↖                    ↑
// 0         *-> F7 ->*-> F0 ->*-> F1 ->*
//          -1        0        1        2         3
//
unique_ptr<SingleVehicleWorldGraph> BuildTwoCubeGraph1()
{
  unique_ptr<TestGeometryLoader> loader = make_unique<TestGeometryLoader>();
  loader->AddRoad(0 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {1.0, 0.0}}));
  loader->AddRoad(1 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 0.0}, {2.0, 0.0}}));
  loader->AddRoad(2 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {2.0, 1.0}}));
  loader->AddRoad(3 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 1.0}, {2.0, 1.0}}));
  loader->AddRoad(4 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 2.0}, {1.0, 1.0}}));
  loader->AddRoad(5 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{-1.0, 1.0}, {0.0, 2.0}}));
  loader->AddRoad(6 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {-1.0, 1.0}}));
  loader->AddRoad(7 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{-1.0, 0.0}, {0.0, 0.0}}));
  loader->AddRoad(8 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 1.0}, {3.0, 1.0}}));

  vector<Joint> const joints = {
      // {{/* feature id */, /* point id */}, ... }
      MakeJoint({{7, 0}}),                 /* joint at point (-1, 0) */
      MakeJoint({{0, 0}, {6, 0}, {7, 1}}), /* joint at point (0, 0) */
      MakeJoint({{0, 1}, {1, 0}}),         /* joint at point (1, 0) */
      MakeJoint({{1, 1}, {2, 0}}),         /* joint at point (2, 0) */
      MakeJoint({{2, 1}, {3, 1}, {8, 0}}), /* joint at point (2, 1) */
      MakeJoint({{3, 0}, {4, 1}}),         /* joint at point (1, 1) */
      MakeJoint({{5, 1}, {4, 0}}),         /* joint at point (0, 2) */
      MakeJoint({{6, 1}, {5, 0}}),         /* joint at point (-1, 1) */
      MakeJoint({{8, 1}}),                 /* joint at point (3, 1) */
  };

  return BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
}

// 2                 *
//                ↗     ↘
//              F5        F4
//            ↗              ↘                             Finish
// 1         *                 *<- F3 ->*-> F8 -> *-> F10 -> *
//            ↖                         ↑       ↗
//              F6                      F2   F9
//         Start   ↖                    ↑  ↗
// 0         *-> F7 ->*-> F0 ->*-> F1 ->*
//          -1        0        1        2         3          4
//
unique_ptr<SingleVehicleWorldGraph> BuildTwoCubeGraph2()
{
  unique_ptr<TestGeometryLoader> loader = make_unique<TestGeometryLoader>();
  loader->AddRoad(0 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {1.0, 0.0}}));
  loader->AddRoad(1 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 0.0}, {2.0, 0.0}}));
  loader->AddRoad(2 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {2.0, 1.0}}));
  loader->AddRoad(3 /* feature id */, false /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{1.0, 1.0}, {2.0, 1.0}}));
  loader->AddRoad(4 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 2.0}, {1.0, 1.0}}));
  loader->AddRoad(5 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{-1.0, 1.0}, {0.0, 2.0}}));
  loader->AddRoad(6 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{0.0, 0.0}, {-1.0, 1.0}}));
  loader->AddRoad(7 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{-1.0, 0.0}, {0.0, 0.0}}));
  loader->AddRoad(8 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 1.0}, {3.0, 1.0}}));
  loader->AddRoad(9 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{2.0, 0.0}, {3.0, 1.0}}));
  loader->AddRoad(10 /* feature id */, true /* one way */, 1.0 /* speed */,
                  RoadGeometry::Points({{3.0, 1.0}, {4.0, 1.0}}));

  vector<Joint> const joints = {
      // {{/* feature id */, /* point id */}, ... }
      MakeJoint({{7, 0}}),                  /* joint at point (-1, 0) */
      MakeJoint({{0, 0}, {6, 0}, {7, 1}}),  /* joint at point (0, 0) */
      MakeJoint({{0, 1}, {1, 0}}),          /* joint at point (1, 0) */
      MakeJoint({{1, 1}, {2, 0}, {9, 0}}),  /* joint at point (2, 0) */
      MakeJoint({{2, 1}, {3, 1}, {8, 0}}),  /* joint at point (2, 1) */
      MakeJoint({{3, 0}, {4, 1}}),          /* joint at point (1, 1) */
      MakeJoint({{5, 1}, {4, 0}}),          /* joint at point (0, 2) */
      MakeJoint({{6, 1}, {5, 0}}),          /* joint at point (-1, 1) */
      MakeJoint({{8, 1}, {9, 1}, {10, 0}}), /* joint at point (3, 1) */
      MakeJoint({{10, 1}})                  /* joint at point (4, 1) */
  };

  return BuildWorldGraph(std::move(loader), CreateEstimatorForCar(), joints);
}

UNIT_CLASS_TEST(RestrictionTest, RestrictionNoWithWayAsVia_1)
{
  Init(BuildTwoCubeGraph1());

  m2::PointD const start(-1.0, 0.0);
  m2::PointD const finish(3.0, 1.0);
  auto const test = [&](vector<m2::PointD> const & expectedGeom, RestrictionVec && restrictionsNo)
  {
    TestRestrictions(
        expectedGeom, Algorithm::Result::OK, MakeFakeEnding(7 /* featureId */, 0 /* segmentIdx */, start, *m_graph),
        MakeFakeEnding(8 /* featureId */, 0 /* segmentIdx */, finish, *m_graph), std::move(restrictionsNo), *this);
  };

  // Can not go from |0| to |2| via |1|
  RestrictionVec restrictionsNo = {{0 /* feature 0 */, 1 /* feature 1 */, 2 /* feature 2 */}};

  // Check that without restrictions we can find path better.
  test({start, {0.0, 0.0}, {-1.0, 1.0}, {0.0, 2.0}, {1.0, 1.0}, {2.0, 1.0}, finish}, std::move(restrictionsNo));

  test({start, {0.0, 0.0}, {1.0, 0.0}, {2.0, 0.0}, {2.0, 1.0}, finish}, RestrictionVec());
}

UNIT_CLASS_TEST(RestrictionTest, RestrictionNoWithWayAsVia_2)
{
  Init(BuildTwoCubeGraph2());

  m2::PointD const start(-1.0, 0.0);
  m2::PointD const finish(4.0, 1.0);
  auto const test = [&](vector<m2::PointD> const & expectedGeom, RestrictionVec && restrictionsNo)
  {
    TestRestrictions(
        expectedGeom, Algorithm::Result::OK, MakeFakeEnding(7 /* featureId */, 0 /* segmentIdx */, start, *m_graph),
        MakeFakeEnding(10 /* featureId */, 0 /* segmentIdx */, finish, *m_graph), std::move(restrictionsNo), *this);
  };

  // Can go from |0| to |9| only via |1|
  RestrictionVec restrictionsNo = {{0 /* feature 0 */, 1 /* feature 1 */, 9 /* feature 2 */}};

  // Check that without restrictions we can find path better.
  test({start, {0.0, 0.0}, {1.0, 0.0}, {2.0, 0.0}, {2.0, 1.0}, {3.0, 1.0}, finish}, std::move(restrictionsNo));

  test({start, {0.0, 0.0}, {1.0, 0.0}, {2.0, 0.0}, {3.0, 1.0}, finish}, RestrictionVec());
}

UNIT_CLASS_TEST(RestrictionTest, RestrictionOnlyWithWayAsVia_1)
{
  Init(BuildTwoCubeGraph2());

  m2::PointD const start(-1.0, 0.0);
  m2::PointD const finish(4.0, 1.0);
  auto const test = [&](vector<m2::PointD> const & expectedGeom, RestrictionVec && restrictionsNo)
  {
    TestRestrictions(
        expectedGeom, Algorithm::Result::OK, MakeFakeEnding(7 /* featureId */, 0 /* segmentIdx */, start, *m_graph),
        MakeFakeEnding(10 /* featureId */, 0 /* segmentIdx */, finish, *m_graph), std::move(restrictionsNo), *this);
  };

  RestrictionVec restrictionsNo;
  // Can go from |0| to |2| only via |1|
  RestrictionVec restrictionsOnly = {{0 /* feature 0 */, 1 /* feature 1 */, 2 /* feature 2 */}};
  ConvertRestrictionsOnlyToNo(m_graph->GetIndexGraphForTests(kTestNumMwmId), restrictionsOnly, restrictionsNo);

  // Check that without restrictions we can find path better.
  test({start, {0, 0}, {1, 0}, {2, 0}, {2, 1}, {3, 1}, finish}, std::move(restrictionsNo));
  test({start, {0, 0}, {1, 0}, {2, 0}, {3, 1}, finish}, RestrictionVec());
}

//  Roads F0 and F1 end at the same joint, F2 is the third exit. Dead ends are not joints.
//
//  0---F0---1 * 1---F1---0
//             0
//             F2
//             1
UNIT_TEST(RestrictionOnly_RoadsWithoutJointsAtStarts)
{
  IndexGraph graph;
  graph.Import({MakeJoint({{0 /* feature id */, 1 /* point id */}, {1, 1}, {2, 0}})});

  // Can go from |0| only to |1|.
  RestrictionVec restrictionsNo;
  ConvertRestrictionsOnlyToNo(graph, {{0, 1}}, restrictionsNo);

  graph.SetRestrictions(std::move(restrictionsNo));

  Segment const from(kTestNumMwmId, 0 /* featureId */, 0 /* segmentIdx */, true /* forward */);
  TEST(graph.IsRestricted(from, 0, 2, true /* isOutgoing */, {}), ());
  TEST(!graph.IsRestricted(from, 0, 1, true /* isOutgoing */, {}), ());
}

//  0---F0---1 * 0---F1---1
UNIT_TEST(RestrictionOnly_BansUTurn)
{
  IndexGraph graph;
  graph.Import({MakeJoint({{0 /* feature id */, 1 /* point id */}, {1, 0}})});

  auto const test = [&graph](uint32_t from, uint32_t to, bool viaIsFirstPoint)
  {
    RestrictionVec restrictionsNo;
    vector<RestrictionUTurn> noUTurns;
    ConvertRestrictionsOnlyToNo(graph, {{from, to}}, restrictionsNo, noUTurns);

    TEST(restrictionsNo.empty(), (restrictionsNo));
    TEST_EQUAL(noUTurns.size(), 1, ());
    TEST_EQUAL(noUTurns[0].m_featureId, from, ());
    TEST_EQUAL(noUTurns[0].m_viaIsFirstPoint, viaIsFirstPoint, ());
  };

  test(0, 1, false /* viaIsFirstPoint */);
  test(1, 0, true /* viaIsFirstPoint */);
}
}  // namespace restriction_test
