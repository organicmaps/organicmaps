#pragma once

#include "routing/base/astar_spill_log.hpp"
#include "routing/base/astar_weight.hpp"

#include "base/assert.hpp"

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#include "3party/unordered_dense/include/ankerl/unordered_dense.h"

namespace routing::astar
{
/// The index of reached vertices takes less memory for a vertex with an exact 64-bit code.
template <typename Vertex>
bool GetVertexCode(Vertex const & vertex, uint64_t & code)
{
  if constexpr (std::is_integral_v<Vertex>)
  {
    code = static_cast<uint64_t>(vertex);
    return true;
  }
  else if constexpr (requires {
                       { vertex.GetCode(code) } -> std::same_as<bool>;
                     })
    return vertex.GetCode(code);
  else
    return false;
}

/// The labels of a search in one direction: the best known distance and its predecessor.
/// - A queued vertex keeps its label in memory, a shorter path replaces it.
/// - The label of an expanded vertex is final. These labels are appended to a log in the order of
///   the expansion, which is the order of their distances, so the old part of the log is read rarely
///   and goes to a file.
/// An index of all reached vertices stays in memory, it has a place of the label for a vertex.
template <typename Vertex, typename Weight>
class SearchTree
{
public:
  // Keep the index dense, its entries stay in place when it grows.
  SearchTree() { m_codeIndex.max_load_factor(0.9f); }

  /// The labels of expanded vertices above the limit go to a temporary file.
  void SetMemoryLimit(size_t bytes) { m_expanded.SetMemoryLimit(bytes); }
  /// @note Used in tests only!
  size_t GetLabelsInFile() const { return m_expanded.SizeInFile(); }

  void Reset(Vertex const & root)
  {
    m_codeIndex.clear();
    m_index.clear();
    m_queued.clear();
    m_freeQueued.clear();
    m_expanded.Clear();
    // A* skips self edges, so a vertex can be its own parent only at the root.
    AddQueued(root, Label{root, GetAStarWeightZero<Weight>()});
  }

  /// Sets the label of |vertex|, unless it is expanded or |distance| is not shorter by more than |epsilon|.
  /// The first label stays on a tie: tied weights can differ in their parts, and Close() needs the same weight
  /// in the label and in the queue entry.
  /// @return false if the label was not set.
  bool Relax(Vertex const & vertex, Vertex const & parent, Weight const & distance, Weight const & epsilon)
  {
    uint32_t const * ref = FindRef(vertex);
    if (!ref)
    {
      AddQueued(vertex, Label{parent, distance});
      return true;
    }

    if (!IsQueued(*ref))
    {
      // Vertices are expanded in the order of their distances, so a later path is not shorter.
      // The labels in the file are not checked, it is slow.
      ASSERT(*ref < m_expanded.SizeInFile() || !(distance < m_expanded.Get(*ref).m_distance), ());
      return false;
    }

    Label & label = m_queued[*ref & ~kQueuedBit];
    if (distance >= label.m_distance - epsilon)
      return false;

    label = Label{parent, distance};
    return true;
  }

  /// Expands |vertex| with the |distance| of its first popped queue entry, which is the shortest one.
  /// @return false for a stale entry: the vertex is expanded already.
  bool Close(Vertex const & vertex, Weight const & distance)
  {
    uint32_t * ref = FindRef(vertex);
    ASSERT(ref, ());
    if (!IsQueued(*ref))
      return false;

    uint32_t const queuedIdx = *ref & ~kQueuedBit;
    ASSERT_EQUAL(distance, m_queued[queuedIdx].m_distance, ());
    ASSERT_LESS(m_expanded.Size(), kQueuedBit, ());
    *ref = m_expanded.PushBack(m_queued[queuedIdx]);
    m_freeQueued.push_back(queuedIdx);
    return true;
  }

  /// Adds a new |vertex| with its |parent|, to assemble a chain of parents by hand.
  /// @note Used in tests only!
  bool AddParent(Vertex const & vertex, Vertex const & parent)
  {
    if (FindRef(vertex))
      return false;

    AddQueued(vertex, Label{parent, {}});
    return true;
  }

  std::optional<Vertex> FindParent(Vertex const & vertex) const
  {
    auto const label = FindLabel(vertex);
    if (!label || label->m_parent == vertex)
      return {};
    return label->m_parent;
  }

  std::optional<Weight> FindDistance(Vertex const & vertex) const
  {
    auto const label = FindLabel(vertex);
    if (!label)
      return {};
    return label->m_distance;
  }

  void AppendPathToRoot(Vertex const & vertex, std::vector<Vertex> & path) const
  {
    for (std::optional<Vertex> cur = vertex; cur; cur = FindParent(*cur))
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

  // Halves of a code: an index entry takes 12 bytes, with a 64-bit key it would be 16.
  using CodeKey = std::pair<uint32_t, uint32_t>;
  static CodeKey SplitCode(uint64_t code) { return {static_cast<uint32_t>(code), static_cast<uint32_t>(code >> 32)}; }

  // A ref with this bit is an index in m_queued, without it a position in m_expanded.
  static uint32_t constexpr kQueuedBit = uint32_t(1) << 31;
  static bool IsQueued(uint32_t ref) { return (ref & kQueuedBit) != 0; }

  uint32_t const * FindRef(Vertex const & vertex) const
  {
    uint64_t code;
    if (GetVertexCode(vertex, code))
    {
      auto const it = m_codeIndex.find(SplitCode(code));
      return it == m_codeIndex.end() ? nullptr : &it->second;
    }

    auto const it = m_index.find(vertex);
    return it == m_index.end() ? nullptr : &it->second;
  }

  uint32_t * FindRef(Vertex const & vertex) { return const_cast<uint32_t *>(std::as_const(*this).FindRef(vertex)); }

  void AddQueued(Vertex const & vertex, Label const & label)
  {
    uint32_t queuedIdx;
    if (m_freeQueued.empty())
    {
      queuedIdx = static_cast<uint32_t>(m_queued.size());
      ASSERT_LESS(queuedIdx, kQueuedBit, ());
      m_queued.push_back(label);
    }
    else
    {
      queuedIdx = m_freeQueued.back();
      m_freeQueued.pop_back();
      m_queued[queuedIdx] = label;
    }

    uint64_t code;
    if (GetVertexCode(vertex, code))
      m_codeIndex.emplace(SplitCode(code), queuedIdx | kQueuedBit);
    else
      m_index.emplace(vertex, queuedIdx | kQueuedBit);
  }

  std::optional<Label> FindLabel(Vertex const & vertex) const
  {
    uint32_t const * ref = FindRef(vertex);
    if (!ref)
      return {};
    return IsQueued(*ref) ? m_queued[*ref & ~kQueuedBit] : m_expanded.Get(*ref);
  }

  // Reached vertices: the refs of the vertices with a code and of the others.
  ankerl::unordered_dense::segmented_map<CodeKey, uint32_t> m_codeIndex;
  ankerl::unordered_dense::map<Vertex, uint32_t> m_index;
  // Labels of queued vertices, the places of expanded ones are reused.
  std::vector<Label> m_queued;
  std::vector<uint32_t> m_freeQueued;
  // Labels of expanded vertices.
  SpillLog<Label> m_expanded;
};
}  // namespace routing::astar
