#pragma once

#include "routing/fake_edges_container.hpp"
#include "routing/routing_options.hpp"
#include "routing/segmented_route.hpp"

#include <memory>
#include <utility>

namespace routing
{
// Immutable state captured by a full route build and reused as the baseline for subsequent adjustments.
struct RouteAdjustmentContext
{
  RouteAdjustmentContext(SegmentedRoute && route, IndexGraphStarter && starter, RoadRoutingStrategy strategy,
                         RoutingOptions::RoadType avoidances)
    : m_route(std::move(route))
    , m_fakeEdges(std::move(starter))
    , m_strategy(strategy)
    , m_avoidances(avoidances)
  {}

  SegmentedRoute m_route;
  FakeEdgesContainer m_fakeEdges;
  RoadRoutingStrategy m_strategy;
  RoutingOptions::RoadType m_avoidances;
};

using RouteAdjustmentContextPtr = std::shared_ptr<RouteAdjustmentContext const>;
}  // namespace routing
