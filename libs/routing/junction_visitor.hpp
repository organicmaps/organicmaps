#pragma once

#include "routing/base/astar_progress.hpp"

#include "routing/router_delegate.hpp"

#include "geometry/point2d.hpp"

#include <cstdint>
#include <memory>

namespace routing
{
template <typename Graph>
class JunctionVisitor
{
public:
  using Vertex = typename Graph::Vertex;

  JunctionVisitor(Graph & graph, RouterDelegate const & delegate, uint32_t visitPeriod,
                  std::shared_ptr<AStarProgress> const & progress = nullptr)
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

    auto progress = m_progress.lock();
    if (!progress)
      return;

    auto const pointTo = m_graph.GetPoint(to, true /* front */);
    progress->UpdateProgress(pointFrom, pointTo);
    if (auto const percent = progress->GetPercentToReport())
      m_delegate.OnProgress(*percent);
  }

private:
  Graph & m_graph;
  RouterDelegate const & m_delegate;
  uint32_t m_visitCounter = 0;
  uint32_t m_visitPeriod;
  std::weak_ptr<AStarProgress> m_progress;
};
}  // namespace routing
