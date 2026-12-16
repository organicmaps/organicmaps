#pragma once

#include "geometry/mercator.hpp"
#include "geometry/rect_intersect.hpp"
#include "geometry/screenbase.hpp"

#include <algorithm>
#include <limits>
#include <optional>

namespace map_accessibility
{
inline m2::PointD ScrollDelta(ScreenBase const & screen, m2::PointD const & center, m2::PointD previous)
{
  previous = mercator::NearestWorldCopy(previous, center.x);
  auto const project = [&](m2::PointD const & point) { return screen.PtoP3d(screen.GtoP(point)); };
  return project(center) - project(previous);
}

// One representative point per visible feature; clip real segments, not their bounding rectangle.
class VisibleLinePoint
{
public:
  VisibleLinePoint(ScreenBase const & screen, m2::RectD const & viewport) : m_screen(screen), m_viewport(viewport) {}

  void Add(m2::PointD const & point)
  {
    auto const current = mercator::NearestWorldCopy(point, m_previous ? m_previous->x : m_screen.GetOrg().x);
    auto const previous = m_previous;
    m_previous = current;
    if (!previous)
      return;
    auto a = *previous;
    auto b = current;
    if (!m2::Intersect(m_screen.ClipRect(), a, b))
      return;
    a = m_screen.GtoP(a);
    b = m_screen.GtoP(b);
    if (m_screen.IsReverseProjection3d(a) || m_screen.IsReverseProjection3d(b))
      return;
    a = m_screen.PtoP3d(a);
    b = m_screen.PtoP3d(b);
    if (!m2::Intersect(m_viewport, a, b))
      return;
    auto const delta = b - a;
    auto const length = delta.SquaredLength();
    double const fraction = length == 0 ? 0 : std::clamp(DotProduct(m_viewport.Center() - a, delta) / length, 0.0, 1.0);
    auto const pixel = a + delta * fraction;
    auto const distance = pixel.SquaredLength(m_viewport.Center());
    if (distance >= m_nearest)
      return;
    m_nearest = distance;
    auto const p = m_screen.PtoG(m_screen.P3dtoP(pixel));
    m_position = m2::PointD(mercator::WrapX(p.x), p.y);
  }

  std::optional<m2::PointD> const & Get() const { return m_position; }

private:
  ScreenBase const & m_screen;
  m2::RectD const & m_viewport;
  std::optional<m2::PointD> m_previous;
  std::optional<m2::PointD> m_position;
  double m_nearest = std::numeric_limits<double>::max();
};
}  // namespace map_accessibility
