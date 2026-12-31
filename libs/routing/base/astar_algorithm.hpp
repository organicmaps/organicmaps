#pragma once

#include "routing/base/astar_graph.hpp"
#include "routing/base/astar_vertex_data.hpp"
#include "routing/base/astar_weight.hpp"
#include "routing/base/routing_result.hpp"
#include "routing/base/thread_team.hpp"

#include "base/assert.hpp"
#include "base/cancellable.hpp"
#include "base/logging.hpp"

#include <algorithm>
#include <atomic>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <queue>
#include <set>
#include <type_traits>
#include <vector>

namespace routing
{
namespace astar
{

struct DefaultVisitor
{
  template <class Vertex>
  void operator()(Vertex const &, Vertex const &) const
  {}
};

struct DefaultLengthChecker
{
  template <class Weight>
  bool operator()(Weight const &) const
  {
    return true;
  }
};
}  // namespace astar

template <typename Vertex, typename Edge, typename Weight>
class AStarAlgorithm
{
public:
  using Graph = AStarGraph<Vertex, Edge, Weight>;

  enum class Result
  {
    OK,
    NoPath,
    Cancelled
  };

  friend std::ostream & operator<<(std::ostream & os, Result const & result)
  {
    switch (result)
    {
    case Result::OK: os << "OK"; break;
    case Result::NoPath: os << "NoPath"; break;
    case Result::Cancelled: os << "Cancelled"; break;
    }
    return os;
  }

  struct ParamsBase
  {
    ParamsBase(Graph & graph, Vertex const & startVertex, Vertex const & finalVertex,
               base::Cancellable const & cancellable)
      : m_graph(graph)
      , m_startVertex(startVertex)
      , m_finalVertex(finalVertex)
      , m_cancellable(cancellable)
    {}

    Graph & m_graph;
    Weight const m_weightEpsilon = m_graph.GetAStarWeightEpsilon();
    Vertex const m_startVertex;
    // Used for FindPath, FindPathBidirectional.
    Vertex const m_finalVertex;
    // Used for AdjustRoute.
    base::Cancellable const & m_cancellable;
    std::function<bool(Weight, Weight)> m_badReducedWeight = [](Weight, Weight) { return true; };
    // Used for FindPathBidirectional. True if only the backward wave has the edges to |m_finalVertex|: the exhausted
    // forward wave doesn't prove that there is no path until the first step of the backward one.
    bool m_onlyBackwardReachesFinal = false;
    // Memory for the labels of expanded vertices in one direction, the older ones go to a temporary file:
    // a long route expands millions of vertices.
    size_t m_labelsMemoryLimit = 32 << 20;
    // The graphs of the threads of each wave: all of them are the same graph as |m_graph|, but one thread uses one
    // graph. If they are set, FindPathBidirectional runs the waves at the same time and calls the length checker and
    // |m_badReducedWeight| in both of them, and |m_onVisitedVertexCallback| once for a wave in a round of steps.
    // |m_graph| belongs to the calling thread, it is the first one of the forward wave.
    std::vector<Graph *> m_forwardGraphs;
    std::vector<Graph *> m_backwardGraphs;
  };

  // |LengthChecker| callback used to check path length from start/finish to the edge (including the
  // edge itself) before adding the edge to AStar queue. Can be used to clip some path which does
  // not meet restrictions.
  template <typename Visitor = astar::DefaultVisitor, typename LengthChecker = astar::DefaultLengthChecker>
  struct Params : public ParamsBase
  {
    Params(Graph & graph, Vertex const & startVertex, Vertex const & finalVertex, base::Cancellable const & cancellable,
           Visitor && onVisitedVertexCallback = astar::DefaultVisitor(),
           LengthChecker && checkLengthCallback = astar::DefaultLengthChecker())
      : ParamsBase(graph, startVertex, finalVertex, cancellable)
      , m_onVisitedVertexCallback(std::forward<Visitor>(onVisitedVertexCallback))
      , m_checkLengthCallback(std::forward<LengthChecker>(checkLengthCallback))
    {}

    Visitor m_onVisitedVertexCallback;
    LengthChecker const m_checkLengthCallback;
  };

  template <typename LengthChecker = astar::DefaultLengthChecker>
  struct ParamsForTests : public ParamsBase
  {
    ParamsForTests(Graph & graph, Vertex const & startVertex, Vertex const & finalVertex,
                   LengthChecker && checkLengthCallback = astar::DefaultLengthChecker())
      : ParamsBase(graph, startVertex, finalVertex, m_dummy)
      , m_checkLengthCallback(std::forward<LengthChecker>(checkLengthCallback))
    {}

    astar::DefaultVisitor const m_onVisitedVertexCallback{};
    LengthChecker const m_checkLengthCallback;

  private:
    base::Cancellable const m_dummy;
  };

  class Context final
  {
  public:
    Context(Graph & graph) : m_graph(graph) { m_graph.SetAStarParents(true /* forward */, m_tree); }

    ~Context() { m_graph.DropAStarParents(); }

    Weight GetDistance(Vertex const & vertex) const
    {
      auto const distance = m_tree.FindDistance(vertex);
      return distance ? *distance : kInfiniteDistance;
    }

    std::optional<Vertex> FindParent(Vertex const & vertex) const { return m_tree.FindParent(vertex); }

    void ReconstructPath(Vertex const & v, std::vector<Vertex> & path) const { m_tree.ReconstructPath(v, path); }

  private:
    friend class AStarAlgorithm;

    Graph & m_graph;
    typename Graph::Parents m_tree;
  };

  // VisitVertex returns true: wave will continue
  // VisitVertex returns false: wave will stop
  template <typename VisitVertex, typename AdjustEdgeWeight, typename FilterStates, typename ReducedToRealLength>
  void PropagateWave(Graph & graph, Vertex const & startVertex, VisitVertex && visitVertex,
                     AdjustEdgeWeight && adjustEdgeWeight, FilterStates && filterStates,
                     ReducedToRealLength && reducedToRealLength, Context & context) const;

  template <typename VisitVertex>
  void PropagateWave(Graph & graph, Vertex const & startVertex, VisitVertex && visitVertex, Context & context) const;

  template <typename P>
  Result FindPath(P & params, RoutingResult<Vertex, Weight> & result) const;

  /// Fetch routes until \a emitter returns true or the search is exhausted.
  /// The same route may be emitted more than once, the emitter is expected to filter duplicates.
  template <class P, class Emitter>
  Result FindPathBidirectionalEx(P & params, Emitter && emitter) const;

  template <class P>
  Result FindPathBidirectional(P & params, RoutingResult<Vertex, Weight> & result) const
  {
    if (!params.m_backwardGraphs.empty())
      return FindPathInThreads(params, result);

    return FindPathBidirectionalEx(params, [&result](RoutingResult<Vertex, Weight> && res)
    {
      // Fetch first (best) route and stop.
      result = std::move(res);
      return true;
    });
  }

  // Adjust route to the previous one.
  // Expects |params.m_checkLengthCallback| to check wave propagation limit.
  template <typename P>
  typename AStarAlgorithm<Vertex, Edge, Weight>::Result AdjustRoute(P & params, std::vector<Edge> const & prevRoute,
                                                                    RoutingResult<Vertex, Weight> & result) const;

private:
  // Periodicity of switching a wave of bidirectional algorithm.
  static uint32_t constexpr kQueueSwitchPeriod = 128;

  // Precision of comparison weights.
  static Weight constexpr kZeroDistance = GetAStarWeightZero<Weight>();
  static Weight constexpr kInfiniteDistance = GetAStarWeightMax<Weight>();

  class PeriodicPollCancellable final
  {
  public:
    PeriodicPollCancellable(base::Cancellable const & cancellable) : m_cancellable(cancellable) {}

    bool IsCancelled()
    {
      // Periodicity of checking is cancellable cancelled.
      uint32_t constexpr kPeriod = 128;
      return count++ % kPeriod == 0 && m_cancellable.IsCancelled();
    }

  private:
    base::Cancellable const & m_cancellable;
    uint32_t count = 0;
  };

  // Only joint edges defer part of their cost until the next backward expansion.
  static bool constexpr kHasDeferredWeight = requires(Edge const & edge) { edge.GetDeferredWeight(); };
  struct NoDeferredWeight
  {};

  struct State
  {
    bool operator>(State const & rhs) const { return distance > rhs.distance; }

    Vertex vertex;
    Weight distance;
    Weight heuristic = {};
#if __has_cpp_attribute(msvc::no_unique_address)
    [[msvc::no_unique_address]]
#else
    [[no_unique_address]]
#endif
    std::conditional_t<kHasDeferredWeight, Weight, NoDeferredWeight> deferredWeight = {};
  };
  using Queue = std::priority_queue<State, std::vector<State>, std::greater<State>>;

  // BidirectionalStepContext keeps all the information that is needed to
  // search starting from one of the two directions. Its main
  // purpose is to make the code that changes directions more readable.
  struct BidirectionalStepContext
  {
    BidirectionalStepContext(bool forward, Vertex const & startVertex, Vertex const & finalVertex, Graph & graph)
      : forward(forward)
      , startVertex(startVertex)
      , finalVertex(finalVertex)
      , graph(graph)
    {
      Vertex const & root = forward ? startVertex : finalVertex;
      pS = ConsistentHeuristic(root);
      tree.Reset(root);
      queue.emplace(root, kZeroDistance, pS);
      graph.SetAStarParents(forward, tree);
    }

    ~BidirectionalStepContext() { graph.DropAStarParents(); }

    Vertex const & GetEndVertex() const { return forward ? finalVertex : startVertex; }

    Weight TopDistance() const
    {
      ASSERT(!queue.empty(), ());
      // Not the distance of the entry: a stale one is above the label of its vertex. This bound decides
      // when the search stops, so it has an effect on the alternative routes of the leaps mode.
      auto const distance = tree.FindDistance(queue.top().vertex);
      ASSERT(distance, ());
      return *distance;
    }

    // p_f(v) = 0.5*(π_f(v) - π_r(v))
    // p_r(v) = 0.5*(π_r(v) - π_f(v))
    // p_r(v) + p_f(v) = const. This condition is called consistence.
    //
    // Note. Adding constant terms to p_f(v) or p_r(v) does
    // not violate the consistence so a common choice is
    //     p_f(v) = 0.5*(π_f(v) - π_r(v)) + 0.5*π_r(t)
    //     p_r(v) = 0.5*(π_r(v) - π_f(v)) + 0.5*π_f(s)
    // which leads to p_f(t) = 0 and p_r(s) = 0.
    // However, with constants set to zero understanding
    // particular routes when debugging turned out to be easier.
    Weight ConsistentHeuristic(Vertex const & v) const { return ConsistentHeuristic(graph, v); }

    /// @param[in] graph The graph of the calling thread.
    Weight ConsistentHeuristic(Graph & graph, Vertex const & v) const
    {
      auto const piF = graph.HeuristicCostEstimate(v, finalVertex);
      auto const piR = graph.HeuristicCostEstimate(v, startVertex);
      if (forward)
      {
        /// @todo careful: with this "return" here and below in the Backward case
        /// the heuristic becomes inconsistent but still seems to work.
        /// return HeuristicCostEstimate(v, finalVertex);
        return 0.5 * (piF - piR);
      }
      else
      {
        // return HeuristicCostEstimate(v, startVertex);
        return 0.5 * (piR - piF);
      }
    }

    /// @param[in] graph The graph of the calling thread.
    void GetAdjacencyList(Graph & graph, State const & state, typename Graph::EdgeListT & adj) const
    {
      auto const realDistance = state.distance + pS - state.heuristic;
      astar::VertexData data(state.vertex, realDistance);
      if constexpr (kHasDeferredWeight)
        data.m_deferredWeight = state.deferredWeight;
      if (forward)
        graph.GetOutgoingEdgesList(data, adj);
      else
        graph.GetIngoingEdgesList(data, adj);
    }

    bool const forward;
    Vertex const & startVertex;
    Vertex const & finalVertex;
    Graph & graph;

    Queue queue;
    typename Graph::Parents tree;

    Weight pS;
    Vertex lastExpanded;
  };

  // The vertex where the waves have met with its parents in both trees. The parents are expanded, so their paths are
  // final. But the vertex itself can get another parent later, and the turn to it was not checked.
  struct Meeting
  {
    Meeting() = default;
    Meeting(typename Graph::Parents const & forward, Vertex const & vertex, typename Graph::Parents const & backward)
      : m_vertex(vertex)
      , m_forwardParent(forward.FindParent(vertex))
      , m_backwardParent(backward.FindParent(vertex))
    {}

    void ReconstructPath(typename Graph::Parents const & forward, typename Graph::Parents const & backward,
                         std::vector<Vertex> & path) const
    {
      path.clear();
      if (m_forwardParent)
        forward.ReconstructPath(*m_forwardParent, path);
      path.push_back(m_vertex);
      if (m_backwardParent)
        backward.AppendPathToRoot(*m_backwardParent, path);
    }

    Vertex m_vertex;
    std::optional<Vertex> m_forwardParent;
    std::optional<Vertex> m_backwardParent;
  };

  /// Expands the closest queued vertex of the |wave|.
  /// @param[in] adj Is a buffer for the edges.
  /// @param[in] onRelaxed Gets each new label: its parent state, the weight of the edge and its state.
  /// @return false if the vertex is expanded already.
  template <typename P, typename OnRelaxed>
  static bool ExpandTop(P const & params, BidirectionalStepContext & wave, typename Graph::EdgeListT & adj,
                        OnRelaxed && onRelaxed);

  /// Sets the labels of the targets of |adj|, which are the edges of the expanded |stateV|.
  /// @param[in] getHeuristic Gets the heuristic of the target of the edge by the index of the edge.
  template <typename P, typename GetHeuristic, typename OnRelaxed>
  static void RelaxEdges(P const & params, BidirectionalStepContext & wave, State const & stateV,
                         typename Graph::EdgeListT const & adj, GetHeuristic && getHeuristic, OnRelaxed && onRelaxed);

  /// A graph is not thread-safe, so each thread of a search has its own one.
  static bool AreThreadGraphsDifferent(ParamsBase const & params)
  {
    std::set<Graph const *> graphs(params.m_forwardGraphs.begin(), params.m_forwardGraphs.end());
    graphs.insert(params.m_backwardGraphs.begin(), params.m_backwardGraphs.end());
    return graphs.size() == params.m_forwardGraphs.size() + params.m_backwardGraphs.size();
  }

  template <typename P>
  Result FindPathInThreads(P & params, RoutingResult<Vertex, Weight> & result) const;
};

template <typename Vertex, typename Edge, typename Weight>
constexpr Weight AStarAlgorithm<Vertex, Edge, Weight>::kInfiniteDistance;
template <typename Vertex, typename Edge, typename Weight>
constexpr Weight AStarAlgorithm<Vertex, Edge, Weight>::kZeroDistance;

template <typename Vertex, typename Edge, typename Weight>
template <typename VisitVertex, typename AdjustEdgeWeight, typename FilterStates, typename ReducedToFullLength>
void AStarAlgorithm<Vertex, Edge, Weight>::PropagateWave(Graph & graph, Vertex const & startVertex,
                                                         VisitVertex && visitVertex,
                                                         AdjustEdgeWeight && adjustEdgeWeight,
                                                         FilterStates && filterStates,
                                                         ReducedToFullLength && reducedToFullLength,
                                                         AStarAlgorithm<Vertex, Edge, Weight>::Context & context) const
{
  auto const epsilon = graph.GetAStarWeightEpsilon();

  auto & tree = context.m_tree;
  tree.Reset(startVertex);

  Queue queue;
  queue.emplace(startVertex, kZeroDistance);

  typename Graph::EdgeListT adj;

  while (!queue.empty())
  {
    State const stateV = queue.top();
    queue.pop();

    if (!tree.Close(stateV.vertex, stateV.distance))
      continue;

    if (!visitVertex(stateV.vertex))
      return;

    astar::VertexData const vertexData(stateV.vertex, reducedToFullLength(stateV));
    graph.GetOutgoingEdgesList(vertexData, adj);
    for (auto const & edge : adj)
    {
      State stateW(edge.GetTarget(), kZeroDistance);
      if (stateV.vertex == stateW.vertex)
        continue;

      auto const edgeWeight = adjustEdgeWeight(stateV.vertex, edge);
      stateW.distance = stateV.distance + edgeWeight;

      if (!filterStates(stateW))
        continue;

      if (!tree.Relax(stateW.vertex, stateV.vertex, stateW.distance, epsilon))
        continue;

      queue.push(stateW);
    }
  }
}

template <typename Vertex, typename Edge, typename Weight>
template <typename VisitVertex>
void AStarAlgorithm<Vertex, Edge, Weight>::PropagateWave(Graph & graph, Vertex const & startVertex,
                                                         VisitVertex && visitVertex,
                                                         AStarAlgorithm<Vertex, Edge, Weight>::Context & context) const
{
  auto const adjustEdgeWeight = [](Vertex const & /* vertex */, Edge const & edge) { return edge.GetWeight(); };
  auto const filterStates = [](State const & /* state */) { return true; };
  auto const reducedToRealLength = [](State const & state) { return state.distance; };
  PropagateWave(graph, startVertex, visitVertex, adjustEdgeWeight, filterStates, reducedToRealLength, context);
}

// This implementation is based on the view that the A* algorithm
// is equivalent to Dijkstra's algorithm that is run on a reweighted
// version of the graph. If an edge (v, w) has length l(v, w), its reduced
// cost is l_r(v, w) = l(v, w) + pi(w) - pi(v), where pi() is any function
// that ensures l_r(v, w) >= 0 for every edge. We set pi() to calculate
// the shortest possible distance to a goal node, and this is a common
// heuristic that people use in A*.
//
// For a detailed explanation of the reweighting idea refer to David Eppstein's
// post "Reweighting a graph for faster shortest paths" at
// https://11011110.github.io/blog/2008/04/03/reweighting-graph-for.html
//
// For more information on A* refer to
// http://research.microsoft.com/pubs/154937/soda05.pdf
// http://www.cs.princeton.edu/courses/archive/spr06/cos423/Handouts/EPP%20shortest%20path%20algorithms.pdf

template <typename Vertex, typename Edge, typename Weight>
template <typename P>
typename AStarAlgorithm<Vertex, Edge, Weight>::Result AStarAlgorithm<Vertex, Edge, Weight>::FindPath(
    P & params, RoutingResult<Vertex, Weight> & result) const
{
  auto const epsilon = params.m_weightEpsilon;

  result.Clear();

  auto & graph = params.m_graph;
  auto const & finalVertex = params.m_finalVertex;
  auto const & startVertex = params.m_startVertex;

  Context context(graph);
  context.m_tree.SetMemoryLimit(params.m_labelsMemoryLimit);
  PeriodicPollCancellable periodicCancellable(params.m_cancellable);
  Result resultCode = Result::NoPath;

  auto const heuristicDiff = [&](Vertex const & vertexFrom, Vertex const & vertexTo)
  { return graph.HeuristicCostEstimate(vertexFrom, finalVertex) - graph.HeuristicCostEstimate(vertexTo, finalVertex); };

  auto const fullToReducedLength = [&](Vertex const & vertexFrom, Vertex const & vertexTo, Weight const length)
  { return length - heuristicDiff(vertexFrom, vertexTo); };

  auto const reducedToFullLength = [&](Vertex const & vertexFrom, Vertex const & vertexTo, Weight const reducedLength)
  { return reducedLength + heuristicDiff(vertexFrom, vertexTo); };

  auto visitVertex = [&](Vertex const & vertex)
  {
    if (periodicCancellable.IsCancelled())
    {
      resultCode = Result::Cancelled;
      return false;
    }

    params.m_onVisitedVertexCallback(vertex, finalVertex);

    if (vertex == finalVertex)
    {
      resultCode = Result::OK;
      return false;
    }

    return true;
  };

  auto const adjustEdgeWeight = [&](Vertex const & vertexV, Edge const & edge)
  {
    auto const reducedWeight = fullToReducedLength(vertexV, edge.GetTarget(), edge.GetWeight());

    CHECK_GREATER_OR_EQUAL(reducedWeight, -epsilon, ("Invariant violated."));

    return std::max(reducedWeight, kZeroDistance);
  };

  auto const reducedToRealLength = [&](State const & state)
  { return reducedToFullLength(startVertex, state.vertex, state.distance); };

  auto const filterStates = [&](State const & state)
  { return params.m_checkLengthCallback(reducedToRealLength(state)); };

  PropagateWave(graph, startVertex, visitVertex, adjustEdgeWeight, filterStates, reducedToRealLength, context);

  if (resultCode == Result::OK)
  {
    context.ReconstructPath(finalVertex, result.m_path);
    result.m_distance = reducedToFullLength(startVertex, finalVertex, context.GetDistance(finalVertex));

    if (!params.m_checkLengthCallback(result.m_distance))
      resultCode = Result::NoPath;
  }

  return resultCode;
}

template <typename Vertex, typename Edge, typename Weight>
template <typename P, typename OnRelaxed>
bool AStarAlgorithm<Vertex, Edge, Weight>::ExpandTop(P const & params, BidirectionalStepContext & wave,
                                                     typename Graph::EdgeListT & adj, OnRelaxed && onRelaxed)
{
  State const stateV = wave.queue.top();
  wave.queue.pop();

  if (!wave.tree.Close(stateV.vertex, stateV.distance))
    return false;

  wave.lastExpanded = stateV.vertex;
  wave.GetAdjacencyList(wave.graph, stateV, adj);
  RelaxEdges(params, wave, stateV, adj, [&](size_t i) { return wave.ConsistentHeuristic(adj[i].GetTarget()); },
             onRelaxed);
  return true;
}

template <typename Vertex, typename Edge, typename Weight>
template <typename P, typename GetHeuristic, typename OnRelaxed>
void AStarAlgorithm<Vertex, Edge, Weight>::RelaxEdges(P const & params, BidirectionalStepContext & wave,
                                                      State const & stateV, typename Graph::EdgeListT const & adj,
                                                      GetHeuristic && getHeuristic, OnRelaxed && onRelaxed)
{
  auto const epsilon = params.m_weightEpsilon;
  auto const & pV = stateV.heuristic;
  for (size_t i = 0; i < adj.size(); ++i)
  {
    auto const & edge = adj[i];
    State stateW(edge.GetTarget(), kZeroDistance);

    if (stateV.vertex == stateW.vertex)
      continue;

    auto const weight = edge.GetWeight();
    auto const pW = getHeuristic(i);
    auto const reducedWeight = weight + pW - pV;

    if (reducedWeight < -epsilon && params.m_badReducedWeight(reducedWeight, std::max(pW, pV)))
    {
      // Break in Debug, log in Release and safe continue: std::max(reducedWeight, kZeroDistance).
      LOG(LERROR,
          ("Invariant violated for:", "v =", stateV.vertex, "w =", stateW.vertex, "reduced weight =", reducedWeight));
    }

    stateW.distance = stateV.distance + std::max(reducedWeight, kZeroDistance);

    auto const fullLength = weight + stateV.distance + wave.pS - pV;
    if (!params.m_checkLengthCallback(fullLength))
      continue;

    if (!wave.tree.Relax(stateW.vertex, stateV.vertex, stateW.distance, epsilon))
      continue;

    stateW.heuristic = pW;
    onRelaxed(stateV, weight, stateW);

    if (stateW.vertex != wave.GetEndVertex())
    {
      if constexpr (kHasDeferredWeight)
        stateW.deferredWeight = edge.GetDeferredWeight();
      wave.queue.push(stateW);
    }
  }
}

template <typename Vertex, typename Edge, typename Weight>
template <class P, class Emitter>
typename AStarAlgorithm<Vertex, Edge, Weight>::Result AStarAlgorithm<Vertex, Edge, Weight>::FindPathBidirectionalEx(
    P & params, Emitter && emitter) const
{
  auto const epsilon = params.m_weightEpsilon;
  auto & graph = params.m_graph;
  auto const & finalVertex = params.m_finalVertex;
  auto const & startVertex = params.m_startVertex;

  BidirectionalStepContext forward(true /* forward */, startVertex, finalVertex, graph);
  BidirectionalStepContext backward(false /* forward */, startVertex, finalVertex, graph);
  forward.tree.SetMemoryLimit(params.m_labelsMemoryLimit);
  backward.tree.SetMemoryLimit(params.m_labelsMemoryLimit);

  bool foundAnyPath = false;
  bool foundAnyPathEver = false;
  bool isMeetingRejected = false;
  Weight bestPathReducedLength = kZeroDistance;
  Weight bestPathRealLength = kZeroDistance;
  Meeting bestMeeting;

  // To use the search code both for backward and forward directions
  // we keep the pointers to everything related to the search in the
  // 'current' and 'next' directions. Swapping these pointers indicates
  // changing the end we are searching from.
  BidirectionalStepContext * cur = &forward;
  BidirectionalStepContext * nxt = &backward;

  auto const EmitResult = [&forward, &backward, &bestPathRealLength, &bestMeeting, &emitter]()
  {
    // No problem if length check fails, but we still emit the result.
    // Happens with "transit" route because of length, haven't seen with regular car route.
    // ASSERT(params.m_checkLengthCallback(bestPathRealLength), ());

    RoutingResult<Vertex, Weight> result;
    bestMeeting.ReconstructPath(forward.tree, backward.tree, result.m_path);
    result.m_distance = bestPathRealLength;
    return emitter(std::move(result));
  };

  typename Graph::EdgeListT adj;

  // Before the first result, exhausting either queue proves that there is no path. The first exception is a meeting
  // with a restricted turn: a tree has only the shortest path to a vertex, and the restriction can stop this path. The
  // waves can still meet at another vertex of the exhausted tree. The second one is the forward queue with
  // |m_onlyBackwardReachesFinal|: while |finalVertex| is in the backward queue, i.e. until the first backward step,
  // this step can still connect it with the forward wave. This step isn't made for all searches: with a length limit,
  // the joined waves can give a path over the limit. If the emitter requests more results, the remaining wave may still
  // find alternatives by meeting vertices already visited by the exhausted wave, so continue until both queues are
  // empty.
  uint32_t steps = 0;
  PeriodicPollCancellable periodicCancellable(params.m_cancellable);

  while (!forward.queue.empty() || !backward.queue.empty())
  {
    if (!foundAnyPathEver && !isMeetingRejected)
    {
      if (backward.queue.empty())
        break;
      if (forward.queue.empty() && (!params.m_onlyBackwardReachesFinal || backward.queue.top().vertex != finalVertex))
        break;
    }

    ++steps;

    if (periodicCancellable.IsCancelled())
      return Result::Cancelled;

    if (steps % kQueueSwitchPeriod == 0)
      std::swap(cur, nxt);

    if (cur->queue.empty())
      std::swap(cur, nxt);

    if (foundAnyPath)
    {
      // The intuition behind this is that we cannot obtain a path shorter
      // than the left side of the inequality because that is how any path we find
      // will look like (see comment for curPathReducedLength below).
      // We do not yet have the proof that we will not miss a good path by doing so.

      // The shortest reduced path corresponds to the shortest real path
      // because the heuristic we use are consistent.
      // It would be a mistake to make a decision based on real path lengths because
      // several top states in a priority queue may have equal reduced path lengths and
      // different real path lengths.

      // With no opposite frontier, emit immediately so that later, possibly longer candidates can be considered.
      if (nxt->queue.empty() || cur->TopDistance() + nxt->TopDistance() >= bestPathReducedLength - epsilon)
      {
        if (EmitResult())
          return Result::OK;
        else
          foundAnyPath = false;
      }
    }

    auto const onRelaxed = [&](State const & stateV, Weight const & weight, State const & stateW)
    {
      auto const distance = nxt->tree.FindDistance(stateW.vertex);
      if (!distance)
        return;

      Weight const distW = *distance;
      // Reduced length that the path we've just found has in the original graph:
      // find the reduced length of the path's parts in the reduced forward and backward graphs.
      auto const curPathReducedLength = stateW.distance + distW;
      // No epsilon here: it is ok to overshoot slightly.
      if (foundAnyPath && !(bestPathReducedLength > curPathReducedLength))
        return;

      if (graph.AreWavesConnectible(forward.tree, stateW.vertex, backward.tree))
      {
        bestPathReducedLength = curPathReducedLength;

        bestPathRealLength = stateV.distance + weight + distW;
        bestPathRealLength += cur->pS - stateV.heuristic;
        bestPathRealLength += nxt->pS - nxt->ConsistentHeuristic(stateW.vertex);

        foundAnyPath = foundAnyPathEver = true;
        bestMeeting = Meeting(forward.tree, stateW.vertex, backward.tree);
      }
      else
        isMeetingRejected = true;
    };

    if (ExpandTop(params, *cur, adj, onRelaxed))
      params.m_onVisitedVertexCallback(cur->lastExpanded, cur->GetEndVertex());
  }

  if (foundAnyPath)
    (void)EmitResult();

  return foundAnyPathEver ? Result::OK : Result::NoPath;
}

// The waves don't depend on each other, except for the check if they have met. So both waves make a round of steps
// at the same time, then each one looks for its new labels in the tree of the other one, which doesn't change then.
// The number of steps doesn't depend on the time, so the result is the same in every run.
template <typename Vertex, typename Edge, typename Weight>
template <typename P>
typename AStarAlgorithm<Vertex, Edge, Weight>::Result AStarAlgorithm<Vertex, Edge, Weight>::FindPathInThreads(
    P & params, RoutingResult<Vertex, Weight> & result) const
{
  // The search finds out that the waves have met between the rounds only, so the first ones are short.
  uint32_t constexpr kMinRoundSteps = 128;
  uint32_t constexpr kMaxRoundSteps = 2048;
  // The largest number of queued vertices, for which the threads of one wave get the edges at once.
  size_t constexpr kBatchSize = 512;

  // A new label of a wave.
  struct Label
  {
    Vertex m_vertex;
    Weight m_distance;
    // Not reduced length of the path in this wave.
    Weight m_fullLength;
    // The distance of |m_vertex| in the other wave.
    Weight m_otherDistance = {};
  };

  // The edges of a queued vertex, which the threads of the wave get before its turn.
  struct Expansion
  {
    State m_state;
    typename Graph::EdgeListT m_adj;
    SmallList<Weight> m_heuristics;
    std::atomic_flag m_isTaken;
  };

  struct Wave
  {
    Wave(bool forward, P const & params, std::vector<Graph *> const & graphs)
      : m_context(forward, params.m_startVertex, params.m_finalVertex, *graphs.front())
      , m_graphs(graphs)
      , m_threads(graphs.size())
      , m_batch(graphs.size() > 1 ? kBatchSize : 0)
    {
      m_context.tree.SetMemoryLimit(params.m_labelsMemoryLimit);
      for (auto * graph : graphs)
        graph->SetAStarParents(forward, m_context.tree);
    }

    ~Wave()
    {
      for (auto * graph : m_graphs)
        graph->DropAStarParents();
    }

    BidirectionalStepContext m_context;
    std::vector<Graph *> const & m_graphs;
    ThreadTeam m_threads;
    std::vector<Expansion> m_batch;
    typename Graph::EdgeListT m_adj;
    std::vector<Label> m_labels;
  };

  CHECK(!params.m_forwardGraphs.empty() && params.m_forwardGraphs.front() == &params.m_graph, ());
  ASSERT(AreThreadGraphsDifferent(params), ());
  Wave forward(true /* forward */, params, params.m_forwardGraphs);
  Wave backward(false /* forward */, params, params.m_backwardGraphs);

  bool foundPath = false;
  bool isMeetingRejected = false;
  Weight bestReducedLength = kZeroDistance;
  Weight bestRealLength = kZeroDistance;
  Meeting bestMeeting;

  auto const expand = [&params](Wave & wave, uint32_t steps)
  {
    auto & context = wave.m_context;
    auto const onRelaxed = [&](State const & stateV, Weight const & weight, State const & stateW)
    {
      wave.m_labels.push_back(
          {stateW.vertex, stateW.distance, stateV.distance + weight + context.pS - stateV.heuristic});
    };

    wave.m_labels.clear();
    PeriodicPollCancellable periodicCancellable(params.m_cancellable);
    if (wave.m_batch.empty())
    {
      for (; steps > 0 && !context.queue.empty() && !periodicCancellable.IsCancelled(); --steps)
        ExpandTop(params, context, wave.m_adj, onRelaxed);
      return;
    }

    auto & queue = context.queue;
    for (uint32_t step = 0; step < steps && !queue.empty() && !params.m_cancellable.IsCancelled();)
    {
      // The farther a vertex is in the queue, the more likely it is reached by a shorter path before its turn.
      size_t const count = std::min({wave.m_batch.size(), size_t(steps - step), queue.size() / 4 + 1});
      for (size_t i = 0; i < count; ++i)
      {
        wave.m_batch[i].m_state = queue.top();
        wave.m_batch[i].m_isTaken.clear(std::memory_order_relaxed);
        queue.pop();
      }

      // Close roads belong to the same thread, as each graph has its own cache of the geometry.
      auto const getThread = [size = wave.m_threads.Size()](Vertex const & vertex, size_t idx)
      {
        if constexpr (requires { vertex.GetFeatureId(); })
          return vertex.GetFeatureId() / 64 % size;
        else
          return idx % size;
      };

      // The edges depend on the vertex, its distance and the path to it, which is final if the distance is.
      wave.m_threads.Run([&](size_t threadIdx)
      {
        Graph & graph = *wave.m_graphs[threadIdx];
        // A thread takes its own vertices first, then helps the others.
        for (bool const onlyOwn : {true, false})
        {
          for (size_t i = 0; i < count; ++i)
          {
            auto & expansion = wave.m_batch[i];
            if (onlyOwn && getThread(expansion.m_state.vertex, i) != threadIdx)
              continue;
            if (expansion.m_isTaken.test_and_set(std::memory_order_relaxed))
              continue;

            context.GetAdjacencyList(graph, expansion.m_state, expansion.m_adj);
            expansion.m_heuristics.clear();
            for (auto const & edge : expansion.m_adj)
              expansion.m_heuristics.push_back(context.ConsistentHeuristic(graph, edge.GetTarget()));
          }
        }
      });

      for (size_t i = 0; i < count; ++step)
      {
        if (step >= steps || periodicCancellable.IsCancelled())
        {
          for (; i < count; ++i)
            queue.push(wave.m_batch[i].m_state);
          break;
        }

        auto const & expansion = wave.m_batch[i];
        if (!queue.empty() && expansion.m_state > queue.top())
        {
          // This vertex was reached after the batch was taken.
          ExpandTop(params, context, wave.m_adj, onRelaxed);
          continue;
        }

        ++i;
        if (!context.tree.Close(expansion.m_state.vertex, expansion.m_state.distance))
          continue;

        context.lastExpanded = expansion.m_state.vertex;
        RelaxEdges(params, context, expansion.m_state, expansion.m_adj,
                   [&](size_t idx) { return expansion.m_heuristics[idx]; }, onRelaxed);
      }
    }
  };

  // Leaves the labels of better paths only.
  auto const findMeetings = [&](Wave & wave, Wave const & other)
  {
    size_t count = 0;
    for (auto & label : wave.m_labels)
    {
      auto const distance = other.m_context.tree.FindDistance(label.m_vertex);
      if (!distance || (foundPath && !(bestReducedLength > label.m_distance + *distance)))
        continue;
      label.m_otherDistance = *distance;
      wave.m_labels[count++] = label;
    }
    wave.m_labels.erase(wave.m_labels.begin() + count, wave.m_labels.end());
  };

  auto const takeBest = [&](Wave & wave, Wave & other)
  {
    for (auto const & label : wave.m_labels)
    {
      // Reduced length of the whole path, see FindPathBidirectionalEx.
      auto const reducedLength = label.m_distance + label.m_otherDistance;
      if (foundPath && !(bestReducedLength > reducedLength))
        continue;
      // A shorter path to the vertex was found in the same round. It has its own label and another parent.
      if (wave.m_context.tree.FindDistance(label.m_vertex) != label.m_distance)
        continue;
      if (!params.m_graph.AreWavesConnectible(forward.m_context.tree, label.m_vertex, backward.m_context.tree))
      {
        isMeetingRejected = true;
        continue;
      }

      foundPath = true;
      bestReducedLength = reducedLength;
      bestRealLength = label.m_fullLength + label.m_otherDistance;
      bestRealLength += other.m_context.pS - other.m_context.ConsistentHeuristic(label.m_vertex);
      bestMeeting = Meeting(forward.m_context.tree, label.m_vertex, backward.m_context.tree);
    }
  };

  ThreadTeam waves(2);
  for (uint64_t steps = 0;;)
  {
    bool const hasForward = !forward.m_context.queue.empty();
    bool const hasBackward = !backward.m_context.queue.empty();
    if (hasForward && hasBackward)
    {
      if (foundPath && forward.m_context.TopDistance() + backward.m_context.TopDistance() >=
                           bestReducedLength - params.m_weightEpsilon)
      {
        break;
      }
    }
    // One wave goes on alone only after a rejected meeting, see FindPathBidirectionalEx.
    else if (foundPath || !isMeetingRejected || (!hasForward && !hasBackward))
      break;

    auto const roundSteps = static_cast<uint32_t>(std::clamp<uint64_t>(steps / 8, kMinRoundSteps, kMaxRoundSteps));
    steps += roundSteps;

    waves.Run([&](size_t idx) { expand(idx == 0 ? forward : backward, roundSteps); });
    // Not before the round: a wave which is cancelled in it may have no expanded vertex for the visitor.
    if (params.m_cancellable.IsCancelled())
      return Result::Cancelled;

    waves.Run([&](size_t idx) { idx == 0 ? findMeetings(forward, backward) : findMeetings(backward, forward); });
    takeBest(forward, backward);
    takeBest(backward, forward);

    if (hasForward)
      params.m_onVisitedVertexCallback(forward.m_context.lastExpanded, forward.m_context.GetEndVertex());
    if (hasBackward)
      params.m_onVisitedVertexCallback(backward.m_context.lastExpanded, backward.m_context.GetEndVertex());
  }

  if (!foundPath)
    return Result::NoPath;

  bestMeeting.ReconstructPath(forward.m_context.tree, backward.m_context.tree, result.m_path);
  result.m_distance = bestRealLength;
  return Result::OK;
}

template <typename Vertex, typename Edge, typename Weight>
template <typename P>
typename AStarAlgorithm<Vertex, Edge, Weight>::Result AStarAlgorithm<Vertex, Edge, Weight>::AdjustRoute(
    P & params, std::vector<Edge> const & prevRoute, RoutingResult<Vertex, Weight> & result) const
{
  auto & graph = params.m_graph;
  auto const & startVertex = params.m_startVertex;
  CHECK(!prevRoute.empty(), ());

  result.Clear();

  bool wasCancelled = false;
  std::optional<Weight> minDistance;
  Vertex returnVertex;

  std::map<Vertex, Weight> remainingDistances;
  auto remainingDistance = kZeroDistance;

  for (auto it = prevRoute.crbegin(); it != prevRoute.crend(); ++it)
  {
    remainingDistances[it->GetTarget()] = remainingDistance;
    remainingDistance += it->GetWeight();
  }

  Context context(graph);
  context.m_tree.SetMemoryLimit(params.m_labelsMemoryLimit);
  PeriodicPollCancellable periodicCancellable(params.m_cancellable);

  auto visitVertex = [&](Vertex const & vertex)
  {
    if (periodicCancellable.IsCancelled())
    {
      wasCancelled = true;
      return false;
    }

    params.m_onVisitedVertexCallback(startVertex, vertex);

    auto it = remainingDistances.find(vertex);
    if (it != remainingDistances.cend())
    {
      auto const fullDistance = context.GetDistance(vertex) + it->second;
      if (!minDistance || fullDistance < *minDistance)
      {
        minDistance = fullDistance;
        returnVertex = vertex;
      }
    }

    return true;
  };

  auto const adjustEdgeWeight = [](Vertex const & /* vertex */, Edge const & edge) { return edge.GetWeight(); };

  auto const filterStates = [&](State const & state) { return params.m_checkLengthCallback(state.distance); };

  auto const reducedToRealLength = [&](State const & state) { return state.distance; };

  PropagateWave(graph, startVertex, visitVertex, adjustEdgeWeight, filterStates, reducedToRealLength, context);
  if (wasCancelled)
    return Result::Cancelled;

  if (!minDistance)
    return Result::NoPath;

  context.ReconstructPath(returnVertex, result.m_path);

  // Append remaining route.
  bool found = false;
  for (size_t i = 0; i < prevRoute.size(); ++i)
  {
    if (prevRoute[i].GetTarget() == returnVertex)
    {
      for (size_t j = i + 1; j < prevRoute.size(); ++j)
        result.m_path.push_back(prevRoute[j].GetTarget());

      found = true;
      break;
    }
  }

  CHECK(found, ("Can't find", returnVertex, ", prev:", prevRoute.size(), ", adjust:", result.m_path.size()));

  auto const & it = remainingDistances.find(returnVertex);
  CHECK(it != remainingDistances.end(), ());
  result.m_distance = context.GetDistance(returnVertex) + it->second;
  return Result::OK;
}
}  // namespace routing
