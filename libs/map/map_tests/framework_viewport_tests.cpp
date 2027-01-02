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
    auto const pixel = framework.GtoP3d(point);
    TEST(pixel, (expectedPixel));
    TEST(m2::AlmostEqualAbs(*pixel, expectedPixel, 1e-6), (*pixel, expectedPixel));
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
  auto const pixel = framework.GtoP3d(point);
  TEST(pixel, ());
  TEST(m2::AlmostEqualAbs(*pixel, expectedPixel, 1e-3), (*pixel));
}

UNIT_TEST(Framework_IsViewportInitialized)
{
  auto const screen = GetHighZoomScreen(1000, 1000);
  TestFramework framework;
  // The size of the default viewport.
  framework.OnSize(640, 480);
  TEST(!framework.IsViewportInitialized(), ());
  framework.OnSize(1000, 1000);
  TEST(!framework.IsViewportInitialized(), ());
  framework.OnViewportChanged(screen);
  TEST(framework.IsViewportInitialized(), ());

  // The surface comes back with the same size, as after the app was in the background.
  framework.OnSize(1000, 1000);
  TEST(framework.IsViewportInitialized(), ());

  // The surface comes back with another size, as after a rotation of the device: viewports of the old size, still on
  // their way from the drape engine, do not count.
  framework.OnSize(1000, 600);
  TEST(!framework.IsViewportInitialized(), ());
  auto moved = screen;
  moved.Move(10.0 /* dx */, 0.0 /* dy */);
  framework.OnViewportChanged(moved);
  TEST(!framework.IsViewportInitialized(), ());

  auto resized = moved;
  resized.OnSize(0, 0, 1000, 600);
  framework.OnViewportChanged(resized);
  TEST(framework.IsViewportInitialized(), ());
  auto const actual = framework.GtoP3d(resized.PtoG(m2::PointD(700.0, 300.0)));
  TEST(actual, ());
  TEST(m2::AlmostEqualAbs(*actual, m2::PointD(700.0, 300.0), 1e-6), (*actual));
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

UNIT_TEST(Framework_GtoP3d)
{
  m2::RectD const pixelRect(0.0, 0.0, 1000.0, 1000.0);
  // East of the antimeridian, where P3dtoG wraps the point to the other world copy.
  m2::PointD const pixel(800.0, 300.0);
  double constexpr kEps = 1e-3;

  TestFramework framework;
  for (bool const perspective : {false, true})
  {
    ScreenBase screen;
    screen.OnSize(m2::RectI(pixelRect));
    screen.SetFromRects(m2::AnyRectD(m2::RectD(170.0, -10.0, 190.0, 10.0)), pixelRect);
    if (perspective)
      screen.ApplyPerspective(math::pi4, math::pi4, math::pi / 3.0);

    TEST(screen.PixelRectIn3d().IsPointInside(pixel), (perspective));

    framework.SetViewport(screen, pixelRect);
    auto const geo = framework.P3dtoG(pixel);
    TEST_LESS(geo.x, 0.0, (perspective));
    auto const actual = framework.GtoP3d(geo);
    TEST(actual, (perspective));
    TEST_ALMOST_EQUAL_ABS(actual->x, pixel.x, kEps, (perspective));
    TEST_ALMOST_EQUAL_ABS(actual->y, pixel.y, kEps, (perspective));
  }
}

UNIT_TEST(Framework_GtoP3d_BehindCamera)
{
  m2::RectD const pixelRect(0.0, 0.0, 1000.0, 1000.0);
  // South of the camera, which in 3D sits south of the screen center and looks north.
  m2::PointD const behind = mercator::FromLatLon(41.89, 12.5);
  double constexpr kEps = 1e-3;

  TestFramework framework;
  for (bool const perspective : {false, true})
  {
    ScreenBase screen;
    screen.OnSize(m2::RectI(pixelRect));
    // The automatic perspective tilts the map by 45 degrees at this scale.
    screen.SetFromParams(mercator::FromLatLon(41.9, 12.5), 0.0 /* angle */, 3e-6 /* scale */);
    screen.SetAutoPerspective(perspective);
    TEST_EQUAL(screen.isPerspective(), perspective, ());
    framework.SetViewport(screen, pixelRect);

    // Off the screen but in front of the camera, beyond each edge.
    for (m2::PointD const pixel :
         {m2::PointD(500.0, -300.0), m2::PointD(1300.0, 500.0), m2::PointD(-300.0, 500.0), m2::PointD(500.0, 2000.0)})
    {
      auto const geo = framework.TryP3dtoG(pixel);
      TEST(geo, (perspective, pixel));
      auto const actual = framework.GtoP3d(*geo);
      TEST(actual, (perspective, pixel));
      TEST_ALMOST_EQUAL_ABS(actual->x, pixel.x, kEps, (perspective, pixel));
      TEST_ALMOST_EQUAL_ABS(actual->y, pixel.y, kEps, (perspective, pixel));
    }

    auto const actual = framework.GtoP3d(behind);
    if (perspective)
    {
      TEST(!actual, (*actual));
    }
    else
    {
      TEST(actual, ());
      TEST_GREATER(actual->y, pixelRect.maxY(), ());
    }
  }
}

UNIT_TEST(Framework_TryP3dtoG_Horizon)
{
  m2::RectD const pixelRect(0.0, 0.0, 1000.0, 1000.0);
  double constexpr kEps = 1e-3;
  // In 3D the horizon is above the view: about 366 pixels above at a 45 degree tilt, and 119 at 54 degrees.
  struct
  {
    double m_scale;
    m2::PointD m_ground;
    m2::PointD m_sky;
  } const cases[] = {{3e-6, {500.0, -300.0}, {500.0, -400.0}},
                     {1e-6, {500.0, -118.0}, {500.0, -118.8708930261553}},
                     {1e-6, {500.0, -100.0}, {500.0, -200.0}}};

  TestFramework framework;
  for (auto const & c : cases)
  {
    for (bool const perspective : {false, true})
    {
      ScreenBase screen;
      screen.OnSize(m2::RectI(pixelRect));
      screen.SetFromParams(mercator::FromLatLon(41.9, 12.5), 0.0 /* angle */, c.m_scale);
      screen.SetAutoPerspective(perspective);
      TEST_EQUAL(screen.isPerspective(), perspective, ());
      framework.SetViewport(screen, pixelRect);

      for (m2::PointD const pixel :
           {pixelRect.LeftTop(), pixelRect.RightTop(), pixelRect.LeftBottom(), pixelRect.RightBottom(), c.m_ground})
      {
        auto const geo = framework.TryP3dtoG(pixel);
        TEST(geo, (c.m_scale, perspective, pixel));
        auto const actual = framework.GtoP3d(*geo);
        TEST(actual, (c.m_scale, perspective, pixel));
        TEST(m2::AlmostEqualAbs(*actual, pixel, kEps), (c.m_scale, perspective, pixel, *actual));
      }

      auto const geo = framework.TryP3dtoG(c.m_sky);
      TEST_EQUAL(geo.has_value(), !perspective, (c.m_scale, mercator::ToLatLon(framework.P3dtoG(c.m_sky))));
    }
  }
}
}  // namespace framework_viewport_tests
