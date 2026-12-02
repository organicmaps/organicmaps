#include "testing/testing.hpp"

#include "map/accessibility.hpp"

#include "base/math.hpp"

namespace map_accessibility_tests
{
UNIT_TEST(AccessibleScroll_ScreenMovementAndStationaryCenter)
{
  ScreenBase screen;
  screen.SetFromRects(m2::AnyRectD(m2::RectD(-10, -10, 10, 10)), m2::RectD(0, 0, 100, 100));
  TEST_ALMOST_EQUAL_ABS(map_accessibility::ScrollDelta(screen, {0, 0}, {0, 1}), m2::PointD(0, 5), 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(map_accessibility::ScrollDelta(screen, {0, 0}, {0, 0}), m2::PointD(0, 0), 1e-9, ());
}

UNIT_TEST(AccessibleScroll_UsesRotatedScreenAxes)
{
  ScreenBase screen;
  screen.SetFromRects(m2::AnyRectD(m2::RectD(-10, -10, 10, 10)), m2::RectD(0, 0, 100, 100));
  TEST_ALMOST_EQUAL_ABS(map_accessibility::ScrollDelta(screen, {0, 0}, {-1, 0}), m2::PointD(5, 0), 1e-9, ());
  screen.Rotate(math::pi / 2);
  auto const delta = map_accessibility::ScrollDelta(screen, {0, 0}, {-1, 0});
  TEST_ALMOST_EQUAL_ABS(delta.x, 0.0, 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(std::abs(delta.y), 5.0, 1e-9, ());
}

UNIT_TEST(AccessibleScroll_UsesNearestWorldCopy)
{
  ScreenBase screen;
  screen.SetFromRects(m2::AnyRectD(m2::RectD(178, -2, 182, 2)), m2::RectD(0, 0, 100, 100));
  TEST_ALMOST_EQUAL_ABS(map_accessibility::ScrollDelta(screen, {180, 0}, {-179, 0}), m2::PointD(-25, 0), 1e-9, ());
}

UNIT_TEST(AccessibleLine_ClipsCrossingSegment)
{
  ScreenBase screen;
  m2::RectD const pixels(0, 0, 100, 100);
  screen.SetFromRects(m2::AnyRectD(m2::RectD(-10, -10, 10, 10)), pixels);
  map_accessibility::VisibleLinePoint point(screen, pixels);
  point.Add({-20, 0});
  point.Add({20, 0});
  TEST(point.Get(), ());
  TEST_ALMOST_EQUAL_ABS(*point.Get(), m2::PointD(0, 0), 1e-9, ());
}

UNIT_TEST(AccessibleLine_RejectsOffscreenGeometry)
{
  ScreenBase screen;
  m2::RectD const pixels(0, 0, 100, 100);
  screen.SetFromRects(m2::AnyRectD(m2::RectD(-10, -10, 10, 10)), pixels);
  map_accessibility::VisibleLinePoint point(screen, pixels);
  point.Add({-20, 15});
  point.Add({20, 15});
  TEST(!point.Get(), ());
}

UNIT_TEST(AccessibleLine_RespectsUncoveredViewport)
{
  ScreenBase screen;
  m2::RectD const pixels(0, 0, 100, 100);
  screen.SetFromRects(m2::AnyRectD(m2::RectD(-10, -10, 10, 10)), pixels);
  map_accessibility::VisibleLinePoint point(screen, m2::RectD(0, 0, 100, 40));
  point.Add({-20, 0});
  point.Add({20, 0});
  TEST(!point.Get(), ());
}

UNIT_TEST(AccessibleLine_Antimeridian)
{
  ScreenBase screen;
  m2::RectD const pixels(0, 0, 100, 100);
  screen.SetFromRects(m2::AnyRectD(m2::RectD(178, -2, 182, 2)), pixels);
  map_accessibility::VisibleLinePoint point(screen, pixels);
  point.Add({179, 0});
  point.Add({-179, 0});
  TEST(point.Get(), ());
  TEST_ALMOST_EQUAL_ABS(std::abs(point.Get()->x), 180.0, 1e-9, ());
}
}  // namespace map_accessibility_tests
