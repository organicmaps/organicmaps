#include "testing/testing.hpp"

#include "drape_frontend/drape_frontend_tests/shape_test_fixture.hpp"
#include "drape_frontend/line_shape.hpp"

#include "drape/color.hpp"

#include "geometry/point2d.hpp"

#include "base/math.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace translucent_line_gpu_test
{
using df::test_support::ShapeTestFixture;

uint32_t constexpr kWidth = 400;
uint32_t constexpr kHeight = 300;
uint8_t constexpr kAlpha = 178;  // 0.7, as for motorway links.

df::LineViewParams MakeParams(float width, uint8_t alpha, dp::LineCap cap)
{
  df::LineViewParams params;
  params.m_tileCenter = {0, 0};
  params.m_color = dp::Color(0, 0, 0, alpha);
  params.m_width = width;
  params.m_depth = 250;
  params.m_depthLayer = df::DepthLayer::GeometryLayer;
  params.m_cap = cap;
  params.m_join = dp::RoundJoin;
  params.m_zoomLevel = 17;
  return params;
}

/// A ramp with a node at each step, like in OSM.
std::vector<m2::PointD> MakeLoop(double radius, size_t nodes)
{
  std::vector<m2::PointD> points = {{-150, -radius}};
  for (size_t i = 0; i <= nodes; ++i)
  {
    double const angle = -math::pi / 2 + 1.5 * math::pi * i / nodes;
    points.emplace_back(radius * std::cos(angle), radius * std::sin(angle));
  }
  return points;
}

/// The plane is inclined, so w differs along the line. See ScreenBase::ApplyPerspective().
glsl::mat4 MakePerspective(float inclination)
{
  return {1, 0, 0, 0, 0, 1, 0, inclination, 0, 0, 1, 0, 0, 0, 0, 1};
}

/// White background minus one blended black layer is the darkest allowed color.
void CheckBlendedOnce(QImage const & image, std::string const & name)
{
  int const once = 255 - kAlpha;
  size_t blendedOnce = 0;
  size_t blendedTwice = 0;
  for (int y = 0; y < image.height(); ++y)
  {
    for (int x = 0; x < image.width(); ++x)
    {
      int const value = qRed(image.pixel(x, y));
      blendedOnce += std::abs(value - once) <= 1 ? 1 : 0;
      blendedTwice += value < once - 1 ? 1 : 0;
    }
  }
  TEST_GREATER(blendedOnce, 1000, (name));
  TEST_EQUAL(blendedTwice, 0, (name));
}

std::vector<m2::PointD> Shift(std::vector<m2::PointD> points, double x, double y)
{
  for (auto & p : points)
    p += m2::PointD(x, y);
  return points;
}

UNIT_TEST(TranslucentLine_JoinsBlendOnce)
{
  // Every render takes time, so check all the lines together.
  for (float const inclination : {0.0f, 0.31f})
  {
    ShapeTestFixture fixture;
    fixture.SetPivotTransform(MakePerspective(inclination));
    fixture.Render("Translucent lines", 2 * kWidth, 3 * kHeight, [](ShapeTestFixture & f)
    {
      auto const add = [&f](std::vector<m2::PointD> const & points, float width, dp::LineCap cap)
      { f.AddShape(make_unique_dp<df::LineShape>(m2::SharedSpline(points), MakeParams(width, kAlpha, cap))); };
      add(Shift(MakeLoop(80, 8), -200, 150), 24, dp::ButtCap);
      add(Shift(MakeLoop(80, 24), 200, 150), 24, dp::RoundCap);
      // Segments are shorter than the width, so several joins overlap.
      add(Shift(MakeLoop(80, 80), -200, -100), 30, dp::RoundCap);
      add(Shift({{-150, -80}, {-80, 80}, {0, -80}, {80, 80}, {150, -80}}, 200, -100), 24, dp::ButtCap);
      // A dashed tunnel.
      auto params = MakeParams(24, kAlpha, dp::ButtCap);
      params.m_pattern = {40, 6};
      f.AddShape(make_unique_dp<df::LineShape>(m2::SharedSpline(Shift(MakeLoop(80, 24), 0, -330)), params));
    });
    CheckBlendedOnce(fixture.GetLastImage(), "Inclination " + std::to_string(inclination));
  }
}

// Ways which meet end to end, e.g. a ramp split into several ways, or in the middle of another way.
UNIT_TEST(TranslucentLine_DifferentLinesBlendOnce)
{
  using Points = std::vector<m2::PointD>;
  auto const reversed = [](Points points)
  {
    std::reverse(points.begin(), points.end());
    return points;
  };
  Points const left = {{-150, -60}, {-100, -40}, {-50, -20}, {0, 0}};
  Points const right = {{0, 0}, {50, -20}, {100, -40}, {150, -60}};
  Points const top = {{0, 0}, {3, 40}, {0, 80}};
  Points const loop = MakeLoop(60, 24);
  std::vector<std::vector<Points>> const cases = {
      {left, right},
      {right, left},
      {reversed(left), right, top},
      {top, reversed(right), left},
      // In the middle of a segment.
      {{{-150, 0}, {150, 0}}, top},
      {top, {{-150, 0}, {150, 0}}},
      // Short ways.
      {left, {{0, 0}, {8, 0}}, {{8, 0}, {16, 2}}, Shift(right, 16, 2)},
      // One ramp split at a bend.
      {{loop.begin(), loop.begin() + 16}, {loop.begin() + 15, loop.end()}},
  };
  for (float const inclination : {0.0f, 0.31f})
  {
    for (auto const cap : {dp::RoundCap, dp::ButtCap})
    {
      ShapeTestFixture fixture;
      fixture.SetPivotTransform(MakePerspective(inclination));
      fixture.Render("Meeting lines", 2 * kWidth, 4 * 200, [&](ShapeTestFixture & f)
      {
        df::TranslucentLines drawnLines;
        for (size_t i = 0; i < cases.size(); ++i)
        {
          double const x = i % 2 == 0 ? -200 : 200;
          double const y = 280 - 200.0 * (i / 2);
          for (auto const & points : cases[i])
            f.AddShape(make_unique_dp<df::LineShape>(m2::SharedSpline(Shift(points, x, y)), MakeParams(24, kAlpha, cap),
                                                     &drawnLines));
        }
      });
      CheckBlendedOnce(fixture.GetLastImage(), "Inclination " + std::to_string(inclination));
    }
  }
}

UNIT_TEST(OpaqueLine_HasNoGaps)
{
  ShapeTestFixture fixture;
  fixture.SetPivotTransform(MakePerspective(0.3f));
  auto const points = MakeLoop(80, 24);
  fixture.Render("Opaque ramp", kWidth, kHeight, [&](ShapeTestFixture & f)
  { f.AddShape(make_unique_dp<df::LineShape>(m2::SharedSpline(points), MakeParams(24, 255, dp::ButtCap))); });
  size_t black = 0;
  auto const & image = fixture.GetLastImage();
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width(); ++x)
      black += qRed(image.pixel(x, y)) == 0 ? 1 : 0;
  TEST_GREATER(black, 1000, ());
}
}  // namespace translucent_line_gpu_test
