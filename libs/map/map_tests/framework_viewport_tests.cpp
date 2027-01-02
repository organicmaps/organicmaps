#include "testing/testing.hpp"

#include "map/framework.hpp"

#include "geometry/any_rect2d.hpp"
#include "geometry/mercator.hpp"

#include "base/math.hpp"

namespace framework_viewport_tests
{
namespace
{
class TestFramework final : public Framework
{
public:
  TestFramework() : Framework({}, false /* loadMaps */) {}

  using Framework::OnViewportChanged;

  void SetViewport(ScreenBase const & screen, m2::RectD const & visibleViewport)
  {
    m_currentModelView = screen;
    m_visibleViewport = visibleViewport;
  }
};

// A pixel is ten times shorter than kMwmPointAccuracy.
ScreenBase GetHighZoomScreen(int width, int height)
{
  ScreenBase screen;
  screen.OnSize(0, 0, width, height);
  screen.SetFromParams(m2::PointD(10.0, 10.0), 0.0 /* angle */, 1e-6 /* scale */);
  return screen;
}
}  // namespace

UNIT_TEST(Framework_ViewportListener)
{
  auto screen = GetHighZoomScreen(1000, 1000);
  auto const point = screen.PtoG(m2::PointD(700.0, 300.0));

  size_t count = 0;
  TestFramework framework;
  framework.SetViewportListener([&count](ScreenBase const &) { ++count; });

  auto const check = [&](ScreenBase const & reported, size_t expectedCount, m2::PointD const & expectedPixel)
  {
    framework.OnViewportChanged(reported);
    TEST_EQUAL(count, expectedCount, (expectedPixel));
    TEST(m2::AlmostEqualAbs(framework.P3dtoG(expectedPixel), point, 1e-12), (expectedPixel));
  };

  check(screen, 1, {700.0, 300.0});
  check(screen, 1, {700.0, 300.0});

  auto nudged = screen;
  nudged.Move(0.25 /* dx */, 0.0 /* dy */);
  check(nudged, 1, {700.0, 300.0});

  screen.Move(1.0 /* dx */, 0.0 /* dy */);
  check(screen, 2, {701.0, 300.0});

  screen.Rotate(math::pi);
  check(screen, 3, {299.0, 700.0});

  // The screen center, which keeps its point, goes up by half a pixel.
  screen.OnSize(0, 0, 1000, 999);
  check(screen, 4, {299.0, 699.5});
}

UNIT_TEST(Framework_ViewportListener_3dPan)
{
  auto screen = GetHighZoomScreen(2520, 1080);
  screen.SetAutoPerspective(true);
  auto const point = screen.PtoG(screen.P3dtoP(m2::PointD(10.0, 1070.0)));

  size_t count = 0;
  TestFramework framework;
  framework.SetViewportListener([&count](ScreenBase const &) { ++count; });
  framework.OnViewportChanged(screen);
  framework.OnViewportChanged(screen);
  TEST_EQUAL(count, 1, ());

  // Less than half a pixel of the map plane moves the point by more than a pixel near the bottom of the view.
  screen.Move(-0.49 /* dx */, 0.49 /* dy */);
  framework.OnViewportChanged(screen);
  TEST_EQUAL(count, 2, ());
  m2::PointD const expectedPixel(8.985, 1070.507);
  TEST(m2::AlmostEqualAbs(framework.P3dtoG(expectedPixel), point, 1e-9), ());
}

UNIT_TEST(Framework_GetViewportCenter)
{
  m2::RectD const pixelRect(0.0, 0.0, 1000.0, 1000.0);
  m2::RectD const visibleViewport(0.0, 0.0, 1000.0, 700.0);
  m2::PointD const target(185.0, 5.0);
  double constexpr kEps = 1e-7;

  TestFramework framework;
  for (bool const perspective : {false, true})
  {
    ScreenBase screen;
    screen.OnSize(m2::RectI(pixelRect));
    screen.SetFromRects(m2::AnyRectD(m2::RectD(170.0, -10.0, 190.0, 10.0)), pixelRect);
    if (perspective)
      screen.ApplyPerspective(math::pi4, math::pi4, math::pi / 3.0);
    screen.MatchGandP3d(target, visibleViewport.Center());

    framework.SetViewport(screen, visibleViewport);
    auto const actual = framework.GetViewportCenter();
    TEST_ALMOST_EQUAL_ABS(actual.x, mercator::WrapX(target.x), kEps, (perspective));
    TEST_ALMOST_EQUAL_ABS(actual.y, target.y, kEps, (perspective));
  }
}
}  // namespace framework_viewport_tests
