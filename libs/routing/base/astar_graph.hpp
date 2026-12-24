#pragma once

#include "routing/base/astar_vertex_data.hpp"
#include "routing/base/astar_weight.hpp"
#include "routing/base/small_list.hpp"

#include "3party/unordered_dense/include/ankerl/unordered_dense.h"

#include <algorithm>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace routing
{
namespace astar
{
// A relaxation updates both fields. Keep one copy of the vertex key per search direction.
template <typename Vertex, typename Weight>
class SearchTree
{
public:
  // Keep the lookup index dense. The labels stay in place when the index grows.
  SearchTree() { m_labels.max_load_factor(0.9f); }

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

  void AppendPathToRoot(Vertex const & vertex, std::vector<Vertex> & path) const
  {
    for (auto const * cur = &vertex; cur; cur = FindParent(*cur))
      path.push_back(*cur);
  }

  void ReconstructPath(Vertex const & vertex, std::vector<Vertex> & path) const
  {
    path.clear();
    AppendPathToRoot(vertex, path);
    std::reverse(path.begin(), path.end());
  }

private:
  struct Label
  {
    Vertex m_parent;
    Weight m_distance;
  };

  // A long route can visit millions of vertices. Larger segments amortize
  // allocations without copying all labels into a new table on rehash.
  static size_t constexpr kMaxSegmentBytes = 128 * 1024;
  using Labels = ankerl::unordered_dense::segmented_map<Vertex, Label, std::hash<Vertex>, std::equal_to<Vertex>,
                                                        std::allocator<std::pair<Vertex, Label>>,
                                                        ankerl::unordered_dense::bucket_type::group, kMaxSegmentBytes>;
  Labels m_labels;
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
