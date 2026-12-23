#pragma once

#include "routing/base/astar_vertex_data.hpp"
#include "routing/base/astar_weight.hpp"
#include "routing/base/small_list.hpp"

#include "3party/skarupke/bytell_hash_map.hpp"

namespace routing
{
namespace astar
{
// A relaxation updates both fields. Keep one copy of the vertex key per search direction.
template <typename Vertex, typename Weight>
class SearchTree
{
public:
  void Reset(Vertex const & root)
  {
    m_labels.clear();
    // A* skips self edges, so a vertex can be its own parent only at the root.
    Update(root, root, GetAStarWeightZero<Weight>());
  }

  void Update(Vertex const & vertex, Vertex const & parent, Weight const & distance)
  {
    m_labels.insert_or_assign(vertex, Label{parent, distance});
  }

  // Used to assemble a temporary chain for turn restriction checks.
  bool AddParent(Vertex const & vertex, Vertex const & parent)
  {
    return m_labels.emplace(vertex, Label{parent, {}}).second;
  }

  Vertex const * FindParent(Vertex const & vertex) const
  {
    auto const it = m_labels.find(vertex);
    if (it == m_labels.end() || it->second.m_parent == vertex)
      return nullptr;
    return &it->second.m_parent;
  }

  Weight const * FindDistance(Vertex const & vertex) const
  {
    auto const it = m_labels.find(vertex);
    return it == m_labels.end() ? nullptr : &it->second.m_distance;
  }

private:
  struct Label
  {
    Vertex m_parent;
    Weight m_distance;
  };
  ska::bytell_hash_map<Vertex, Label> m_labels;
};
}  // namespace astar

template <typename VertexType, typename EdgeType, typename WeightType>
class AStarGraph
{
public:
  using Vertex = VertexType;
  using Edge = EdgeType;
  using Weight = WeightType;

  using Parents = astar::SearchTree<Vertex, Weight>;

  using EdgeListT = SmallList<Edge>;

  virtual Weight HeuristicCostEstimate(Vertex const & from, Vertex const & to) = 0;

  virtual void GetOutgoingEdgesList(astar::VertexData<Vertex, Weight> const & vertexData, EdgeListT & edges) = 0;
  virtual void GetIngoingEdgesList(astar::VertexData<Vertex, Weight> const & vertexData, EdgeListT & edges) = 0;

  virtual void SetAStarParents(bool forward, Parents & parents);
  virtual void DropAStarParents();
  virtual bool AreWavesConnectible(Parents & forwardParents, Vertex const & commonVertex, Parents & backwardParents);

  virtual Weight GetAStarWeightEpsilon();

  virtual ~AStarGraph() = default;
};

template <typename VertexType, typename EdgeType, typename WeightType>
void AStarGraph<VertexType, EdgeType, WeightType>::SetAStarParents(bool /* forward */, Parents & /* parents */)
{}

template <typename VertexType, typename EdgeType, typename WeightType>
void AStarGraph<VertexType, EdgeType, WeightType>::DropAStarParents()
{}

template <typename VertexType, typename EdgeType, typename WeightType>
bool AStarGraph<VertexType, EdgeType, WeightType>::AreWavesConnectible(AStarGraph::Parents & /* forwardParents */,
                                                                       Vertex const & /* commonVertex */,
                                                                       AStarGraph::Parents & /* backwardParents */)
{
  return true;
}

template <typename VertexType, typename EdgeType, typename WeightType>
WeightType AStarGraph<VertexType, EdgeType, WeightType>::GetAStarWeightEpsilon()
{
  return routing::GetAStarWeightEpsilon<WeightType>();
}
}  // namespace routing
