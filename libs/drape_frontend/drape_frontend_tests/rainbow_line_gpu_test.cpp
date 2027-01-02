#include "testing/testing.hpp"

#include "drape_frontend/drape_frontend_tests/shape_test_fixture.hpp"
#include "drape_frontend/line_shape.hpp"
#include "drape_frontend/tile_key.hpp"

#include "drape/color.hpp"

#include "coding/point_coding.hpp"

#include "geometry/point2d.hpp"

#include <utility>
#include <vector>

namespace rainbow_line_gpu_test
{
m2::SharedSpline MakeSpline(std::vector<m2::PointD> const & points)
{
  return m2::SharedSpline(points);
}

df::LineViewParams MakeLineParams(dp::Color const & color, float width)
{
  df::LineViewParams params;
  params.m_tileCenter = {0, 0};
  params.m_color = color;
  params.m_width = width;
  params.m_depth = 0;
  params.m_depthTestEnabled = false;
  params.m_depthLayer = df::DepthLayer::GeometryLayer;
  params.m_minVisibleScale = 1;
  params.m_rank = 0;
  params.m_cap = dp::RoundCap;
  params.m_join = dp::RoundJoin;
  params.m_baseGtoPScale = 1.0;
  params.m_zoomLevel = 15;
  return params;
}

df::LineViewParams MakeRainbowParams(dp::RainbowColors const & colors, float stripeWidth)
{
  auto params = MakeLineParams(colors[0], stripeWidth * static_cast<float>(colors.size()));
  params.m_rainbowColors = colors;
  return params;
}
}  // namespace rainbow_line_gpu_test

// Renders rainbow lines through the real GPU shader pipeline using the texture-based approach.
// On headless Linux, run the rendering test preset under Xvfb (see docs/INSTALL.md).
UNIT_TEST(RainbowLineGpuTest)
{
  using namespace rainbow_line_gpu_test;

  df::test_support::ShapeTestFixture fixture;
  fixture.Render("RainbowLine GPU (texture-based)", 400, 300, [](df::test_support::ShapeTestFixture & f)
  {
    // -- 2-color horizontal rainbow line --
    {
      auto spline = MakeSpline({{-180, 100}, {180, 100}});
      auto params = MakeRainbowParams({dp::Color(220, 50, 50, 255), dp::Color(50, 50, 220, 255)}, 6);
      f.AddShape(make_unique_dp<df::LineShape>(spline, params));
    }

    // -- 3-color horizontal rainbow line --
    {
      auto spline = MakeSpline({{-180, 50}, {180, 50}});
      auto params =
          MakeRainbowParams({dp::Color(220, 50, 50, 255), dp::Color(50, 180, 50, 255), dp::Color(50, 50, 220, 255)}, 5);
      f.AddShape(make_unique_dp<df::LineShape>(spline, params));
    }

    // -- 4-color diagonal rainbow line --
    {
      auto spline = MakeSpline({{-180, -20}, {180, -80}});
      auto params = MakeRainbowParams({dp::Color(220, 50, 50, 255), dp::Color(50, 180, 50, 255),
                                       dp::Color(50, 50, 220, 255), dp::Color(220, 180, 50, 255)},
                                      4);
      f.AddShape(make_unique_dp<df::LineShape>(spline, params));
    }

    // -- Base gray line with 3-color rainbow overlay (simulating real usage) --
    {
      auto spline = MakeSpline({{-180, 0}, {180, 0}});
      f.AddShape(make_unique_dp<df::LineShape>(spline, MakeLineParams(dp::Color(180, 180, 180, 255), 14)));
      auto params =
          MakeRainbowParams({dp::Color(220, 50, 50, 255), dp::Color(50, 180, 50, 255), dp::Color(50, 50, 220, 255)}, 4);
      params.m_depth = 1;
      f.AddShape(make_unique_dp<df::LineShape>(spline, params));
    }

    // -- 4-color polyline with concave and convex angles --
    {
      auto spline = MakeSpline({{-180, -100}, {-60, -130}, {60, -100}, {180, -130}});
      auto params = MakeRainbowParams({dp::Color(220, 50, 50, 255), dp::Color(50, 180, 50, 255),
                                       dp::Color(50, 50, 220, 255), dp::Color(220, 180, 50, 255)},
                                      5);
      f.AddShape(make_unique_dp<df::LineShape>(spline, params));
    }
  });
}

UNIT_TEST(LineShape_GpuCloseVerticesAreKeptAtHighZooms)
{
  using namespace rainbow_line_gpu_test;

  // A pixel of a 1024 px tile on zoom 20, where the sides of the angles are shorter than the MWM point accuracy.
  double const pixel = df::TileKey(0, 0, 20).GetGlobalRect(false /* clipByDataMaxZoom */).SizeX() / 1024;
  TEST_LESS(12 * pixel, kMwmPointAccuracy, ());

  // A solid right angle to the left of the image center and a dashed one to the right.
  std::pair<int, dp::PenPatternT> const angles[] = {{-40, dp::PenPatternT{}}, {40, dp::PenPatternT{64, 1}}};

  df::test_support::ShapeTestFixture fixture;
  fixture.SetWorldToPixelScale(static_cast<float>(1 / pixel));
  fixture.Render("Line angles on zoom 20", 256, 256, [&](df::test_support::ShapeTestFixture & f)
  {
    for (auto const & [x, pattern] : angles)
    {
      auto params = MakeLineParams(dp::Color::Black(), 4);
      params.m_pattern = pattern;
      params.m_baseGtoPScale = 1 / pixel;
      std::vector<m2::PointD> path = {{x - 6.0, -6.0}, {x + 6.0, -6.0}, {x + 6.0, 6.0}};
      for (auto & p : path)
        p *= pixel;
      f.AddShape(make_unique_dp<df::LineShape>(MakeSpline(path), params));
    }
  });

  for (auto const & [x, pattern] : angles)
  {
    // The bottom side of the angle is drawn, not a diagonal through its center instead of both sides.
    auto color = fixture.GetLastImage().pixelColor(128 + x, 128 + 6);
    TEST(color == QColor(Qt::black), (x, color.red(), color.green(), color.blue()));
    color = fixture.GetLastImage().pixelColor(128 + x, 128);
    TEST(color == QColor(Qt::white), (x, color.red(), color.green(), color.blue()));
  }
}

UNIT_TEST(LineShape_GpuCollapsedTailHasEndCap)
{
  using namespace rainbow_line_gpu_test;

  // A pixel of a 512 px tile on zoom 19. The tail points are too close to the end of the only section,
  // and the last of them returns to it.
  double const pixel = df::TileKey(0, 0, 19).GetGlobalRect(false /* clipByDataMaxZoom */).SizeX() / 512;
  std::vector<m2::PointD> path = {{-20, 0}, {0, 0}, {0, 1}, {-1, 1}, {0, 0}};
  for (auto & p : path)
    p *= pixel;

  df::test_support::ShapeTestFixture fixture;
  fixture.SetWorldToPixelScale(static_cast<float>(1 / pixel));
  fixture.Render("Line with a collapsed tail", 64, 32, [&](df::test_support::ShapeTestFixture & f)
  {
    auto params = MakeLineParams(dp::Color::Black(), 8);
    params.m_baseGtoPScale = 1 / pixel;
    f.AddShape(make_unique_dp<df::LineShape>(MakeSpline(path), params));
  });

  // In the round cap, 2 pixels beyond the end of the line. The cap edge is antialiased.
  auto const color = fixture.GetLastImage().pixelColor(32 + 2, 16);
  TEST(color != QColor(Qt::white), (color.red(), color.green(), color.blue()));
}
