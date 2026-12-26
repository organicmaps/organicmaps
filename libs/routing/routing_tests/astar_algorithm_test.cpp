#include "testing/testing.hpp"

#include "routing/base/astar_algorithm.hpp"
#include "routing/base/astar_graph.hpp"
#include "routing/base/astar_search_tree.hpp"
#include "routing/base/astar_spill_file.hpp"
#include "routing/base/astar_spill_log.hpp"
#include "routing/base/routing_result.hpp"

#include "routing/joint_segment.hpp"
#include "routing/route_weight.hpp"
#include "routing/segment.hpp"

#include "routing/routing_tests/routing_algorithm.hpp"

#include "base/cancellable.hpp"
#include "base/exception.hpp"
#include "base/scope_guard.hpp"

#include "std/target_os.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <limits>
#include <optional>
#include <random>
#include <set>
#include <utility>
#include <vector>

#ifndef OMIM_OS_WINDOWS
#include <sys/resource.h>
#include <unistd.h>
#endif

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

  actualRoute.m_path.clear();
  UndirectedGraph backwardGraph = graph;
  params.m_forwardGraphs = {&graph};
  params.m_backwardGraphs = {&backwardGraph};
  TEST_EQUAL(Algorithm::Result::OK, algo.FindPathBidirectional(params, actualRoute), ());
  TEST_EQUAL(expectedRoute, actualRoute.m_path, ());
  TEST_ALMOST_EQUAL_ULPS(expectedDistance, actualRoute.m_distance, ());
}

// A grid with random weights of edges, which are not less than the distances.
class RandomGrid : public UndirectedGraph
{
public:
  RandomGrid(uint32_t size, uint32_t seed) : m_size(size)
  {
    mt19937 rng(seed);
    uniform_real_distribution<double> weight(1.0, 3.0);
    for (uint32_t y = 0; y < size; ++y)
    {
      for (uint32_t x = 0; x < size; ++x)
      {
        if (x + 1 < size)
          AddEdge(GetVertex(x, y), GetVertex(x + 1, y), weight(rng));
        if (y + 1 < size)
          AddEdge(GetVertex(x, y), GetVertex(x, y + 1), weight(rng));
      }
    }
  }

  uint32_t GetVertex(uint32_t x, uint32_t y) const { return y * m_size + x; }

  double HeuristicCostEstimate(Vertex const & v, Vertex const & w) override
  {
    return hypot(static_cast<double>(v % m_size) - (w % m_size), static_cast<double>(v / m_size) - (w / m_size));
  }

  // Turn restrictions need the parents of an expanded vertex, so each thread should have the tree of its wave.
  void SetAStarParents(bool /* forward */, Parents & parents) override { m_parents = &parents; }
  void DropAStarParents() override { m_parents = nullptr; }

  void GetOutgoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & adj) override
  {
    CHECK(m_parents && m_parents->FindDistance(data.m_vertex), (data.m_vertex));
    UndirectedGraph::GetOutgoingEdgesList(data, adj);
  }

  void GetIngoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & adj) override
  {
    CHECK(m_parents && m_parents->FindDistance(data.m_vertex), (data.m_vertex));
    UndirectedGraph::GetIngoingEdgesList(data, adj);
  }

private:
  uint32_t const m_size;
  Parents const * m_parents = nullptr;
};

// The graphs of the search threads, |graph| belongs to the calling one.
template <typename Grid>
class ThreadGraphs
{
public:
  ThreadGraphs(Grid & graph, size_t threadsPerWave) : m_copies(2 * threadsPerWave - 1, graph)
  {
    m_forward.push_back(&graph);
    for (size_t i = 0; i < m_copies.size(); ++i)
      (i < threadsPerWave ? m_backward : m_forward).push_back(&m_copies[i]);
  }

  template <typename Params>
  void SetTo(Params & params) const
  {
    params.m_forwardGraphs = m_forward;
    params.m_backwardGraphs = m_backward;
  }

private:
  vector<Grid> m_copies;
  vector<Algorithm::Graph *> m_forward, m_backward;
};

UNIT_TEST(AStarAlgorithm_Threads)
{
  uint32_t constexpr kSize = 80;
  for (uint32_t seed = 0; seed < 3; ++seed)
  {
    RandomGrid graph(kSize, seed);
    ThreadGraphs const twoThreads(graph, 1), sixThreads(graph, 3);
    mt19937 rng(seed);
    for (int i = 0; i < 10; ++i)
    {
      Algorithm::ParamsForTests<> params(graph, rng() % (kSize * kSize), rng() % (kSize * kSize));
      RoutingResult<uint32_t, double> expected;
      TEST_EQUAL(Algorithm().FindPath(params, expected), Algorithm::Result::OK, ());

      for (auto const * graphs : {&twoThreads, &sixThreads})
      {
        graphs->SetTo(params);
        RoutingResult<uint32_t, double> actual, repeated;
        TEST_EQUAL(Algorithm().FindPathBidirectional(params, actual), Algorithm::Result::OK, ());
        TEST_EQUAL(actual.m_path, expected.m_path, (seed, i));
        TEST_ALMOST_EQUAL_ABS(actual.m_distance, expected.m_distance, 1e-6, (seed, i));

        // The result doesn't depend on the scheduling of the threads.
        TEST_EQUAL(Algorithm().FindPathBidirectional(params, repeated), Algorithm::Result::OK, ());
        TEST_EQUAL(actual.m_path, repeated.m_path, (seed, i));
        TEST(actual.m_distance == repeated.m_distance, (seed, i));
      }
    }
  }
}

UNIT_TEST(AStarAlgorithm_Threads_LabelsInFile)
{
  static uint32_t constexpr kSize = 250, kFinish = kSize * kSize - 1;
  // The threads read the label of the root with each vertex. It is the first one in the file.
  struct ReadingGrid : public RandomGrid
  {
    explicit ReadingGrid(atomic<size_t> & reads) : RandomGrid(kSize, 0 /* seed */), m_reads(reads) {}

    void SetAStarParents(bool forward, Parents & parents) override
    {
      RandomGrid::SetAStarParents(forward, parents);
      m_tree = &parents;
      m_root = forward ? 0 : kFinish;
    }

    void GetOutgoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & adj) override
    {
      ReadRoot();
      RandomGrid::GetOutgoingEdgesList(data, adj);
    }

    void GetIngoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & adj) override
    {
      ReadRoot();
      RandomGrid::GetIngoingEdgesList(data, adj);
    }

    void ReadRoot()
    {
      if (m_tree->GetLabelsInFile() == 0)
        return;
      CHECK(m_tree->FindDistance(m_root) == 0.0, (m_root));
      ++m_reads;
    }

    Parents const * m_tree = nullptr;
    Vertex m_root = 0;
    atomic<size_t> & m_reads;
  };

  atomic<size_t> reads = 0;
  ReadingGrid graph(reads);
  Algorithm::ParamsForTests<> params(graph, 0, kFinish);
  RoutingResult<uint32_t, double> expected;
  TEST_EQUAL(Algorithm().FindPath(params, expected), Algorithm::Result::OK, ());

  params.m_labelsMemoryLimit = 1;
  for (size_t const threadsPerWave : {1, 3})
  {
    ThreadGraphs const graphs(graph, threadsPerWave);
    graphs.SetTo(params);
    reads = 0;
    RoutingResult<uint32_t, double> actual;
    TEST_EQUAL(Algorithm().FindPathBidirectional(params, actual), Algorithm::Result::OK, (threadsPerWave));
    TEST_EQUAL(actual.m_path, expected.m_path, (threadsPerWave));
    TEST_GREATER(reads.load(), 1000, (threadsPerWave));
  }
}

UNIT_TEST(AStarAlgorithm_Threads_NoPathCancelAndException)
{
  RandomGrid graph(40, 0 /* seed */);
  uint32_t constexpr kIsland = 10000;
  graph.AddEdge(kIsland, kIsland + 1, 1.0);
  RoutingResult<uint32_t, double> result;

  for (size_t const threadsPerWave : {1, 3})
  {
    ThreadGraphs const graphs(graph, threadsPerWave);
    for (bool const reversed : {false, true})
    {
      Algorithm::ParamsForTests<> params(graph, reversed ? kIsland : 0, reversed ? 0 : kIsland);
      graphs.SetTo(params);
      TEST_EQUAL(Algorithm().FindPathBidirectional(params, result), Algorithm::Result::NoPath, (reversed));
    }

    base::Cancellable cancellable;
    cancellable.Cancel();
    Algorithm::Params<> params(graph, 0, 1599, cancellable, astar::DefaultVisitor(), astar::DefaultLengthChecker());
    graphs.SetTo(params);
    TEST_EQUAL(Algorithm().FindPathBidirectional(params, result), Algorithm::Result::Cancelled, ());
  }

  struct ThrowingGrid : public RandomGrid
  {
    using RandomGrid::RandomGrid;
    void GetIngoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & adj) override
    {
      if (++m_count == 20)
        MYTHROW(RootException, ("Test"));
      RandomGrid::GetIngoingEdgesList(data, adj);
    }
    int m_count = 0;
  };
  for (size_t const threadsPerWave : {1, 3})
  {
    // It is not known which thread of the wave gets a vertex, but one of them throws.
    vector<RandomGrid> forwardGraphs(threadsPerWave - 1, graph);
    vector<ThrowingGrid> backwardGraphs(threadsPerWave, ThrowingGrid(40, 0 /* seed */));
    Algorithm::ParamsForTests<> params(graph, 0, 1599);
    params.m_forwardGraphs = {&graph};
    for (auto & forwardGraph : forwardGraphs)
      params.m_forwardGraphs.push_back(&forwardGraph);
    for (auto & backwardGraph : backwardGraphs)
      params.m_backwardGraphs.push_back(&backwardGraph);
    TEST_THROW(Algorithm().FindPathBidirectional(params, result), RootException, ());
  }
}

UNIT_TEST(AStarAlgorithm_Threads_WavesNotConnectible)
{
  struct NotConnectibleGrid : public RandomGrid
  {
    using RandomGrid::RandomGrid;
    bool AreWavesConnectible(Parents &, Vertex const &, Parents &) override { return false; }
  } graph(10, 0 /* seed */);

  for (size_t const threadsPerWave : {1, 3})
  {
    Algorithm::ParamsForTests<> params(graph, 0, 99);
    ThreadGraphs const graphs(graph, threadsPerWave);
    graphs.SetTo(params);
    RoutingResult<uint32_t, double> result;
    TEST_EQUAL(Algorithm().FindPathBidirectional(params, result), Algorithm::Result::NoPath, (threadsPerWave));
  }
}

UNIT_TEST(AStarAlgorithm_Threads_CancelInRound)
{
  static int constexpr kCancelAt = 8700;
  // The threads of the forward wave cancel the search near the start of a round of about 1000 steps.
  struct CancellingGrid : public RandomGrid
  {
    CancellingGrid(base::Cancellable & cancellable, atomic<int> & count)
      : RandomGrid(200, 0 /* seed */)
      , m_cancellable(cancellable)
      , m_count(count)
    {}

    void GetOutgoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & adj) override
    {
      if (++m_count == kCancelAt)
        m_cancellable.Cancel();
      RandomGrid::GetOutgoingEdgesList(data, adj);
    }
    base::Cancellable & m_cancellable;
    atomic<int> & m_count;
  };

  for (size_t const threadsPerWave : {1, 3})
  {
    base::Cancellable cancellable;
    atomic<int> count = 0;
    CancellingGrid graph(cancellable, count);
    ThreadGraphs const graphs(graph, threadsPerWave);
    Algorithm::Params<> params(graph, 0, 200 * 200 - 1, cancellable, astar::DefaultVisitor(),
                               astar::DefaultLengthChecker());
    graphs.SetTo(params);
    RoutingResult<uint32_t, double> result;
    TEST_EQUAL(Algorithm().FindPathBidirectional(params, result), Algorithm::Result::Cancelled, (threadsPerWave));
    TEST_GREATER_OR_EQUAL(count.load(), kCancelAt, (threadsPerWave));
    // A wave makes less than 128 steps before the next check. Several threads finish their batch of up to
    // 512 vertices before these steps.
    TEST_LESS_OR_EQUAL(count.load(), kCancelAt + (threadsPerWave == 1 ? 128 : 512 + 128), (threadsPerWave));
  }
}

UNIT_TEST(AStarAlgorithm_MeetingParentChanges)
{
  static uint32_t constexpr kFrom = 127, kVia = 128, kA = 129, kB = 130, kFinish = 131;
  // The turn between kFrom and kB via kVia is restricted in both directions.
  struct RestrictedGraph : public UndirectedGraph
  {
    void SetAStarParents(bool forward, Parents & parents) override
    {
      (forward ? m_forwardParents : m_backwardParents) = &parents;
    }

    void GetOutgoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & adj) override
    {
      GetEdges(data.m_vertex, *m_forwardParents, adj);
    }

    void GetIngoingEdgesList(astar::VertexData<Vertex, Weight> const & data, EdgeListT & adj) override
    {
      GetEdges(data.m_vertex, *m_backwardParents, adj);
    }

    bool AreWavesConnectible(Parents & forward, Vertex const & vertex, Parents & backward) override
    {
      return !IsRestricted(forward.FindParent(vertex), vertex, backward.FindParent(vertex));
    }

    static bool IsRestricted(optional<Vertex> const & from, Vertex via, optional<Vertex> const & to)
    {
      return via == kVia && ((from == kFrom && to == kB) || (from == kB && to == kFrom));
    }

    void GetEdges(Vertex vertex, Parents const & parents, EdgeListT & adj)
    {
      GetEdgesList(vertex, true /* isOutgoing */, adj);
      auto const parent = parents.FindParent(vertex);
      EdgeListT edges;
      for (auto const & edge : adj)
        if (!IsRestricted(parent, vertex, edge.GetTarget()))
          edges.push_back(edge);
      adj = std::move(edges);
    }

    Parents const * m_forwardParents = nullptr;
    Parents const * m_backwardParents = nullptr;
  } graph;

  // The waves meet at kVia, when the wave from kFinish has come there from kA. Then it finds a shorter path from kB.
  auto addRoad = [&graph, next = 1000u](uint32_t from, uint32_t to, uint32_t edges, double weight) mutable
  {
    for (; edges > 1; --edges, from = next++)
      graph.AddEdge(from, next, weight);
    graph.AddEdge(from, to, weight);
  };
  vector<uint32_t> expected;
  for (uint32_t i = 0; i < kVia; ++i)
  {
    graph.AddEdge(i, i + 1, 1.0);
    expected.push_back(i);
  }
  expected.insert(expected.end(), {kVia, kA, kFinish});
  graph.AddEdge(kVia, kA, 150.0);
  graph.AddEdge(kA, kFinish, 1.0);
  graph.AddEdge(kVia, kB, 1.0);
  addRoad(kB, kFinish, 140, 1.0);
  // Keeps the wave from 0 near kVia.
  addRoad(kFrom, 999, 500, 0.01);

  // The parent changes in the tree of the backward wave, and then of the forward one.
  for (bool const isFromFinish : {false, true})
  {
    Algorithm::ParamsForTests<> params(graph, expected.front(), expected.back());
    auto const check = [&](size_t threadsPerWave)
    {
      RoutingResult<uint32_t, double> result;
      TEST_EQUAL(Algorithm().FindPathBidirectional(params, result), Algorithm::Result::OK,
                 (isFromFinish, threadsPerWave));
      TEST_EQUAL(result.m_path, expected, (isFromFinish, threadsPerWave));
      TEST_ALMOST_EQUAL_ABS(result.m_distance, 279.0, 1e-6, (isFromFinish, threadsPerWave));
    };

    check(0 /* threadsPerWave */);
    for (size_t const threadsPerWave : {1, 3})
    {
      ThreadGraphs const graphs(graph, threadsPerWave);
      graphs.SetTo(params);
      check(threadsPerWave);
    }
    std::reverse(expected.begin(), expected.end());
  }
}

UNIT_TEST(AStarAlgorithm_Threads_CancelAtStart)
{
  struct CancelledLater : public base::Cancellable
  {
    explicit CancelledLater(int calls) : m_calls(calls) {}
    bool IsCancelled() const override
    {
      if (m_calls.fetch_sub(1) > 0)
        return false;
      m_isCancelled = true;
      return true;
    }
    mutable atomic<int> m_calls;
    mutable atomic<bool> m_isCancelled = false;
  };

  RandomGrid graph(40, 0 /* seed */);
  for (size_t const threadsPerWave : {1, 3})
  {
    ThreadGraphs const graphs(graph, threadsPerWave);
    for (int calls = 0; calls < 10; ++calls)
    {
      CancelledLater const cancellable(calls);
      // A cancelled wave may have no expanded vertex.
      auto const visitor = [&](uint32_t, uint32_t) { TEST(!cancellable.m_isCancelled, (threadsPerWave, calls)); };
      Algorithm::Params<decltype(visitor)> params(graph, 0, 1599, cancellable, std::move(visitor));
      graphs.SetTo(params);
      RoutingResult<uint32_t, double> result;
      TEST_EQUAL(Algorithm().FindPathBidirectional(params, result), Algorithm::Result::Cancelled,
                 (threadsPerWave, calls));
    }
  }
}

UNIT_TEST(ThreadTeam_Smoke)
{
  for (size_t const size : {1, 2, 4})
  {
    ThreadTeam team(size);
    TEST_EQUAL(team.Size(), size, ());
    vector<size_t> calls(size);
    for (int i = 0; i < 1000; ++i)
      team.Run([&](size_t idx) { ++calls[idx]; });
    TEST_EQUAL(calls, vector<size_t>(size, 1000), ());

    // An exception of any thread goes to the caller after all threads finish, the team works then.
    for (size_t thrower = 0; thrower < size; ++thrower)
    {
      calls.assign(size, 0);
      auto const run = [&](size_t idx)
      {
        ++calls[idx];
        if (idx == thrower)
          MYTHROW(RootException, ("Test"));
      };
      TEST_THROW(team.Run(run), RootException, ());
      TEST_EQUAL(calls, vector<size_t>(size, 1), ());
      team.Run([&](size_t idx) { ++calls[idx]; });
      TEST_EQUAL(calls, vector<size_t>(size, 2), ());
    }
  }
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
  // Each wave has more labels than a chunk, so the oldest ones are read from a file.
  uint32_t constexpr finish = 3 * astar::SpillLog<uint32_t>::kChunkSize;
  UndirectedGraph graph;
  graph.AddEdge(0, finish, finish + 1);
  for (uint32_t i = 0; i < finish; ++i)
    graph.AddEdge(i, i + 1, 1);

  Algorithm::ParamsForTests<> params(graph, 0, finish);
  params.m_labelsMemoryLimit = 1;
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
  bidirectional.m_labelsMemoryLimit = 1;
  RoutingResult<uint32_t, double> joined;
  auto const joinedStatus = Algorithm().FindPathBidirectional(bidirectional, joined);
  TEST_EQUAL(joinedStatus, Algorithm::Result::OK, ());
  TEST_EQUAL(targets, (set<uint32_t>{0, finish}), ());
  TEST_EQUAL(joined.m_path, result.m_path, ());
  TEST_EQUAL(joined.m_distance, result.m_distance, ());
}

UNIT_TEST(AStarAlgorithm_SearchTreeInFile)
{
  uint32_t constexpr kChunkSize = astar::SpillLog<uint32_t>::kChunkSize;
  uint32_t constexpr kLast = 2 * kChunkSize;

  // Two chunks of the expanded labels go to the file, the last label stays in memory.
  astar::SearchTree<uint32_t, double> tree;
  tree.SetMemoryLimit(1);
  auto const relax = [&tree](uint32_t vertex, uint32_t parent, double distance)
  { return tree.Relax(vertex, parent, distance, [distance](double best) { return distance >= best; }); };

  tree.Reset(0);
  TEST(tree.Close(0, 0.0), ());
  for (uint32_t v = 1; v <= kLast; ++v)
  {
    TEST(relax(v, v - 1, v), ());
    TEST(tree.Close(v, v), ());
  }
  TEST_EQUAL(tree.GetLabelsInFile(), kLast, ());

  TEST(!tree.FindParent(0), ());
  TEST_EQUAL(*tree.FindDistance(0), 0.0, ());
  for (uint32_t const v : {1u, kChunkSize - 1, kChunkSize, kLast - 1, kLast})
  {
    // The label of an expanded vertex is final.
    TEST(!relax(v, kLast, kLast + 1.0), (v));
    TEST(!tree.Close(v, kLast + 1.0), (v));
    TEST_EQUAL(*tree.FindParent(v), v - 1, ());
    TEST_EQUAL(*tree.FindDistance(v), static_cast<double>(v), ());
  }

  // Vertices of the first search are forgotten.
  tree.Reset(7);
  TEST_EQUAL(tree.GetLabelsInFile(), 0, ());
  TEST_EQUAL(*tree.FindDistance(7), 0.0, ());
  TEST(!tree.FindDistance(0), ());
  TEST(!tree.FindDistance(kLast), ());
}

UNIT_TEST(AStarAlgorithm_VertexCodes)
{
  // Vertices which differ in one field have different codes, the largest ids included.
  set<uint64_t> codes;
  uint64_t code;
  for (NumMwmId mwm : {0, 1, 2047})
    for (uint32_t feature : {0, 1, (1 << 24) - 1})
      for (uint32_t start : {0, 1, (1 << 14) - 1})
        for (uint32_t end : {0, 1, (1 << 14) - 1})
          for (bool forward : {false, true})
          {
            JointSegment const joint({mwm, feature, start, forward}, {mwm, feature, end, forward});
            TEST(joint.GetCode(code), (joint));
            TEST(codes.insert(code).second, (joint));
          }
  // The largest ids take all the bits.
  TEST(codes.contains(numeric_limits<uint64_t>::max()), ());
  TEST(!JointSegment({2048, 0, 0, true}, {2048, 0, 1, true}).GetCode(code), ());
  TEST(!JointSegment({0, 1 << 24, 0, true}, {0, 1 << 24, 1, true}).GetCode(code), ());
  TEST(!JointSegment({0, 0, 1 << 14, true}, {0, 0, 1, true}).GetCode(code), ());
  TEST(!JointSegment({0, 0, 1, true}, {0, 0, 1 << 14, true}).GetCode(code), ());
  TEST(!JointSegment::MakeFake(0).GetCode(code), ());

  codes.clear();
  for (NumMwmId mwm : {0, 1, 65535})
    for (uint32_t feature : {0u, 1u, 0xFFFFFFFFu})
      for (uint32_t idx : {0, 1, (1 << 15) - 1})
        for (bool forward : {false, true})
        {
          Segment const segment(mwm, feature, idx, forward);
          TEST(segment.GetCode(code), (segment));
          TEST(codes.insert(code).second, (segment));
        }
  TEST(codes.contains(numeric_limits<uint64_t>::max()), ());
  TEST(!Segment(0, 0, 1 << 15, true).GetCode(code), ());
}

UNIT_TEST(AStarAlgorithm_SearchTreeWithFakeJoints)
{
  // Fake joints have no code and go to the other index.
  JointSegment const real({0, 1, 0, true}, {0, 1, 2, true});
  JointSegment const fake = JointSegment::MakeFake(0);
  JointSegment const otherFake = JointSegment::MakeFake(1);
  auto const never = [](RouteWeight const &) { return false; };

  astar::SearchTree<JointSegment, RouteWeight> tree;
  tree.Reset(fake);
  TEST(tree.Close(fake, RouteWeight(0)), ());
  TEST(tree.Relax(real, fake, RouteWeight(1), never), ());
  TEST(tree.Close(real, RouteWeight(1)), ());
  TEST(tree.Relax(otherFake, real, RouteWeight(2), never), ());

  vector<JointSegment> path;
  tree.ReconstructPath(otherFake, path);
  TEST_EQUAL(path, (vector<JointSegment>{fake, real, otherFake}), ());
  TEST_EQUAL(*tree.FindDistance(real), RouteWeight(1), ());
  TEST(!tree.FindDistance(JointSegment::MakeFake(2)), ());
}

UNIT_TEST(AStarAlgorithm_SpillLogReadsBetweenWrites)
{
  // A search reads old labels while it appends new ones: a read at the end of the file, then a write,
  // then a read of the new part.
  using Log = astar::SpillLog<uint32_t>;
  Log log;
  log.SetMemoryLimit(1);
  uint32_t next = 0;
  for (uint32_t chunk = 1; chunk <= 4; ++chunk)
  {
    while (log.SizeInFile() < chunk * Log::kChunkSize)
      log.PushBack(next++);

    uint32_t const inFile = static_cast<uint32_t>(log.SizeInFile());
    TEST_EQUAL(log.Get(inFile - 1), inFile - 1, ());
    TEST_EQUAL(log.Get(inFile - Log::kChunkSize), inFile - Log::kChunkSize, ());
    TEST_EQUAL(log.Get(0), 0, ());
    // In memory.
    TEST_EQUAL(log.Get(inFile), inFile, ());
  }
}

#ifndef OMIM_OS_WINDOWS
UNIT_TEST(AStarAlgorithm_SpillFileWithoutDescriptors)
{
  rlimit limit;
  TEST_EQUAL(getrlimit(RLIMIT_NOFILE, &limit), 0, ());
  SCOPE_GUARD(restoreLimit, [&limit]() { setrlimit(RLIMIT_NOFILE, &limit); });

  // Leave one free descriptor: enough for the writer of the file, not for its reader.
  int const last = dup(STDOUT_FILENO);
  TEST_GREATER_OR_EQUAL(last, 0, ());
  close(last);
  rlimit low = limit;
  low.rlim_cur = last + 1;
  TEST_EQUAL(setrlimit(RLIMIT_NOFILE, &low), 0, ());

  astar::SpillFile file;
  uint32_t const data = 1;
  TEST(!file.Append(&data, sizeof(data)), ());

  // The descriptor is free again for the maps.
  int const fd = dup(STDOUT_FILENO);
  TEST_EQUAL(fd, last, ());
  close(fd);

  // Without the file the log keeps everything in memory.
  astar::SpillLog<uint32_t> log;
  log.SetMemoryLimit(1);
  uint32_t constexpr kCount = 3 * astar::SpillLog<uint32_t>::kChunkSize;
  for (uint32_t i = 0; i < kCount; ++i)
    log.PushBack(i);
  TEST_EQUAL(log.SizeInFile(), 0, ());
  for (uint32_t i = 0; i < kCount; ++i)
    TEST_EQUAL(log.Get(i), i, ());
}

UNIT_TEST(AStarAlgorithm_SpillFileWriteFails)
{
  // A chunk takes 1 MiB, so the limit of the file size has no effect on a file with the output of the tests.
  using Log = astar::SpillLog<array<uint64_t, 8>>;
  size_t constexpr kChunkBytes = Log::kChunkSize * sizeof(uint64_t) * 8;

  rlimit limit;
  TEST_EQUAL(getrlimit(RLIMIT_FSIZE, &limit), 0, ());
  // Without the signal a write above the limit fails like a write to a full disk.
  auto const handler = signal(SIGXFSZ, SIG_IGN);
  SCOPE_GUARD(restore, [&]()
  {
    setrlimit(RLIMIT_FSIZE, &limit);
    signal(SIGXFSZ, handler);
  });
  rlimit low = limit;
  low.rlim_cur = kChunkBytes + 128;
  TEST_EQUAL(setrlimit(RLIMIT_FSIZE, &low), 0, ());

  Log log;
  log.SetMemoryLimit(1);
  auto const check = [&log](size_t chunksInFile)
  {
    for (uint64_t i = 0; i < 5 * Log::kChunkSize; ++i)
      log.PushBack({i, i + 1});
    TEST_EQUAL(log.SizeInFile(), chunksInFile * Log::kChunkSize, ());
    for (uint64_t i = 0; i < log.Size(); i += 1023)
      TEST_EQUAL(log.Get(i)[1], i + 1, ());
  };

  // The first chunk is in the file and is read from it, a part of the second one is written. The rest is in memory.
  check(1 /* chunksInFile */);

  // The next search writes to a new file.
  TEST_EQUAL(setrlimit(RLIMIT_FSIZE, &limit), 0, ());
  log.Clear();
  check(4 /* chunksInFile */);
}
#endif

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
  params.m_onlyBackwardReachesFinal = true;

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
