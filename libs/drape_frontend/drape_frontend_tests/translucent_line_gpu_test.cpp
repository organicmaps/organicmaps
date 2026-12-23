#include "testing/testing.hpp"

#include "drape_frontend/drape_frontend_tests/shape_test_fixture.hpp"
#include "drape_frontend/line_shape.hpp"
#include "drape_frontend/visual_params.hpp"

#include "drape/color.hpp"

#include "geometry/point2d.hpp"

#include "base/math.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace translucent_line_gpu_test
{
using df::test_support::ShapeTestFixture;
using Points = std::vector<m2::PointD>;

uint32_t constexpr kWidth = 400;
uint32_t constexpr kHeight = 300;
int constexpr kZoom = 17;
uint8_t constexpr kAlpha = 178;  // 0.7, as for motorway links.

/// The plane is inclined, so w differs along the line. See ScreenBase::ApplyPerspective().
glsl::mat4 MakePerspective(float inclination)
{
  return {1, 0, 0, 0, 0, 1, 0, inclination, 0, 0, 1, 0, 0, 0, 0, 1};
}

/// Draws lines of one tile. Points are in pixels from the image center, y is up.
class Canvas
{
public:
  using DrawFn = std::function<void(Canvas &)>;

  static QImage Render(uint32_t width, uint32_t height, float inclination, DrawFn const & draw)
  {
    df::VisualParams::Init(1.0 /* visualScale */, 1024 /* tileSize */);
    ShapeTestFixture fixture;
    fixture.SetWorldToPixelScale(static_cast<float>(1.0 / df::GetScreenScale(kZoom)));
    fixture.SetPivotTransform(MakePerspective(inclination));
    fixture.Render("Translucent lines", width, height, [&draw](ShapeTestFixture & f)
    {
      Canvas canvas(f);
      draw(canvas);
    });
    return fixture.GetLastImage();
  }

  static df::LineViewParams MakeParams(float width, dp::LineCap cap, dp::Color color = {0, 0, 0, kAlpha})
  {
    df::LineViewParams params;
    params.m_tileCenter = {0, 0};
    params.m_color = color;
    params.m_width = width;
    params.m_depth = 250;
    params.m_depthLayer = df::DepthLayer::GeometryLayer;
    params.m_cap = cap;
    params.m_join = dp::RoundJoin;
    params.m_baseGtoPScale = 1.0 / df::GetScreenScale(kZoom);
    params.m_zoomLevel = kZoom;
    return params;
  }

  void Add(Points points, df::LineViewParams const & params, bool useDrawnLines = true)
  {
    for (auto & p : points)
      p *= df::GetScreenScale(kZoom);
    m_fixture.AddShape(
        make_unique_dp<df::LineShape>(m2::SharedSpline(points), params, useDrawnLines ? &m_drawnLines : nullptr));
  }

private:
  explicit Canvas(ShapeTestFixture & fixture) : m_fixture(fixture) {}

  ShapeTestFixture & m_fixture;
  df::TranslucentLines m_drawnLines;
};

/// \returns the color at |x|, |y| from the image center, y is up.
QRgb GetPixel(QImage const & image, int x, int y)
{
  return image.pixel(image.width() / 2 + x, image.height() / 2 - y);
}

/// A ramp with a node at each step, like in OSM.
Points MakeLoop(double radius, size_t nodes)
{
  Points points = {{-150, -radius}};
  for (size_t i = 0; i <= nodes; ++i)
  {
    double const angle = -math::pi / 2 + 1.5 * math::pi * i / nodes;
    points.emplace_back(radius * std::cos(angle), radius * std::sin(angle));
  }
  return points;
}

Points Shift(Points points, double x, double y)
{
  for (auto & p : points)
    p += m2::PointD(x, y);
  return points;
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

UNIT_TEST(TranslucentLine_JoinsBlendOnce)
{
  // Every render takes time, so check all the lines together.
  for (float const inclination : {0.0f, 0.31f})
  {
    auto const image = Canvas::Render(2 * kWidth, 3 * kHeight, inclination, [](Canvas & c)
    {
      c.Add(Shift(MakeLoop(80, 8), -200, 150), Canvas::MakeParams(24, dp::ButtCap));
      c.Add(Shift(MakeLoop(80, 24), 200, 150), Canvas::MakeParams(24, dp::RoundCap));
      // Segments are shorter than the width, so several joins overlap.
      c.Add(Shift(MakeLoop(80, 80), -200, -100), Canvas::MakeParams(30, dp::RoundCap));
      c.Add(Shift({{-150, -80}, {-80, 80}, {0, -80}, {80, 80}, {150, -80}}, 200, -100),
            Canvas::MakeParams(24, dp::ButtCap));
      // A dashed tunnel.
      auto params = Canvas::MakeParams(24, dp::ButtCap);
      params.m_pattern = {40, 6};
      c.Add(Shift(MakeLoop(80, 24), 0, -330), params);
    });
    CheckBlendedOnce(image, "Inclination " + std::to_string(inclination));

    if (inclination != 0)
      continue;
    // The first dash and gap of the tunnel, other lines are far from them.
    TEST_ALMOST_EQUAL_ABS(qRed(GetPixel(image, -130, -410)), 255 - kAlpha, 1, ());
    TEST_EQUAL(qRed(GetPixel(image, -107, -410)), 255, ());
    // Joins only cover these pixels: the outer side of a sharp bend and the round cap.
    TEST_ALMOST_EQUAL_ABS(qRed(GetPixel(image, 120, -13)), 255 - kAlpha, 1, ());
    TEST_ALMOST_EQUAL_ABS(qRed(GetPixel(image, 45, 70)), 255 - kAlpha, 1, ());
  }
}

// Ways which meet end to end, e.g. a ramp split into several ways, or in the middle of another way.
UNIT_TEST(TranslucentLine_DifferentLinesBlendOnce)
{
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
      auto const image = Canvas::Render(2 * kWidth, 4 * 200, inclination, [&](Canvas & c)
      {
        for (size_t i = 0; i < cases.size(); ++i)
        {
          double const x = i % 2 == 0 ? -200 : 200;
          double const y = 280 - 200.0 * (i / 2);
          for (auto const & points : cases[i])
            c.Add(Shift(points, x, y), Canvas::MakeParams(24, cap));
        }
      });
      CheckBlendedOnce(image, "Inclination " + std::to_string(inclination));
    }
  }
}

// Lines which overlap by their edges only.
UNIT_TEST(TranslucentLine_CloseLinesBlendOnce)
{
  auto const image = Canvas::Render(kWidth, kHeight, 0, [](Canvas & c)
  {
    auto const add = [&c](double y, float width)
    { c.Add({{-150, y}, {150, y}}, Canvas::MakeParams(width, dp::ButtCap)); };
    add(100, 12);
    add(90, 12);
    // A river and a stream in both orders.
    add(0, 10);
    add(-6.25, 4);
    add(-90, 4);
    add(-96.25, 10);
  });
  CheckBlendedOnce(image, "Close lines");
}

// Lines of different colors blend over each other, even if their styles have the same priority.
UNIT_TEST(TranslucentLine_DifferentColorsBlend)
{
  dp::Color const red(255, 0, 0, kAlpha);
  dp::Color const blue(0, 0, 255, kAlpha);
  int const once = 255 - kAlpha;
  int const twice = once * once / 255;
  Points const horizontal = {{-60, 0}, {60, 0}};
  Points const vertical = {{0, -60}, {0, 60}};
  // All levels are in use at the crossing.
  Points const horizontalBends = {{-60, 0}, {-12, 0}, {-4, 0}, {4, 0}, {12, 0}, {60, 0}};
  Points const verticalBends = {{0, -60}, {0, -12}, {0, -4}, {0, 4}, {0, 12}, {0, 60}};
  for (float const inclination : {0.0f, 0.31f})
  {
    auto const image = Canvas::Render(kWidth, 2 * kHeight, inclination, [&](Canvas & c)
    {
      auto const add = [&](Points const & points, double x, double y, dp::Color color)
      { c.Add(Shift(points, x, y), Canvas::MakeParams(16, dp::RoundCap, color)); };
      add(horizontal, -100, 100, red);
      add(vertical, -100, 100, blue);
      add(horizontalBends, 100, 100, red);
      add(vertical, 100, 100, blue);
      add(horizontal, -100, -100, red);
      add(verticalBends, -100, -100, blue);
      add(horizontalBends, 100, -100, red);
      add(verticalBends, 100, -100, blue);
    });
    for (int const x : {-100, 100})
    {
      for (int const y : {-100, 100})
      {
        // Undo the perspective.
        double const w = 1.0 + inclination * 2.0 * y / image.height();
        for (int const shift : {-4, 0, 4})
        {
          auto const color = GetPixel(image, math::iround((x + shift) / w), math::iround(y / w));
          TEST_ALMOST_EQUAL_ABS(qRed(color), once, 2, (inclination, x, y, shift));
          TEST_ALMOST_EQUAL_ABS(qGreen(color), twice, 2, (inclination, x, y, shift));
          TEST_ALMOST_EQUAL_ABS(qBlue(color), 255 - kAlpha * once / 255, 2, (inclination, x, y, shift));
        }
      }
    }
  }
}

// Lines drawn without the other ones of the tile, e.g. tracks, cover each other whatever nodes they have.
UNIT_TEST(TranslucentLine_TracksCoverEachOther)
{
  dp::Color const red(255, 0, 0, 128);
  dp::Color const blue(0, 0, 255, 128);
  auto const image = Canvas::Render(kWidth, kHeight, 0, [&](Canvas & c)
  {
    c.Add({{-150, 0}, {150, 0}}, Canvas::MakeParams(10, dp::ButtCap, red), false /* useDrawnLines */);
    c.Add({{-150, 0}, {-75, 0}, {0, 0}, {75, 0}, {150, 0}}, Canvas::MakeParams(10, dp::ButtCap, blue),
          false /* useDrawnLines */);
  });
  for (int const x : {-110, -40, 40, 110})
    TEST_EQUAL(GetPixel(image, x, 0), GetPixel(image, -120, 0), (x));
  TEST_GREATER(qBlue(GetPixel(image, 110, 0)), qRed(GetPixel(image, 110, 0)), ());
}

// A gap of one segment must not hide a dash of the next one at a bend.
UNIT_TEST(TranslucentLine_GapDoesNotHideDash)
{
  auto const render = [](bool isFirstOnly)
  {
    return Canvas::Render(kWidth, kHeight, 0, [isFirstOnly](Canvas & c)
    {
      auto params = Canvas::MakeParams(11.1f, dp::ButtCap);
      params.m_pattern = {24, 14};
      Points points = {{-114, 0}, {0, 0}, {0, -100}};
      if (isFirstOnly)
        points.pop_back();
      c.Add(points, params);
    });
  };
  // The first segment ends with a gap, and a dash starts right after the bend.
  auto const first = render(true /* isFirstOnly */);
  auto const both = render(false /* isFirstOnly */);
  TEST_EQUAL(qRed(GetPixel(first, -3, -3)), 255, ());
  for (int x = -4; x <= 3; ++x)
    for (int y = -4; y <= -1; ++y)
      TEST_ALMOST_EQUAL_ABS(qRed(GetPixel(both, x, y)), 255 - kAlpha, 1, (x, y));
}

UNIT_TEST(OpaqueLine_RoundJoinFillsCorner)
{
  auto const image = Canvas::Render(kWidth, kHeight, 0.3f, [](Canvas & c)
  { c.Add({{-100, 0}, {0, 0}, {0, 100}}, Canvas::MakeParams(24, dp::ButtCap, dp::Color::Black())); });
  // Only the round join covers this pixel outside both segment quads.
  TEST_EQUAL(qRed(GetPixel(image, 4, -4)), 0, ());
}
}  // namespace translucent_line_gpu_test
