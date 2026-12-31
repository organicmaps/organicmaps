#pragma once

#include "routing/base/astar_progress.hpp"

#include "routing/router_delegate.hpp"

#include "geometry/point2d.hpp"

#include <cstdint>

namespace routing
{
template <typename Graph>
class JunctionVisitor
{
public:
  using Vertex = typename Graph::Vertex;

  JunctionVisitor(Graph & graph, RouterDelegate const & delegate, uint32_t visitPeriod,
                  AStarProgress * progress = nullptr)
    : m_graph(graph)
    , m_delegate(delegate)
    , m_visitPeriod(visitPeriod)
    , m_progress(progress)
  {}

  /// @param[in]  from  Current processing vertex.
  /// @param[in]  to    End vertex (final for forward and start for backward waves).
  void operator()(Vertex const & from, Vertex const & to)
  {
    ++m_visitCounter;
    if (m_visitCounter % m_visitPeriod != 0)
      return;

    auto const pointFrom = m_graph.GetPoint(from, true /* front */);
    m_delegate.OnPointCheck(pointFrom);

    if (!m_progress)
      return;

    auto const pointTo = m_graph.GetPoint(to, true /* front */);
    m_progress->UpdateProgress(pointFrom, pointTo);
    if (auto const percent = m_progress->GetPercentToReport())
      m_delegate.OnProgress(*percent);
  }

private:
  Graph & m_graph;
  RouterDelegate const & m_delegate;
  uint32_t m_visitCounter = 0;
  uint32_t m_visitPeriod;
  AStarProgress * m_progress;  // May be nullptr.
};
}  // namespace routing
