#pragma once

#include "routing/base/astar_graph.hpp"
#include "routing/base/astar_vertex_data.hpp"

#include "routing/fake_ending.hpp"
#include "routing/joint_segment.hpp"
#include "routing/segment.hpp"

#include "geometry/latlon.hpp"

#include "base/assert.hpp"

#include "3party/skarupke/flat_hash_map.hpp"

#include <algorithm>
#include <map>
#include <queue>
#include <vector>

namespace routing
{
template <typename Graph>
class IndexGraphStarterJoints : public AStarGraph<JointSegment, JointEdge, RouteWeight>
{
public:
  IndexGraphStarterJoints(Graph & graph, Segment const & startSegment, Segment const & endSegment);

  IndexGraphStarterJoints(Graph & graph, Segment const & startSegment);

  /// The same starter for another thread, |graph| is the graph of this thread.
  IndexGraphStarterJoints(IndexGraphStarterJoints const & other, Graph & graph)
    : m_graph(graph)
    , m_startJoint(other.m_startJoint)
    , m_endJoint(other.m_endJoint)
    , m_startSegment(other.m_startSegment)
    , m_endSegment(other.m_endSegment)
    , m_startPoint(other.m_startPoint)
    , m_endPoint(other.m_endPoint)
    , m_fakeJointSegments(other.m_fakeJointSegments)
    , m_startOutEdges(other.m_startOutEdges)
    , m_endOutEdges(other.m_endOutEdges)
    , m_fakeId(other.m_fakeId)
  {}

  ms::LatLon GetPoint(JointSegment const & jointSegment, bool front) const
  {
    // The progress is measured between these points. The loops at real endings have no direction to choose the front.
    if (jointSegment == m_startJoint)
      return m_startPoint;
    if (jointSegment == m_endJoint)
      return m_endPoint;

    return m_graph.GetPoint(GetSegmentFromJoint(jointSegment, !front /* start */), front);
  }
  JointSegment const & GetStartJoint() const { return m_startJoint; }
  JointSegment const & GetFinishJoint() const { return m_endJoint; }

  // AStarGraph overridings
  // @{
  RouteWeight HeuristicCostEstimate(Vertex const & from, Vertex const & to) override;

  void GetOutgoingEdgesList(astar::VertexData<Vertex, Weight> const & vertexData, EdgeListT & edges) override
  {
    GetEdgeList(vertexData, true /* isOutgoing */, edges);
  }

  void GetIngoingEdgesList(astar::VertexData<Vertex, Weight> const & vertexData, EdgeListT & edges) override
  {
    GetEdgeList(vertexData, false /* isOutgoing */, edges);
  }

  void SetAStarParents(bool forward, Parents & parents) override { m_graph.SetAStarParents(forward, parents); }

  void DropAStarParents() override { m_graph.DropAStarParents(); }

  bool AreWavesConnectible(Parents & forwardParents, Vertex const & commonVertex, Parents & backwardParents) override
  {
    auto const converter = [&](JointSegment & vertex)
    {
      if (!vertex.IsFake())
        return;

      auto const & fake = GetFakeSegmentSure(vertex);
      auto const & first = fake.GetSegment(true /* start */);
      if (first.IsRealSegment())
        vertex.AssignID(first);
      else
        vertex.AssignID(fake.GetSegment(false /* start */));
    };

    return m_graph.AreWavesConnectible(forwardParents, commonVertex, backwardParents, converter);
  }

  RouteWeight GetAStarWeightEpsilon() override { return m_graph.GetAStarWeightEpsilon(); }
  // @}

  std::vector<Segment> ReconstructPath(std::vector<JointSegment> const & joints) const;

  Segment const & GetSegmentOfFakeJoint(JointSegment const & joint, bool start) const
  {
    return GetFakeSegmentSure(joint).GetSegment(start);
  }
  Segment GetSegmentFromJoint(JointSegment const & joint, bool start) const
  {
    return joint.IsFake() ? GetSegmentOfFakeJoint(joint, start) : joint.GetSegment(start);
  }

private:
  static auto constexpr kInvalidId = JointSegment::kInvalidSegmentId;
  static auto constexpr kInvisibleEndId = kInvalidId - 1;
  static auto constexpr kInvisibleStartId = kInvalidId - 2;

  struct FakeJointSegment
  {
    Segment const & GetSegment(bool start) const { return start ? m_start : m_end; }

    Segment m_start;
    Segment m_end;
    std::vector<Segment> m_path;
    double m_finishFraction = 1.0;
  };

  void InitEnding(Segment const & ending, bool start);

  JointEdge const * FindEndingEdge(Segment const & segment, bool isOutgoing) const;

  void GetEdgeList(astar::VertexData<Vertex, Weight> const & vertexData, bool isOutgoing, EdgeListT & edges);

  /// \brief Makes BFS from |startSegment| in direction |fromStart| and find the closest segments
  /// which end RoadPoints are joints. Thus we build fake joint segments graph: its edges are added to
  /// |m_startOutEdges| or to |m_endOutEdges|.
  void FindFirstJoints(Segment const & startSegment, bool fromStart);

  FakeJointSegment const & GetFakeSegmentSure(JointSegment const & key) const
  {
    auto const it = m_fakeJointSegments.find(key);
    ASSERT(it != m_fakeJointSegments.end(), (key));
    return it->second;
  }

  Graph & m_graph;

  // Fake start and end joints.
  JointSegment m_startJoint;
  JointSegment m_endJoint;

  Segment m_startSegment;
  Segment m_endSegment;

  ms::LatLon m_startPoint;
  ms::LatLon m_endPoint;

  // A fake joint can span several features. Keep the original path alongside
  // its real endpoints, which are used to connect it to the routing graph.
  ska::flat_hash_map<JointSegment, FakeJointSegment> m_fakeJointSegments;

  // List of JointEdges that are outgoing from start.
  EdgeListT m_startOutEdges;
  // List of incoming to finish.
  EdgeListT m_endOutEdges;

  uint32_t m_fakeId = 0;
};

template <typename Graph>
IndexGraphStarterJoints<Graph>::IndexGraphStarterJoints(Graph & graph, Segment const & startSegment,
                                                        Segment const & endSegment)
  : m_graph(graph)
  , m_startSegment(startSegment)
  , m_endSegment(endSegment)
{
  InitEnding(startSegment, true /* start */);
  InitEnding(endSegment, false /* start */);
}

template <typename Graph>
IndexGraphStarterJoints<Graph>::IndexGraphStarterJoints(Graph & graph, Segment const & startSegment)
  : m_graph(graph)
  , m_startSegment(startSegment)
{
  InitEnding(startSegment, true /* start */);
}

template <typename Graph>
void IndexGraphStarterJoints<Graph>::InitEnding(Segment const & ending, bool start)
{
  auto & point = start ? m_startPoint : m_endPoint;
  point = m_graph.GetPoint(ending, true /* front */);

  auto & endingJoint = start ? m_startJoint : m_endJoint;
  Segment loop = ending;
  if (!ending.IsFakeCreated())
  {
    endingJoint = JointSegment::MakeFake(start ? kInvisibleStartId : kInvisibleEndId);
  }
  else
  {
    loop = start ? m_graph.GetStartSegment() : m_graph.GetFinishSegment();
    endingJoint = JointSegment::MakeFake(m_fakeId++);
  }
  m_fakeJointSegments.emplace(endingJoint, FakeJointSegment{loop, loop, {ending}});

  FindFirstJoints(ending, start);
}

template <typename Graph>
RouteWeight IndexGraphStarterJoints<Graph>::HeuristicCostEstimate(JointSegment const & from, JointSegment const & to)
{
  ASSERT(to == m_startJoint || to == m_endJoint, ("Invariant violated."));

  auto const fromSegment = from.IsFake() ? GetFakeSegmentSure(from).m_path.back() : from.GetSegment(false /* start */);

  return (to == m_endJoint) ? m_graph.HeuristicCostEstimate(fromSegment, m_endPoint)
                            : m_graph.HeuristicCostEstimate(fromSegment, m_startPoint);
}

template <typename Graph>
std::vector<Segment> IndexGraphStarterJoints<Graph>::ReconstructPath(std::vector<JointSegment> const & joints) const
{
  CHECK(!joints.empty(), ());
  std::vector<Segment> path;
  path.reserve(joints.size());

  for (auto const & joint : joints)
  {
    if (joint.IsFake())
    {
      // The zero-length loops at real endpoints exist only for the search.
      auto const id = joint.GetStartSegmentId();
      if (id == kInvisibleStartId || id == kInvisibleEndId)
        continue;

      // The loops at fake endpoints repeat the first or the last segment of the adjacent joint.
      auto const & part = GetFakeSegmentSure(joint).m_path;
      auto begin = part.begin();
      if (!path.empty() && path.back() == *begin)
        ++begin;
      path.insert(path.end(), begin, part.end());
      continue;
    }

    auto segment = joint.GetSegment(true /* start */);
    auto const last = joint.GetSegment(false /* start */);
    bool const forward = segment.GetSegmentIdx() < last.GetSegmentIdx();
    if (path.empty() || path.back() != segment)
      path.push_back(segment);
    while (segment != last)
    {
      segment.Next(forward);
      path.push_back(segment);
    }
  }
  return path;
}

template <typename Graph>
JointEdge const * IndexGraphStarterJoints<Graph>::FindEndingEdge(Segment const & segment, bool isOutgoing) const
{
  // Match the real end of a precomputed path to the opposite endpoint.
  auto const & endings = isOutgoing ? m_endOutEdges : m_startOutEdges;
  for (auto const & edge : endings)
    if (GetSegmentOfFakeJoint(edge.GetTarget(), isOutgoing) == segment)
      return &edge;
  return nullptr;
}

template <typename Graph>
void IndexGraphStarterJoints<Graph>::GetEdgeList(astar::VertexData<Vertex, Weight> const & vertexData, bool isOutgoing,
                                                 EdgeListT & edges)
{
  edges.clear();

  auto const & vertex = vertexData.m_vertex;
  if (vertex == m_startJoint || vertex == m_endJoint)
  {
    // The root is a zero-weight loop. The backward wave owes the first joint's cost on expansion.
    edges.append(vertex == m_startJoint ? m_startOutEdges : m_endOutEdges);
    if (!isOutgoing)
      for (auto & edge : edges)
        edge.SetIngoingWeight({});
    return;
  }

  auto const parentSegment = GetSegmentFromJoint(vertex, !isOutgoing /* start */);
  if (vertex.IsFake())
  {
    if (parentSegment == (isOutgoing ? m_endSegment : m_startSegment))
    {
      // This joint reaches the opposite endpoint. Only the backward wave still owes its cost.
      edges.emplace_back(isOutgoing ? m_endJoint : m_startJoint, vertexData.m_deferredWeight);
      return;
    }
    ASSERT_EQUAL(GetSegmentOfFakeJoint(vertex, isOutgoing), isOutgoing ? m_startSegment : m_endSegment, ());
  }

  typename Graph::WeightListT parentWeights;
  m_graph.GetEdgeList(vertexData, parentSegment, isOutgoing, edges, parentWeights);

  double const finishFraction = !isOutgoing && vertex.IsFake() ? GetFakeSegmentSure(vertex).m_finishFraction : 1.0;
  size_t const numEdges = edges.size();
  for (size_t i = 0; i < numEdges; ++i)
  {
    // Pay for the current joint and the turn. Defer the preceding joint's internal cost.
    if (!isOutgoing)
      edges[i].SetIngoingWeight(vertexData.m_deferredWeight +
                                parentWeights[i].ForSegmentFraction(finishFraction).GetTotal());

    auto const segment = GetSegmentFromJoint(edges[i].GetTarget(), isOutgoing);
    if (auto const * ending = FindEndingEdge(segment, isOutgoing))
    {
      // The two edges share their first segment and turn, but may end at different points.
      edges.push_back(*ending);
      if (isOutgoing)
      {
        auto const fraction = GetFakeSegmentSure(ending->GetTarget()).m_finishFraction;
        edges.back().GetWeight() += parentWeights[i].ForSegmentFraction(fraction).GetTotal();
      }
      else
        edges.back().SetIngoingWeight(edges[i].GetWeight());
    }
  }

  auto const vertexMwmId = vertex.GetMwmId();
  if (vertexMwmId != kFakeNumMwmId)
  {
    // Charge border crossings on the same transition in both directions, outside the deferred joint cost.
    for (auto & e : edges)
    {
      auto const targetMwmId = e.GetTarget().GetMwmId();
      if (targetMwmId != kFakeNumMwmId && vertexMwmId != targetMwmId)
        e.GetWeight() += m_graph.GetCrossBorderPenalty(vertexMwmId, targetMwmId);
    }
  }
}

template <typename Graph>
void IndexGraphStarterJoints<Graph>::FindFirstJoints(Segment const & startSegment, bool fromStart)
{
  Segment const & endSegment = fromStart ? m_endSegment : m_startSegment;

  std::queue<Segment> queue;
  queue.emplace(startSegment);

  std::map<Segment, Segment> parent;
  std::map<Segment, RouteWeight> weight;
  auto & result = fromStart ? m_startOutEdges : m_endOutEdges;

  auto const reconstructPath = [&parent, &startSegment, fromStart](Segment current)
  {
    std::vector<Segment> path;
    path.emplace_back(current);

    while (current != startSegment)
    {
      current = parent[current];
      path.emplace_back(current);
    }

    if (fromStart)
      std::reverse(path.begin(), path.end());
    return path;
  };

  uint32_t firstFeatureId = kInvalidFeatureId;
  auto const addFake = [&](Segment const & segment, Segment const & beforeConvert)
  {
    double const finishFraction =
        !fromStart && beforeConvert != segment ? GetSegmentLengthFraction(m_graph, beforeConvert, segment) : 1.0;
    auto const fakeJoint = JointSegment::MakeFake(m_fakeId++, fromStart ? firstFeatureId : kInvalidFeatureId);
    auto const & from = fromStart ? startSegment : segment;
    auto const & to = fromStart ? segment : startSegment;
    m_fakeJointSegments.emplace(fakeJoint, FakeJointSegment{from, to, reconstructPath(beforeConvert), finishFraction});
    result.emplace_back(fakeJoint, weight[beforeConvert]);
  };

  while (!queue.empty())
  {
    Segment segment = queue.front();
    queue.pop();
    Segment const beforeConvert = segment;

    bool const isRealPart = segment.IsFakeCreated() && m_graph.ConvertToReal(segment) &&
                            m_graph.GetPoint(beforeConvert, fromStart) == m_graph.GetPoint(segment, fromStart);

    // Get first real feature id and assign it below into future fake joint, that will pass over this feature.
    // Its important for IndexGraph::IsRestricted. See https://github.com/organicmaps/organicmaps/issues/1565.
    if (isRealPart && firstFeatureId == kInvalidFeatureId)
      firstFeatureId = segment.GetFeatureId();

    // The start is projected on the real finish, e.g. on the border segment of a cross-mwm leg. The search from
    // the finish doesn't see the projections, but the backward wave needs this joint too.
    // The opposite case is different: the projected finish is behind the end of the real start.
    bool const isStartOnFinish = fromStart && isRealPart && segment == endSegment;

    if (beforeConvert == endSegment || isStartOnFinish ||
        ((isRealPart || !beforeConvert.IsFakeCreated()) && m_graph.IsJoint(segment, fromStart)))
    {
      addFake(segment, beforeConvert);
      if (isStartOnFinish)
        m_endOutEdges.push_back(result.back());
      continue;
    }

    typename Graph::EdgeListT edges;
    m_graph.GetEdgesList(beforeConvert, fromStart, edges);

    for (auto const & edge : edges)
    {
      Segment child = edge.GetTarget();
      auto const & newWeight = weight[beforeConvert] + edge.GetWeight();
      if (weight.find(child) == weight.end() || weight[child] > newWeight)
      {
        parent[child] = beforeConvert;
        weight[child] = newWeight;
        queue.push(child);
      }
    }
  }
}
}  // namespace routing
