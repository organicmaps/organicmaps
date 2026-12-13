#include "routing/segmented_route.hpp"

#include "geometry/mercator.hpp"

#include "base/assert.hpp"

#include <algorithm>

namespace routing
{
SegmentedRoute::SegmentedRoute(m2::PointD const & start, m2::PointD const & finish,
                               std::vector<Route::SubrouteAttrs> const & subroutes, size_t firstStep)
  : m_start(start)
  , m_finish(finish)
  , m_firstStep(firstStep)
  , m_subroutes(subroutes)
{}

double SegmentedRoute::CalcDistance(m2::PointD const & point) const
{
  CHECK(!IsEmpty(), ());

  double result = mercator::DistanceOnEarth(point, m_start);
  for (auto const & step : m_steps)
    result = std::min(result, mercator::DistanceOnEarth(point, step.GetPoint()));

  return result;
}

std::span<SegmentedRoute::Step const> SegmentedRoute::GetSteps(size_t subrouteIdx) const
{
  auto const & subroute = GetSubroute(subrouteIdx);
  size_t const begin = std::max(m_firstStep, subroute.GetBeginSegmentIdx());
  size_t const end = subroute.GetEndSegmentIdx();
  if (begin >= end)
    return {};
  ASSERT_LESS_OR_EQUAL(end - m_firstStep, m_steps.size(), ());
  return std::span(m_steps).subspan(begin - m_firstStep, end - begin);
}

Route::SubrouteAttrs const & SegmentedRoute::GetSubroute(size_t i) const
{
  CHECK_LESS(i, m_subroutes.size(), ());
  return m_subroutes[i];
}
}  // namespace routing
