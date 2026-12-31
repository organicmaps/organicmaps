#include "testing/testing.hpp"

#include "drape_frontend/drape_frontend_tests/shape_test_fixture.hpp"
#include "drape_frontend/line_shape.hpp"
#include "drape_frontend/shape_view_params.hpp"
#include "drape_frontend/terrain_shade_shape.hpp"

#include "indexer/drawing_rule_def.hpp"

#include <cmath>
#include <cstdlib>
#include <vector>

namespace terrain_shade_gpu_test
{
UNIT_TEST(TerrainShade_ShadesAroundRoundJoins)
{
  uint32_t constexpr kSize = 200;
  float constexpr kHalfWidth = 12;
  dp::Color const kLineColor(200, 60, 60, 255);

  df::test_support::ShapeTestFixture fixture;
  fixture.Render("Terrain shade around round joins", kSize, kSize, [&](auto & f)
  {
    // A V-shaped road on top of the shade, as in the map: the join triangle sticks out below the vertex.
    df::LineViewParams params;
    params.m_tileCenter = {0, 0};
    params.m_color = kLineColor;
    params.m_width = 2 * kHalfWidth;
    params.m_depth = drule::kBaseDepthFg;
    params.m_depthLayer = df::DepthLayer::GeometryLayer;
    params.m_cap = dp::RoundCap;
    params.m_join = dp::RoundJoin;
    params.m_zoomLevel = 17;
    f.AddShape(
        make_unique_dp<df::LineShape>(m2::SharedSpline(std::vector<m2::PointD>{{-80, 40}, {0, 0}, {80, 40}}), params));

    // The slope faces away from the default light to cast a uniform shadow over the whole image.
    glsl::vec3 const normal(1, -1, 1);
    auto const vertex = [&](float x, float y)
    {
      return gpu::TerrainShadeVertex(
          glsl::vec3(x * df::kShapeCoordScalar, y * df::kShapeCoordScalar, drule::kMinLayeredDepthFg), normal);
    };
    float constexpr kHalfSize = kSize / 2.0f;
    auto const sw = vertex(-kHalfSize, -kHalfSize), se = vertex(kHalfSize, -kHalfSize);
    auto const ne = vertex(kHalfSize, kHalfSize), nw = vertex(-kHalfSize, kHalfSize);
    f.AddShape(make_unique_dp<df::TerrainShadeShape>(std::vector{sw, ne, se, sw, nw, ne}));
  });

  // World (x, y) is at the pixel (kSize / 2 + x, kSize / 2 - y).
  auto const & image = fixture.GetLastImage();
  auto const background = image.pixelColor(10, 190);
  TEST_LESS(background.red(), 250, ("The shadow must be visible"));

  auto const road = image.pixelColor(60, 80);
  TEST_EQUAL(road.red(), kLineColor.GetRed(), ("The road covers the shade"));
  TEST_EQUAL(road.green(), kLineColor.GetGreen(), ());

  // Below the vertex: inside the join triangle, but outside its circle and the segments.
  auto const corner = image.pixelColor(kSize / 2, kSize / 2 + 16);
  TEST_LESS_OR_EQUAL(std::abs(corner.red() - background.red()), 1, (corner.red(), background.red()));
  TEST_LESS_OR_EQUAL(std::abs(corner.green() - background.green()), 1, ());
  TEST_LESS_OR_EQUAL(std::abs(corner.blue() - background.blue()), 1, ());
}

UNIT_TEST(TerrainShade_IndexedGridMatchesFixedDiagonalTriangles)
{
  uint32_t constexpr kX = 128, kY = 25;
  auto const vertex = [](uint32_t x, uint32_t y)
  {
    // Nonuniform axes and nonlinear per-node lighting make the diagonal observable.
    float const px = -110.0f + 220.0f * x / kX;
    float const py = -100.0f + 200.0f * y * y / (kY * kY);
    glsl::vec3 const normal(0.6f * std::sin(x * 0.7f), 0.6f * std::cos(y * 0.8f), 1.0f);
    return gpu::TerrainShadeVertex(glsl::vec3(px * df::kShapeCoordScalar, py * df::kShapeCoordScalar, 0), normal);
  };
  df::test_support::ShapeTestFixture reference, grid;
  reference.Render("Terrain triangles", 256, 256, [&](auto & fixture)
  {
    std::vector<gpu::TerrainShadeVertex> vertices;
    for (uint32_t y = 0; y < kY; ++y)
      for (uint32_t x = 0; x < kX; ++x)
      {
        auto const sw = vertex(x, y), se = vertex(x + 1, y), ne = vertex(x + 1, y + 1), nw = vertex(x, y + 1);
        vertices.insert(vertices.end(), {sw, ne, se, sw, nw, ne});
      }
    fixture.AddShape(make_unique_dp<df::TerrainShadeShape>(std::move(vertices)));
  });
  grid.Render("Terrain grid", 256, 256, [&](auto & fixture)
  {
    std::vector<std::vector<gpu::TerrainShadeVertex>> rows;
    for (uint32_t y = 0; y < kY; ++y)
    {
      auto & row = rows.emplace_back();
      row.push_back(vertex(0, y + 1));
      for (uint32_t x = 0; x <= kX; ++x)
      {
        row.push_back(vertex(x, y + 1));
        row.push_back(vertex(x, y));
      }
    }
    // 259 vertices and 771 indices per row force several 5000-entry buffer
    // changes in the fixture; splitting a row would change its winding parity.
    fixture.AddShape(make_unique_dp<df::TerrainGridShadeShape>(std::move(rows)));
  });
  auto const & expected = reference.GetLastImage();
  auto const & actual = grid.GetLastImage();
  TEST(actual.size() == expected.size(), ());
  size_t shaded = 0;
  for (int y = 0; y < actual.height(); ++y)
    for (int x = 0; x < actual.width(); ++x)
    {
      auto const a = actual.pixelColor(x, y), b = expected.pixelColor(x, y);
      TEST_LESS_OR_EQUAL(std::abs(a.red() - b.red()), 1, (x, y));
      TEST_LESS_OR_EQUAL(std::abs(a.green() - b.green()), 1, (x, y));
      TEST_LESS_OR_EQUAL(std::abs(a.blue() - b.blue()), 1, (x, y));
      shaded += a.red() < 250;
    }
  TEST_GREATER(shaded, 100u, ("The comparison must render visible shading"));
}
}  // namespace terrain_shade_gpu_test
