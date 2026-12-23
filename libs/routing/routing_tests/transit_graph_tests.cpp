#include "testing/testing.hpp"

#include "generator/feature_builder.hpp"
#include "generator/generator_tests_support/test_mwm_builder.hpp"

#include "routing/routing_tests/index_graph_tools.hpp"

#include "routing/fake_feature_ids.hpp"
#include "routing/routing_helpers.hpp"
#include "routing/transit_graph.hpp"
#include "routing/transit_world_graph.hpp"

#include "routing_common/pedestrian_model.hpp"

#include "indexer/classificator.hpp"

#include "platform/location.hpp"
#include "platform/platform_tests_support/scoped_dir.hpp"

#include "geometry/mercator.hpp"

#include "base/file_name_utils.hpp"

#include <algorithm>
#include <string_view>

namespace transit_graph_tests
{
namespace
{
struct Fixture
{
  explicit Fixture(std::string_view graphJson)
    : m_estimator(routing::EdgeEstimator::Create(routing::VehicleType::Pedestrian, 60, routing::SpeedKMpH(3), nullptr,
                                                 nullptr, nullptr))
  {
    m_data.DeserializeFromJson(graphJson, {});
  }

  Fixture()
    : Fixture(R"({
      "stops": [
        {"id": 1, "osm_id": "1", "line_ids": [1], "point": {"x": 0, "y": 0}},
        {"id": 2, "osm_id": "2", "line_ids": [1], "point": {"x": 0.001, "y": 0}},
        {"id": 3, "osm_id": "3", "line_ids": [1, 2], "point": {"x": 0.002, "y": 0}},
        {"id": 4, "osm_id": "4", "line_ids": [2], "point": {"x": 0.003, "y": 0}},
        {"id": 5, "osm_id": "5", "line_ids": [2, 3], "point": {"x": 0.004, "y": 0}},
        {"id": 6, "osm_id": "6", "line_ids": [3], "point": {"x": 0.005, "y": 0}}
      ],
      "edges": [
        {"stop1_id": 1, "stop2_id": 2, "weight": 120, "line_id": 1, "transfer": false},
        {"stop1_id": 2, "stop2_id": 3, "weight": 80, "line_id": 1, "transfer": false},
        {"stop1_id": 3, "stop2_id": 4, "weight": 40, "line_id": 4294967295, "transfer": true},
        {"stop1_id": 4, "stop2_id": 5, "weight": 100, "line_id": 2, "transfer": false},
        {"stop1_id": 3, "stop2_id": 5, "weight": 110, "line_id": 2, "transfer": false},
        {"stop1_id": 5, "stop2_id": 6, "weight": 90, "line_id": 3, "transfer": false}
      ],
      "gates": [{"osm_id": "10", "entrance": true, "exit": true, "weight": 60,
                  "stop_ids": [1], "point": {"x": 0, "y": 0}}],
      "lines": [
        {"id": 1, "interval": 60, "network_id": 1, "number": "1", "stop_ids": [1, 2, 3],
         "type": "subway", "color": "red"},
        {"id": 2, "interval": 91, "network_id": 1, "number": "2", "stop_ids": [3, 4, 5],
         "type": "subway", "color": "green"},
        {"id": 3, "interval": 0, "network_id": 1, "number": "3", "stop_ids": [5, 6],
         "type": "subway", "color": "blue"}
      ],
      "networks": [{"id": 1, "title": "Transit test"}]
    })")
  {
    routing::LatLonWithAltitude const roadPoint(mercator::ToLatLon({-0.00001, 0}));
    routing::FakeEnding ending;
    ending.m_originJunction = routing::LatLonWithAltitude(mercator::ToLatLon({0, 0}));
    ending.m_projections.emplace_back(routing::Segment(0, 0, 0, true), true, roadPoint, roadPoint, roadPoint);
    m_endings.emplace(m_data.GetGates().front().GetOsmId(), ending);
  }

  std::unique_ptr<routing::TransitGraph> MakeGraph(routing::NumMwmId mwmId = 0)
  {
    auto graph = std::make_unique<routing::TransitGraph>(mwmId, m_estimator);
    graph->Fill(m_data, m_endings);
    return graph;
  }

  std::unique_ptr<routing::TransitWorldGraph> MakeWorldGraph()
  {
    auto indexLoader = std::make_unique<routing_test::TestIndexGraphLoader>();
    auto transitLoader = std::make_unique<routing_test::TestTransitGraphLoader>();
    for (routing::NumMwmId mwmId : {0, 1})
    {
      indexLoader->AddGraph(mwmId, std::make_unique<routing::IndexGraph>());
      transitLoader->AddGraph(mwmId, MakeGraph(mwmId));
    }
    return std::make_unique<routing::TransitWorldGraph>(nullptr, std::move(indexLoader), std::move(transitLoader),
                                                        m_estimator);
  }

  routing::Segment Edge(routing::transit::StopId from, routing::transit::StopId to, routing::NumMwmId mwmId = 0) const
  {
    auto const & edges = m_data.GetEdges();
    for (size_t i = 0; i < edges.size(); ++i)
      if (edges[i].GetStop1Id() == from && edges[i].GetStop2Id() == to)
        return routing::Segment(mwmId, routing::FakeFeatureIds::kTransitGraphFeaturesStart + i, 0, true);
    TEST(false, ("Missing edge", from, to));
    return {};
  }

  std::shared_ptr<routing::EdgeEstimator> m_estimator;
  routing::transit::GraphData m_data;
  routing::TransitGraph::Endings m_endings;
};

routing::Segment Gate(routing::TransitGraph const & graph, bool isEntrance)
{
  routing::GateAccessesT accesses;
  graph.GetGatesNear({0, 0}, 100, isEntrance, accesses);
  TEST_EQUAL(accesses.size(), 1, ());
  for (auto const & segment : graph.GetFakeEdges(accesses.front().m_entrySegment, isEntrance))
    if (graph.FindGate(segment))
      return segment;
  TEST(false, ("Missing gate segment"));
  return {};
}
}  // namespace

UNIT_TEST(TransitGraph_GateMetadataPreservesTraversal)
{
  Fixture fixture;
  auto const graph = fixture.MakeGraph();
  auto world = fixture.MakeWorldGraph();
  for (bool const isEntrance : {true, false})
  {
    auto const segment = Gate(*graph, isEntrance);
    // A gate at its stop has identical endpoints in both directions.
    TEST_EQUAL(graph->GetJunction(segment, false), graph->GetJunction(segment, true), ());
    TEST_EQUAL(graph->FindGate(segment)->m_isEntrance, isEntrance, ());
    auto const info = world->GetTransitInfo(segment);
    TEST(info, ());
    TEST_EQUAL(info->GetGateSubway().m_isEntrance, isEntrance, ());
  }
}

UNIT_TEST(TransitWorldGraph_ETAIncludesBoardingWaits)
{
  Fixture fixture;
  auto const graph = fixture.MakeGraph();
  auto world = fixture.MakeWorldGraph();
  auto const gate = Gate(*graph, true);
  auto const ride1 = fixture.Edge(1, 2);
  auto const ride2 = fixture.Edge(2, 3);
  auto const transfer = fixture.Edge(3, 4);
  auto const ride3 = fixture.Edge(4, 5);
  auto const directChange = fixture.Edge(3, 5);
  auto const zeroWait = fixture.Edge(5, 6);
  TEST_EQUAL(world->CalculateETA(gate, ride1, 0), 150.0, ());
  TEST_EQUAL(world->CalculateETA(ride1, ride2, 0), 80.0, ());
  TEST_EQUAL(world->CalculateETA(ride2, transfer, 0), 40.0, ());
  TEST_EQUAL(world->CalculateETA(transfer, ride3, 0), 145.5, ());
  TEST_EQUAL(world->CalculateETA(ride2, directChange, 0), 155.5, ());
  TEST_EQUAL(world->CalculateETA(ride3, zeroWait, 0), 90.0, ());
  TEST_EQUAL(world->CalculateETAWithoutPenalty(ride1), 120.0, ());
  TEST_EQUAL(world->GetTransitInfo(ride1)->GetEdgeSubway().m_rideTimeSec, 120, ());

  fixture.m_estimator->SetTransitFactors(3.0, 300.0);
  TEST_EQUAL(world->CalculateETA(gate, ride1, 0), 150.0, ());
  TEST_EQUAL(world->CalculateETA(transfer, ride3, 0), 145.5, ());
  TEST_EQUAL(world->CalculateETA(ride3, zeroWait, 0), 90.0, ());
  auto const penalty =
      graph->GetTransferPenalty(graph->GetRideLineId(ride3), zeroWait, routing::EdgeEstimator::Purpose::Weight);
  TEST_EQUAL(penalty.GetWeight(), 300.0, ());
  TEST_EQUAL(penalty.GetTransitTime(), 300.0, ());
}

UNIT_TEST(TransitWorldGraph_FirstBoardingCanFavorAShortWalk)
{
  using namespace routing;
  Fixture fixture(R"({
    "stops": [
      {"id": 1, "osm_id": "1", "line_ids": [], "point": {"x": 0, "y": 0}},
      {"id": 2, "osm_id": "2", "line_ids": [1], "point": {"x": 0.001, "y": 0}},
      {"id": 3, "osm_id": "3", "line_ids": [1], "point": {"x": 0.004, "y": 0}},
      {"id": 4, "osm_id": "4", "line_ids": [1], "point": {"x": 0.007, "y": 0}},
      {"id": 5, "osm_id": "5", "line_ids": [], "point": {"x": 0.008, "y": 0}}
    ],
    "edges": [
      {"stop1_id": 1, "stop2_id": 2, "weight": 60, "line_id": 4294967295, "transfer": true},
      {"stop1_id": 2, "stop2_id": 3, "weight": 90, "line_id": 1, "transfer": false},
      {"stop1_id": 3, "stop2_id": 4, "weight": 90, "line_id": 1, "transfer": false},
      {"stop1_id": 2, "stop2_id": 4, "weight": 750, "line_id": 4294967295, "transfer": true},
      {"stop1_id": 4, "stop2_id": 5, "weight": 60, "line_id": 4294967295, "transfer": true}
    ],
    "lines": [
      {"id": 1, "interval": 900, "network_id": 1, "number": "1", "stop_ids": [2, 3, 4], "type": "bus", "color": "blue"}
    ],
    "networks": [{"id": 1, "title": "Transit test"}]
  })");
  auto world = fixture.MakeWorldGraph();
  auto const start = fixture.Edge(1, 2);
  auto const finish = fixture.Edge(4, 5);
  auto const from = MakeFakeEnding({start}, mercator::FromLatLon(world->GetPoint(start, false)), *world);
  auto const to = MakeFakeEnding({finish}, mercator::FromLatLon(world->GetPoint(finish, true)), *world);
  IndexGraphStarter starter(from, to, 0, false, *world);

  // The direct bus saves two minutes (450 s wait + 180 s ride versus 750 s walking).
  auto const check = [&](Segment const & expected)
  {
    std::vector<Segment> path;
    double cost = 0;
    TEST_EQUAL(routing_test::CalculateRoute(starter, path, cost), routing_test::AlgorithmForWorldGraph::Result::OK, ());
    TEST(std::find(path.begin(), path.end(), expected) != path.end(), (expected, path));
  };
  check(fixture.Edge(2, 4));
  fixture.m_estimator->SetTransitFactors(1.0, 0.0);
  check(fixture.Edge(2, 3));
}

UNIT_TEST(TransitWorldGraph_CrossMwmETAKeepsThePreviousLine)
{
  Fixture fixture;
  auto world = fixture.MakeWorldGraph();
  TEST_EQUAL(world->CalculateETA(fixture.Edge(1, 2, 1), fixture.Edge(2, 3), 0), 80.0, ());
  TEST_EQUAL(world->CalculateETA(fixture.Edge(2, 3, 1), fixture.Edge(3, 5), 0), 155.5, ());
}

UNIT_TEST(TransitStarter_PartialFerryKeepsBoardingPenalty)
{
  using namespace routing;

  classificator::Load();
  auto const path = base::JoinPath(GetPlatform().WritableDir(), "transit-partial-ferry");
  platform::tests_support::ScopedDirCleanup const directory(path);
  platform::LocalCountryFile mapFile(path, platform::CountryFile("TransitPartialFerry"), 0);
  {
    generator::tests_support::TestMwmBuilder builder(mapFile, feature::DataHeader::MapType::Country);
    auto const addRoad = [&](uint32_t type, std::vector<m2::PointD> const & points)
    {
      feature::FeatureBuilder feature;
      feature.AssignPoints(points);
      feature.SetLinear();
      feature.AddType(type);
      TEST(builder.Add(feature), (type));
    };
    addRoad(classif().GetTypeByPath({"highway", "residential"}), {{-0.001, 0}, {0, 0}});
    addRoad(classif().GetTypeByPath({"route", "ferry"}), {{0, 0}, {0.001, 0}});
  }

  auto estimator = EdgeEstimator::Create(VehicleType::Pedestrian, 60, SpeedKMpH(3), nullptr, nullptr, nullptr);
  auto geometry = std::make_shared<Geometry>(
      GeometryLoader::CreateFromFile(mapFile.GetPath(MapFileType::Map), std::make_shared<PedestrianModel>()));
  auto index = std::make_unique<IndexGraph>(std::move(geometry), estimator);
  uint32_t const ferryId = index->GetRoadGeometry(0).GetRoutingOptions().Has(RoutingOptions::Ferry) ? 0 : 1;
  uint32_t const roadId = 1 - ferryId;
  TEST(index->GetRoadGeometry(ferryId).GetRoutingOptions().Has(RoutingOptions::Ferry), ());

  NumMwmId constexpr kMwm = 0;
  Segment const road(kMwm, roadId, 0, true);
  Segment const ferry(kMwm, ferryId, 0, true);
  index->Import({routing_test::MakeJoint({{roadId, 1}, {ferryId, 0}})});
  auto const ferryEnding = MakeFakeEnding(ferry, {0.0005, 0}, *index);
  auto const gateEnding = MakeFakeEnding(road, {-0.0005, 0}, *index);

  transit::GraphData transitData;
  transitData.DeserializeFromJson(R"({
    "stops": [
      {"id": 1, "osm_id": "1", "line_ids": [], "point": {"x": -0.0005, "y": 0}},
      {"id": 2, "osm_id": "2", "line_ids": [], "point": {"x": 0.0005, "y": 0}}
    ],
    "edges": [],
    "gates": [
      {"osm_id": "10", "entrance": false, "exit": true, "weight": 10,
       "stop_ids": [1], "point": {"x": -0.0005, "y": 0}},
      {"osm_id": "20", "entrance": true, "exit": false, "weight": 10,
       "stop_ids": [2], "point": {"x": 0.0005, "y": 0}}
    ],
    "lines": [],
    "networks": []
  })",
                                  {});
  auto transitGraph = std::make_unique<TransitGraph>(kMwm, estimator);
  transitGraph->Fill(transitData, {{transitData.GetGates()[0].GetOsmId(), gateEnding},
                                   {transitData.GetGates()[1].GetOsmId(), ferryEnding}});
  auto const & gateParts = transitGraph->GetFake(road);
  TEST_EQUAL(gateParts.size(), 1, ());
  Segment const gatePart = *gateParts.begin();
  auto const & ferryGateParts = transitGraph->GetFake(ferry);
  TEST_EQUAL(ferryGateParts.size(), 1, ());
  Segment const ferryGatePart = *ferryGateParts.begin();

  auto indexLoader = std::make_unique<routing_test::TestIndexGraphLoader>();
  indexLoader->AddGraph(kMwm, std::move(index));
  auto transitLoader = std::make_unique<routing_test::TestTransitGraphLoader>();
  transitLoader->AddGraph(kMwm, std::move(transitGraph));
  TransitWorldGraph world(nullptr, std::move(indexLoader), std::move(transitLoader), estimator);
  FakeEnding start;
  start.m_originJunction = world.GetJunction(gatePart, false);
  IndexGraphStarter starter(start, ferryEnding, 0, false, world);
  IndexGraphStarter::EdgeListT edges;
  starter.GetEdgesList(gatePart, true, edges);
  auto const forward = std::ranges::find_if(edges, [&](SegmentEdge const & edge)
  {
    auto target = edge.GetTarget();
    return IndexGraphStarter::IsFakeSegment(target) && starter.ConvertToReal(target) && target == ferry;
  });
  TEST(forward != edges.end(), ());
  auto const partial = forward->GetTarget();
  auto const partialSeconds = starter.CalcSegmentWeight(partial, EdgeEstimator::Purpose::Weight).GetWeight();
  auto const penalty = estimator->GetFerryLandingPenalty(EdgeEstimator::Purpose::Weight);
  TEST_GREATER(penalty, 0.0, ());
  auto const expected = partialSeconds + penalty;
  TEST_ALMOST_EQUAL_ABS(forward->GetWeight().GetWeight(), expected, 1e-6, ());
  auto const toFerryGate =
      std::ranges::find_if(edges, [&](auto const & edge) { return edge.GetTarget() == ferryGatePart; });
  TEST(toFerryGate != edges.end(), ());
  TEST_ALMOST_EQUAL_ABS(toFerryGate->GetWeight().GetWeight(), expected, 1e-6, ());

  for (auto const & target : {partial, ferryGatePart})
  {
    starter.GetEdgesList(target, false, edges);
    auto const backward = std::ranges::find_if(edges, [&](auto const & edge) { return edge.GetTarget() == gatePart; });
    TEST(backward != edges.end(), ());
    TEST_ALMOST_EQUAL_ABS(backward->GetWeight().GetWeight(), expected, 1e-6, ());
  }
}

UNIT_TEST(TransitStarter_ETAIncludesWaitAfterFakeConnection)
{
  Fixture fixture;
  auto world = fixture.MakeWorldGraph();
  routing::FakeEnding ending;
  auto const ride = fixture.Edge(1, 2);
  ending.m_originJunction = world->GetJunction(ride, false);
  routing::IndexGraphStarter starter(ending, ending, 0, false, *world);
  TEST_EQUAL(starter.CalculateETA(starter.GetStartSegment(), ride, 0), 150.0, ());
}

UNIT_TEST(TransitWorldGraph_StationWalkingUsesAlternativeFactors)
{
  using Purpose = routing::EdgeEstimator::Purpose;
  Fixture fixture;
  auto const graph = fixture.MakeGraph();
  auto world = fixture.MakeWorldGraph();
  std::vector<routing::Segment> walking = {Gate(*graph, true), Gate(*graph, false), fixture.Edge(3, 4)};
  for (bool const isEntrance : {true, false})
  {
    routing::GateAccessesT accesses;
    graph->GetGatesNear({0, 0}, 100, isEntrance, accesses);
    TEST_EQUAL(accesses.size(), 1, ());
    auto const projection = accesses.front().m_entrySegment;
    walking.push_back(projection);
    double const physicalTime =
        fixture.m_estimator->CalcOffroad(graph->GetJunction(projection, false).GetLatLon(),
                                         graph->GetJunction(projection, true).GetLatLon(), Purpose::ETA);
    TEST_EQUAL(world->CalcSegmentWeight(projection, Purpose::ETA).GetWeight(), physicalTime, ());
  }

  for (double const factor : {3.0, 1.0})
  {
    fixture.m_estimator->SetTransitFactors(factor, 300.0);
    for (auto const & segment : walking)
    {
      auto const eta = world->CalcSegmentWeight(segment, Purpose::ETA);
      auto const weight = world->CalcSegmentWeight(segment, Purpose::Weight);
      TEST_EQUAL(weight.GetWeight(), factor * eta.GetWeight(), (segment));
      TEST_EQUAL(weight.GetTransitTime(), 0.0, (segment));
      TEST_EQUAL(eta.GetTransitTime(), 0.0, (segment));
    }
    auto const ride = world->CalcSegmentWeight(fixture.Edge(2, 3), Purpose::Weight);
    TEST_EQUAL(ride.GetWeight(), 80.0, ());
    TEST_EQUAL(ride.GetTransitTime(), 80.0, ());
    TEST_EQUAL(world->CalculateETAWithoutPenalty(fixture.Edge(3, 4)), 40.0, ());
  }
}

UNIT_TEST(TransitWorldGraph_StationWalkingCountsTowardBudget)
{
  using Purpose = routing::EdgeEstimator::Purpose;
  // The documented walking budget is 50 minutes for a trip of zero straight-line distance.
  double constexpr kWalkingBudgetSec = 50 * 60;
  double constexpr kBoundarySlackSec = 1;
  Fixture fixture;
  auto const graph = fixture.MakeGraph();
  auto world = fixture.MakeWorldGraph();
  TEST(world->CheckLength(routing::RouteWeight(kWalkingBudgetSec), 0), ());
  for (bool const alternative : {false, true})
  {
    if (alternative)
      fixture.m_estimator->SetTransitFactors(3.0, 300.0);
    auto const boarding =
        graph->GetTransferPenalty(routing::transit::kInvalidLineId, fixture.Edge(1, 2), Purpose::Weight);
    TEST(world->CheckLength(routing::RouteWeight(kWalkingBudgetSec) + boarding, 0), (alternative));
    for (auto const & segment : {Gate(*graph, true), Gate(*graph, false), fixture.Edge(3, 4)})
    {
      auto const walking = world->CalcSegmentWeight(segment, Purpose::Weight);
      auto const belowBudget = ((kWalkingBudgetSec - kBoundarySlackSec) / walking.GetWeight()) * walking;
      auto const aboveBudget = ((kWalkingBudgetSec + kBoundarySlackSec) / walking.GetWeight()) * walking;
      TEST(world->CheckLength(belowBudget, 0), (segment, alternative));
      TEST(!world->CheckLength(aboveBudget, 0), (segment, alternative));
      TEST(world->CheckLength(aboveBudget, 1000 /* startToFinishDistanceM */), (segment, alternative));
    }
  }
  auto const ride = world->CalcSegmentWeight(fixture.Edge(1, 2), Purpose::Weight);
  TEST(world->CheckLength(((kWalkingBudgetSec + kBoundarySlackSec) / ride.GetWeight()) * ride, 0), ());
}

UNIT_TEST(TransitWorldGraph_StationConnectionsHaveSymmetricSearchWeights)
{
  Fixture fixture;
  auto const graph = fixture.MakeGraph();
  auto world = fixture.MakeWorldGraph();
  auto const checkConnection = [&](routing::Segment const & from, routing::Segment const & to, double expected)
  {
    for (bool const isOutgoing : {true, false})
    {
      routing::WorldGraph::SegmentEdgeListT edges;
      routing::astar::VertexData const vertex(isOutgoing ? from : to, routing::RouteWeight(0));
      world->GetEdgeList(vertex, isOutgoing, false, false, edges);
      auto const target = isOutgoing ? to : from;
      auto const it =
          std::find_if(edges.begin(), edges.end(), [&](auto const & edge) { return edge.GetTarget() == target; });
      TEST(it != edges.end(), (from, to));
      TEST_EQUAL(it->GetWeight().GetWeight(), expected, (from, to, isOutgoing));
    }
  };
  // The primary route discourages additional boardings, including after walking between stops.
  // Staying on the same line costs just the ride time.
  checkConnection(Gate(*graph, true), fixture.Edge(1, 2), 150.0 + 150.0);
  checkConnection(fixture.Edge(1, 2), fixture.Edge(2, 3), 80.0);
  checkConnection(fixture.Edge(2, 3), fixture.Edge(3, 5), 155.5 + 150.0);
  checkConnection(fixture.Edge(3, 4), fixture.Edge(4, 5), 145.5 + 150.0);

  fixture.m_estimator->SetTransitFactors(3.0, 300.0);
  checkConnection(fixture.Edge(2, 3), fixture.Edge(3, 4), 120.0);
  checkConnection(fixture.Edge(3, 4), fixture.Edge(4, 5), 145.5 + 300.0);
  checkConnection(Gate(*graph, true), fixture.Edge(1, 2), 150.0 + 300.0);
}

UNIT_TEST(TransitRoute_BoardingWaitPrecedesRideProgress)
{
  for (double const waitSec : {0.0, 30.0, 45.5, 600.0})
  {
    std::vector<m2::PointD> const points = {{0, 0}, {0, 0}, {0.01, 0}, {0.01, 0}};
    std::vector<routing::RouteSegment> segments;
    for (size_t i = 0; i < 3; ++i)
    {
      auto const segment =
          i == 1 ? routing::Segment(0, routing::FakeFeatureIds::kTransitGraphFeaturesStart, 0, true)
                 : routing::Segment(routing::kFakeNumMwmId, routing::FakeFeatureIds::kIndexGraphStarterId, i, true);
      segments.emplace_back(segment, routing::turns::TurnItem(), geometry::PointWithAltitude(points[i + 1], 0),
                            routing::RouteSegment::RoadNameInfo());
    }
    segments[1].SetTransitInfo(std::make_unique<routing::TransitInfo>(
        routing::transit::Edge(1, 2, 120, 1, false, std::vector<routing::transit::ShapeId>{})));
    routing::FillSegmentInfo({0, 120 + waitSec, 120 + waitSec}, segments);
    routing::Route route;
    route.SetRoutingSettings(routing::GetRoutingSettings(routing::VehicleType::Transit));
    route.SetGeometry(points.begin(), points.end());
    route.SetRouteSegments(std::move(segments));
    route.SetSubroutes(std::vector<routing::Route::SubrouteAttrs>{
        {geometry::PointWithAltitude(points.front(), 0), geometry::PointWithAltitude(points.back(), 0), 0, 3}});
    TEST_EQUAL(route.GetTotalTimeSec(), 120.0 + waitSec, ());
    TEST_EQUAL(route.GetCurrentTimeToEndSec(), 120.0 + waitSec, ());
    location::GpsInfo gps;
    gps.m_latitude = 0;
    gps.m_longitude = 0;
    gps.m_horizontalAccuracy = 1;
    TEST(route.MoveIterator(gps), ());
    TEST_EQUAL(route.GetCurrentTimeToEndSec(), 120.0 + waitSec, ());
    double constexpr kDepartureProgressFraction = 1e-6;
    gps.m_longitude = points[2].x * kDepartureProgressFraction;
    TEST(route.MoveIterator(gps), ());
    TEST_GREATER(route.GetCurrentDistanceFromBeginMeters(), 0.0, ());
    TEST_ALMOST_EQUAL_ABS(route.GetCurrentTimeToEndSec(), 120.0 * (1.0 - kDepartureProgressFraction), 1e-5, ());
    gps.m_longitude = 0.005;
    TEST(route.MoveIterator(gps), ());
    TEST_ALMOST_EQUAL_ABS(route.GetCurrentTimeToEndSec(), 60.0, 1e-5, ());
    gps.m_longitude = 0.01;
    TEST(route.MoveIterator(gps), ());
    TEST_ALMOST_EQUAL_ABS(route.GetCurrentTimeToEndSec(), 0.0, 1e-5, ());
  }
}
}  // namespace transit_graph_tests
