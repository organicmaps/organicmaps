#include "testing/testing.hpp"

#include "routing/base/astar_algorithm.hpp"
#include "routing/base/astar_graph.hpp"
#include "routing/base/routing_result.hpp"

#include "routing/route_weight.hpp"

#include "routing/routing_tests/routing_algorithm.hpp"

#include "base/cancellable.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace astar_algorithm_test
{
using namespace routing;
using namespace routing_test;
using namespace std;

using Algorithm = AStarAlgorithm<uint32_t, SimpleEdge, double>;

void TestAStar(UndirectedGraph & graph, vector<unsigned> const & expectedRoute, double const & expectedDistance)
{
  Algorithm algo;

  Algorithm::ParamsForTests<> params(graph, 0u /* startVertex */, 4u /* finishVertex */);

  RoutingResult<unsigned /* Vertex */, double /* Weight */> actualRoute;
  TEST_EQUAL(Algorithm::Result::OK, algo.FindPath(params, actualRoute), ());
  TEST_EQUAL(expectedRoute, actualRoute.m_path, ());
  TEST_ALMOST_EQUAL_ULPS(expectedDistance, actualRoute.m_distance, ());

  actualRoute.m_path.clear();
  TEST_EQUAL(Algorithm::Result::OK, algo.FindPathBidirectional(params, actualRoute), ());
  TEST_EQUAL(expectedRoute, actualRoute.m_path, ());
  TEST_ALMOST_EQUAL_ULPS(expectedDistance, actualRoute.m_distance, ());
}

UNIT_TEST(AStarAlgorithm_Sample)
{
  UndirectedGraph graph;

  // Inserts edges in a format: <source, target, weight>.
  graph.AddEdge(0, 1, 10);
  graph.AddEdge(1, 2, 5);
  graph.AddEdge(2, 3, 5);
  graph.AddEdge(2, 4, 10);
  graph.AddEdge(3, 4, 3);

  vector<unsigned> const expectedRoute = {0, 1, 2, 3, 4};

  TestAStar(graph, expectedRoute, 23);
}

UNIT_TEST(AStarAlgorithm_ImprovedPathAndContextReuse)
{
  UndirectedGraph graph;
  graph.AddEdge(0, 1, 10);
  graph.AddEdge(0, 2, 1);
  graph.AddEdge(2, 1, 2);
  graph.AddEdge(1, 3, 1);
  graph.AddEdge(4, 5, 1);

  Algorithm algo;
  Algorithm::Context context(graph);
  vector<unsigned> visited;
  auto const visit = [&](unsigned v)
  {
    visited.push_back(v);
    return true;
  };
  algo.PropagateWave(graph, 0, visit, context);
  // The stale entry for 1 must neither expand again nor overwrite its improved predecessor.
  TEST_EQUAL(visited, (vector<unsigned>{0, 2, 1, 3}), ());
  vector<unsigned> path;
  context.ReconstructPath(3, path);
  TEST_EQUAL(path, visited, ());
  TEST_EQUAL(context.GetDistance(3), 4.0, ());
  TEST(!context.FindParent(0), ());

  algo.PropagateWave(graph, 4, visit, context);
  TEST(!context.FindParent(3), ());
  TEST_EQUAL(context.GetDistance(3), GetAStarWeightMax<double>(), ());
  context.ReconstructPath(5, path);
  TEST_EQUAL(path, (vector<unsigned>{4, 5}), ());
}

UNIT_TEST(AStarAlgorithm_ImprovePathAfterGrowth)
{
  // The direct edge queues the destination first. The cheaper path replaces
  // its distance and parent after the search has visited thousands of vertices.
  uint32_t constexpr finish = 10000;
  UndirectedGraph graph;
  graph.AddEdge(0, finish, finish + 1);
  for (uint32_t i = 0; i < finish; ++i)
    graph.AddEdge(i, i + 1, 1);

  Algorithm::ParamsForTests<> params(graph, 0, finish);
  RoutingResult<uint32_t, double> result;
  auto const status = Algorithm().FindPath(params, result);
  TEST_EQUAL(status, Algorithm::Result::OK, ());
  TEST_EQUAL(result.m_distance, finish, ());
  TEST_EQUAL(result.m_path.size(), finish + 1, ());
  for (uint32_t i = 0; i <= finish; ++i)
    TEST_EQUAL(result.m_path[i], i, ());

  // Both waves must contribute to the same path when they meet in the middle.
  set<uint32_t> targets;
  auto visit = [&](uint32_t, uint32_t target) { targets.insert(target); };
  base::Cancellable cancellable;
  Algorithm::Params<decltype(visit)> bidirectional(graph, 0, finish, cancellable, std::move(visit));
  RoutingResult<uint32_t, double> joined;
  auto const joinedStatus = Algorithm().FindPathBidirectional(bidirectional, joined);
  TEST_EQUAL(joinedStatus, Algorithm::Result::OK, ());
  TEST_EQUAL(targets, (set<uint32_t>{0, finish}), ());
  TEST_EQUAL(joined.m_path, result.m_path, ());
  TEST_EQUAL(joined.m_distance, result.m_distance, ());
}

UNIT_TEST(RouteWeight_HalfSecondTransitTime)
{
  RouteWeight const ride(3600.0, 0, 0, 3600.0);
  RouteWeight const wait(45.5, 0, 0, 45.5);
  auto const total = ride + wait;
  TEST_EQUAL(total.GetTransitTime(), 3645.5, ());
  TEST_LESS(total, RouteWeight(3645.5, 0, 0, 3645.0), ());
}

UNIT_TEST(AStarAlgorithm_BidirectionalMultipleRoutesAfterQueueExhaustion)
{
  UndirectedGraph graph;

  // The forward wave exhausts this small graph before the periodic direction switch. The backward wave must still
  // run after the first route is emitted to discover the second route.
  graph.AddEdge(0, 1, 1);
  graph.AddEdge(1, 4, 1);
  graph.AddEdge(0, 2, 1);
  graph.AddEdge(2, 3, 1);
  graph.AddEdge(3, 4, 1);

  Algorithm algo;
  Algorithm::ParamsForTests<> params(graph, 0u /* startVertex */, 4u /* finishVertex */);

  set<vector<unsigned>> routes;
  auto const result = algo.FindPathBidirectionalEx(params, [&routes](RoutingResult<unsigned, double> && route)
  {
    // Different meeting points may reconstruct the same route.
    routes.insert(std::move(route.m_path));
    return routes.size() == 2;
  });

  TEST_EQUAL(result, Algorithm::Result::OK, ());
  TEST_EQUAL(routes, (set<vector<unsigned>>{{0, 1, 4}, {0, 2, 3, 4}}), ());

  routes.clear();
  auto const exhaustiveResult = algo.FindPathBidirectionalEx(params, [&routes](RoutingResult<unsigned, double> && route)
  {
    routes.insert(std::move(route.m_path));
    return false;
  });
  TEST_EQUAL(exhaustiveResult, Algorithm::Result::OK, ());
  TEST_EQUAL(routes, (set<vector<unsigned>>{{0, 1, 4}, {0, 2, 3, 4}}), ());
}

UNIT_TEST(AStarAlgorithm_OnlyBackwardReachesFinal)
{
  uint32_t constexpr kFinish = 4;

  // Like in LeapsGraph, only the backward wave has the edges to the finish.
  struct Graph : public UndirectedGraph
  {
    void GetOutgoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & adj) override
    {
      UndirectedGraph::GetOutgoingEdgesList(data, adj);
      adj.erase_if([](auto const & edge) { return edge.GetTarget() == kFinish; });
    }
  };

  Graph graph;
  graph.AddEdge(0, 1, 1);
  graph.AddEdge(1, 2, 1);
  graph.AddEdge(3, kFinish, 1);

  Algorithm::ParamsForTests<> params(graph, 0u /* startVertex */, kFinish);

  RoutingResult<uint32_t, double> result;
  TEST_EQUAL(Algorithm().FindPathBidirectional(params, result), Algorithm::Result::NoPath, ());

  // Both edges to the finish are added in the same backward step: the best one is taken.
  graph.AddEdge(1, kFinish, 5);
  graph.AddEdge(2, kFinish, 1);
  TEST_EQUAL(Algorithm().FindPathBidirectional(params, result), Algorithm::Result::OK, ());
  TEST_EQUAL(result.m_path, (vector<uint32_t>{0, 1, 2, kFinish}), ());
  TEST_EQUAL(result.m_distance, 3.0, ());
}

UNIT_TEST(AStarAlgorithm_CheckLength)
{
  UndirectedGraph graph;

  // Inserts edges in a format: <source, target, weight>.
  graph.AddEdge(0, 1, 10);
  graph.AddEdge(1, 2, 5);
  graph.AddEdge(2, 3, 5);
  graph.AddEdge(2, 4, 10);
  graph.AddEdge(3, 4, 3);

  auto checkLength = [](double weight) { return weight < 23; };
  Algorithm algo;
  Algorithm::ParamsForTests<decltype(checkLength)> params(graph, 0u /* startVertex */, 4u /* finishVertex */,
                                                          std::move(checkLength));

  RoutingResult<unsigned /* Vertex */, double /* Weight */> routingResult;
  Algorithm::Result result = algo.FindPath(params, routingResult);
  // Best route weight is 23 so we expect to find no route with restriction |weight < 23|.
  TEST_EQUAL(result, Algorithm::Result::NoPath, ());

  routingResult = {};
  result = algo.FindPathBidirectional(params, routingResult);
  // Best route weight is 23 so we expect to find no route with restriction |weight < 23|.
  TEST_EQUAL(result, Algorithm::Result::NoPath, ());
}

// The waves meet after the periodic switch: each part of the path is within the limit, but not the whole path.
UNIT_TEST(AStarAlgorithm_CheckLengthOfJoinedWaves)
{
  uint32_t constexpr kFinish = 200;
  UndirectedGraph graph;
  for (uint32_t i = 0; i < kFinish; ++i)
    graph.AddEdge(i, i + 1, 1);

  for (double const limit : {kFinish - 1, kFinish})
  {
    auto checkLength = [limit](double weight) { return weight <= limit; };
    Algorithm::ParamsForTests<decltype(checkLength)> params(graph, 0u /* startVertex */, kFinish,
                                                            std::move(checkLength));
    auto const expected = limit < kFinish ? Algorithm::Result::NoPath : Algorithm::Result::OK;

    RoutingResult<uint32_t, double> result;
    TEST_EQUAL(Algorithm().FindPath(params, result), expected, (limit));
    TEST_EQUAL(Algorithm().FindPathBidirectional(params, result), expected, (limit));
  }
}

struct WeightedEdge
{
  WeightedEdge() = default;  // needed for buffer_vector only
  WeightedEdge(uint32_t to, RouteWeight const & weight) : m_to(to), m_weight(weight) {}

  uint32_t GetTarget() const { return m_to; }
  RouteWeight const & GetWeight() const { return m_weight; }

  uint32_t m_to = 0;
  RouteWeight m_weight;
};

/// 0 --- 255 walks of 10 s --- A === ride of 1800 s === B --- 127 walks of 20 s --- Finish
///                             |                       |
///                             +-- 700 s -- X -- 700 s -+
///
/// The numbers of the walks are chosen for the switch period of the waves in FindPathBidirectional():
/// 1. The backward wave visits B, so A gets the label of the ride. X is still in the queue.
/// 2. The forward wave comes to A, and the path with the ride is accepted.
/// 3. The backward wave visits X, so A gets the cheaper label of the walks.
class RideOrWalkGraph : public AStarGraph<uint32_t, WeightedEdge, RouteWeight>
{
public:
  static uint32_t constexpr kA = 255, kX = kA + 1, kB = kX + 1, kFinish = kB + 127;
  static double constexpr kRideS = 1800;
  /// Of the path with the ride.
  static double constexpr kWalkingS = 255 * 10 + 127 * 20;

  RideOrWalkGraph()
  {
    for (uint32_t i = 0; i < kA; ++i)
      AddEdge(i, i + 1, RouteWeight(10));
    AddEdge(kA, kB, RouteWeight(kRideS, 0, 0, kRideS /* transitTime */));
    AddEdge(kA, kX, RouteWeight(700));
    AddEdge(kX, kB, RouteWeight(700));
    for (uint32_t i = kB; i < kFinish; ++i)
      AddEdge(i, i + 1, RouteWeight(20));
  }

  /// The path with the ride, and its own weight.
  void TestAcceptedPath(RoutingResult<uint32_t, RouteWeight> const & result) const
  {
    TEST_EQUAL(result.m_distance, RouteWeight(kWalkingS + kRideS, 0, 0, kRideS /* transitTime */), ());
    // All the vertices except X.
    TEST_EQUAL(std::ranges::count(result.m_path, kX), 0, ());
    TEST_EQUAL(result.m_path.size(), kFinish, ());
  }

  // AStarGraph overrides:
  void GetIngoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & edges) override
  {
    edges = m_edges[data.m_vertex];
  }
  void GetOutgoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & edges) override
  {
    edges = m_edges[data.m_vertex];
  }
  Weight HeuristicCostEstimate(Vertex const &, Vertex const &) override { return Weight(0.0); }
  Weight GetAStarWeightEpsilon() override { return Weight(1e-6); }

private:
  void AddEdge(Vertex u, Vertex v, Weight const & weight)
  {
    m_edges[u].emplace_back(v, weight);
    m_edges[v].emplace_back(u, weight);
  }

  std::map<Vertex, EdgeListT> m_edges;
};

// The cheaper join of the waves is over the length limit. The accepted path must not get its vertices.
UNIT_TEST(AStarAlgorithm_AcceptedPathAfterJoinOverLengthLimit)
{
  using Search = AStarAlgorithm<uint32_t, WeightedEdge, RouteWeight>;

  // Like the walking limit of the transit routes: the rides are not counted. Two walks instead of the ride are over it.
  double constexpr kLimit = RideOrWalkGraph::kWalkingS + 1000;
  auto checkLength = [](RouteWeight const & w) { return w.GetWeight() - w.GetTransitTime() <= kLimit; };

  RideOrWalkGraph graph;
  Search::ParamsForTests<decltype(checkLength)> params(graph, 0u /* startVertex */, RideOrWalkGraph::kFinish,
                                                       std::move(checkLength));
  RoutingResult<uint32_t, RouteWeight> result;
  TEST_EQUAL(Search().FindPathBidirectional(params, result), Search::Result::OK, ());
  graph.TestAcceptedPath(result);
}

// The cheaper join of the waves is not connectible, like with a turn restriction at the meeting vertex.
UNIT_TEST(AStarAlgorithm_AcceptedPathAfterNotConnectibleJoin)
{
  using Search = AStarAlgorithm<uint32_t, WeightedEdge, RouteWeight>;

  // The backward wave, which came to A from X, can't be joined in A and can't go on from it.
  struct Graph : public RideOrWalkGraph
  {
    Parents * m_backward = nullptr;

    bool IsRestricted() const
    {
      auto const * parent = m_backward->FindParent(kA);
      return parent && *parent == kX;
    }

    void SetAStarParents(bool forward, Parents & parents) override
    {
      if (!forward)
        m_backward = &parents;
    }
    bool AreWavesConnectible(Parents &, Vertex const & common, Parents &) override
    {
      return common != kA || !IsRestricted();
    }
    void GetIngoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & edges) override
    {
      RideOrWalkGraph::GetIngoingEdgesList(data, edges);
      if (data.m_vertex == kA && IsRestricted())
        edges.erase_if([](WeightedEdge const & edge) { return edge.GetTarget() == kA - 1; });
    }
  };

  Graph graph;
  Search::ParamsForTests<> params(graph, 0u /* startVertex */, RideOrWalkGraph::kFinish);
  RoutingResult<uint32_t, RouteWeight> result;
  TEST_EQUAL(Search().FindPathBidirectional(params, result), Search::Result::OK, ());
  graph.TestAcceptedPath(result);
}

UNIT_TEST(AdjustRoute)
{
  UndirectedGraph graph;

  for (unsigned int i = 0; i < 5; ++i)
    graph.AddEdge(i /* from */, i + 1 /* to */, 1 /* weight */);

  graph.AddEdge(6, 0, 1);
  graph.AddEdge(6, 1, 1);
  graph.AddEdge(6, 2, 1);

  // Each edge contains {vertexId, weight}.
  vector<SimpleEdge> const prevRoute = {{0, 0}, {1, 1}, {2, 1}, {3, 1}, {4, 1}, {5, 1}};

  auto checkLength = [](double weight) { return weight <= 1.0; };
  Algorithm algo;
  Algorithm::ParamsForTests<decltype(checkLength)> params(graph, 6 /* startVertex */, {} /* finishVertex */,
                                                          std::move(checkLength));

  RoutingResult<unsigned /* Vertex */, double /* Weight */> result;
  auto const code = algo.AdjustRoute(params, prevRoute, result);

  vector<unsigned> const expectedRoute = {6, 2, 3, 4, 5};
  TEST_EQUAL(code, Algorithm::Result::OK, ());
  TEST_EQUAL(result.m_path, expectedRoute, ());
  TEST_EQUAL(result.m_distance, 4.0, ());
}

UNIT_TEST(AdjustRouteNoPath)
{
  UndirectedGraph graph;

  for (unsigned int i = 0; i < 5; ++i)
    graph.AddEdge(i /* from */, i + 1 /* to */, 1 /* weight */);

  // Each edge contains {vertexId, weight}.
  vector<SimpleEdge> const prevRoute = {{0, 0}, {1, 1}, {2, 1}, {3, 1}, {4, 1}, {5, 1}};

  auto checkLength = [](double weight) { return weight <= 1.0; };
  Algorithm algo;
  Algorithm::ParamsForTests<decltype(checkLength)> params(graph, 6 /* startVertex */, {} /* finishVertex */,
                                                          std::move(checkLength));
  RoutingResult<unsigned /* Vertex */, double /* Weight */> result;
  auto const code = algo.AdjustRoute(params, prevRoute, result);

  TEST_EQUAL(code, Algorithm::Result::NoPath, ());
  TEST(result.m_path.empty(), ());
}

UNIT_TEST(AdjustRouteOutOfLimit)
{
  UndirectedGraph graph;

  for (unsigned int i = 0; i < 5; ++i)
    graph.AddEdge(i /* from */, i + 1 /* to */, 1 /* weight */);

  graph.AddEdge(6, 2, 2);

  // Each edge contains {vertexId, weight}.
  vector<SimpleEdge> const prevRoute = {{0, 0}, {1, 1}, {2, 1}, {3, 1}, {4, 1}, {5, 1}};

  auto checkLength = [](double weight) { return weight <= 1.0; };
  Algorithm algo;
  Algorithm::ParamsForTests<decltype(checkLength)> params(graph, 6 /* startVertex */, {} /* finishVertex */,
                                                          std::move(checkLength));

  RoutingResult<unsigned /* Vertex */, double /* Weight */> result;
  auto const code = algo.AdjustRoute(params, prevRoute, result);

  TEST_EQUAL(code, Algorithm::Result::NoPath, ());
  TEST(result.m_path.empty(), ());
}
}  // namespace astar_algorithm_test
