#include "testing/testing.hpp"

#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"
#include "drape_frontend/tile_utils.hpp"
#include "drape_frontend/user_mark_generator.hpp"
#include "drape_frontend/user_mark_shapes.hpp"

#include "drape/drape_tests/testing_graphics_context.hpp"

#include "geometry/clipping.hpp"

#include <cmath>
#include <utility>
#include <vector>

namespace user_line_render_params_tests
{
using df::test_support::VisualParamsFixture;

UNIT_TEST(UserLineRenderParams_SkipsUnrenderableLines)
{
  for (auto const & points :
       std::vector<std::vector<m2::PointD>>{{}, {{0, 0}}, {{0, 0}, {0, 0}}, {{0, 0}, {1e-8, 0}, {0, 0}}})
  {
    df::UserLineRenderParams params;
    params.AddSpline(points);
    TEST(params.m_splines.empty(), (points));
  }
}

UNIT_TEST(UserLineRenderParams_NormalizesConsecutivePositions)
{
  df::UserLineRenderParams params;
  params.AddSpline({{0, 0}, {0, 0}, {1e-8, 0}, {1, 0}, {1, 0}, {1, 1}, {1, 1}});
  TEST_EQUAL(params.m_splines.size(), 1, ());
  TEST_EQUAL(params.m_splines.front().m_spline->GetPath(), (std::vector<m2::PointD>{{0, 0}, {1, 0}, {1, 1}}), ());
  TEST_ALMOST_EQUAL_ABS(params.m_splines.front().m_spline->GetLength(), 2.0, 1e-12, ());
}

UNIT_TEST(UserLineRenderParams_PreservesLoopsAndDisconnectedSections)
{
  df::UserLineRenderParams params;
  params.AddSpline({{0, 0}, {1, 0}, {0, 0}});
  params.AddSpline({});
  params.AddSpline({{10, 0}, {10, 0}});
  params.AddSpline({{20, 0}, {21, 0}});
  TEST_EQUAL(params.m_splines.size(), 2, ());
  TEST_EQUAL(params.m_splines[0].m_spline->GetPath(), (std::vector<m2::PointD>{{0, 0}, {1, 0}, {0, 0}}), ());
  TEST_EQUAL(params.m_splines[1].m_spline->GetPath(), (std::vector<m2::PointD>{{20, 0}, {21, 0}}), ());
  for (auto const & piece : params.m_splines)
  {
    TEST_EQUAL(piece.m_sourceOffset, 0.0, ());
    TEST_EQUAL(piece.m_sourceLength, piece.m_spline->GetLength(), ());
  }
}

UNIT_TEST(UserLineRenderParams_AntimeridianClipping)
{
  for (double const direction : {-1.0, 1.0})
  {
    df::UserLineRenderParams params;
    params.AddSpline({{direction * 170, 5}, {-direction * 170, 15}});
    TEST_EQUAL(params.m_splines.size(), 2, (direction));
    for (size_t i = 0; i < params.m_splines.size(); ++i)
    {
      auto const & spline = params.m_splines[i].m_spline;
      double const side = i == 0 ? direction : -direction;
      m2::RectD const tile(side * 177.5 - 2.5, 0, side * 177.5 + 2.5, 20);
      auto const clipped = m2::ClipSplineByRect(tile, spline);
      TEST_EQUAL(clipped.size(), 1, (direction, i));
      TEST_ALMOST_EQUAL_ABS(clipped.front()->GetLength(), m2::PointD(5, 2.5).Length(), 1e-10, (direction, i));
      TEST(m2::ClipSplineByRect({-10, 0, 10, 20}, spline).empty(), (direction, i));
    }
  }
}

UNIT_TEST(UserLineRenderParams_AntimeridianGeometry)
{
  using Path = std::vector<m2::PointD>;
  struct Case
  {
    Path m_points;
    std::vector<Path> m_expected;
  };
  Case const cases[] = {
      {{{170, 0}, {-170, 10}}, {{{170, 0}, {180, 5}}, {{-180, 5}, {-170, 10}}}},
      {{{-170, 0}, {170, 10}}, {{{-170, 0}, {-180, 5}}, {{180, 5}, {170, 10}}}},
      {{{530, 0}, {550, 10}}, {{{170, 0}, {180, 5}}, {{-180, 5}, {-170, 10}}}},
      {{{170, 0}, {180, 10}, {-170, 20}}, {{{170, 0}, {180, 10}}, {{-180, 10}, {-170, 20}}}},
      {{{-170, 0}, {-180, 10}, {170, 20}}, {{{-170, 0}, {-180, 10}}, {{180, 10}, {170, 20}}}},
      {{{180, 0}, {-179, 10}}, {{{-180, 0}, {-179, 10}}}},
      {{{-180, 0}, {179, 10}}, {{{180, 0}, {179, 10}}}},
      {{{179, 0}, {-180, 10}}, {{{179, 0}, {180, 10}}}},
      {{{-179, 0}, {180, 10}}, {{{-179, 0}, {-180, 10}}}},
      {{{180, 0}, {360, 10}}, {{{-180, 0}, {0, 10}}}},
      {{{-180, 0}, {-360, 10}}, {{{180, 0}, {0, 10}}}},
      {{{180, 0}, {0, 10}}, {{{180, 0}, {0, 10}}}},
      {{{-180, 0}, {0, 10}}, {{{-180, 0}, {0, 10}}}},
      {{{180, 0}, {-180, 10}, {-179, 20}}, {{{180, 0}, {180, 10}}, {{-180, 10}, {-179, 20}}}},
      {{{170, 0}, {-170, 10}, {170, 20}},
       {{{170, 0}, {180, 5}}, {{-180, 5}, {-170, 10}, {-180, 15}}, {{180, 15}, {170, 20}}}},
      {{{170, 0}, {-170, 10}, {-10, 20}, {150, 30}, {-170, 40}},
       {{{170, 0}, {180, 5}}, {{-180, 5}, {-170, 10}, {-10, 20}, {150, 30}, {180, 37.5}}, {{-180, 37.5}, {-170, 40}}}},
      {{{170, 0}, {-10, 10}}, {{{170, 0}, {-10, 10}}}},
      {{{180, 0}, {-180, 0}}, {}},
      {{{170, 0}, {-190, 0}}, {}},
  };
  for (auto const & [points, expected] : cases)
  {
    df::UserLineRenderParams params;
    params.AddSpline(points);
    TEST_EQUAL(params.m_splines.size(), expected.size(), (points));
    for (size_t i = 0; i < expected.size(); ++i)
      TEST_EQUAL(params.m_splines[i].m_spline->GetPath(), expected[i], (points, i));
  }
}

UNIT_TEST(UserLineRenderParams_ArrowSpacingAcrossAntimeridian)
{
  df::UserLineRenderParams reference;
  reference.AddSpline({{0, 5}, {20, 5}});
  auto const & whole = reference.m_splines.front();
  for (double const direction : {-1.0, 1.0})
  {
    df::UserLineRenderParams params;
    params.AddSpline({{direction * 170, 5}, {-direction * 170, 5}});
    TEST_EQUAL(params.m_splines.size(), 2, (direction));
    for (size_t i = 0; i < params.m_splines.size(); ++i)
    {
      auto const & piece = params.m_splines[i];
      TEST_EQUAL(piece.m_sourceOffset, i * 10.0, (direction, i));
      TEST_EQUAL(piece.m_sourceLength, 20.0, (direction, i));
      for (double const scale : {0.1, 0.2, 1.0})
        for (double const clippedOffset : {0.0, 3.0, 9.0})
          TEST_ALMOST_EQUAL_ABS(piece.GetArrowOffset(clippedOffset, scale, 96.0f),
                                whole.GetArrowOffset(i * 10.0 + clippedOffset, scale, 96.0f), 1e-5f,
                                (direction, i, scale, clippedOffset));
    }
    // A 100-pixel section gets one arrow at 48 px, with no second arrow in the other half.
    TEST_ALMOST_EQUAL_ABS(params.m_splines[0].GetArrowOffset(0, 0.2, 96), 48.0f, 1e-5f, (direction));
    TEST_ALMOST_EQUAL_ABS(params.m_splines[1].GetArrowOffset(0, 0.2, 96), 94.0f, 1e-5f, (direction));
  }
}

UNIT_TEST(UserLineRenderParams_ArrowCenterAfterSimplification)
{
  std::vector<m2::PointD> points{{0, 0}, {1, 0}};
  for (int i = 0; i < 20; ++i)
    points.emplace_back(1, i % 2 == 0 ? 3 : -3);
  points.emplace_back(1, 0);
  points.emplace_back(36, 0);

  df::UserLineRenderParams params;
  params.AddSpline(points);
  TEST_EQUAL(params.m_splines.size(), 1, ());
  TEST_GREATER(params.m_splines.front().m_sourceLength, 96.0, ());

  auto const simplified = params.GetSimplifiedSplines(16.0);
  TEST_EQUAL(simplified.size(), 1, ());
  auto const & piece = simplified.front();
  TEST_EQUAL(piece.m_sourceLength, 36.0, ());
  TEST_EQUAL(piece.GetArrowOffset(0, 1, 96), 18.0f, ());
  std::vector<double> offsets;
  auto const clipped = m2::ClipSplineByRect({10, -1, 30, 1}, piece.m_spline, offsets);
  TEST_EQUAL(clipped.size(), 1, ());
  TEST_EQUAL(offsets.front(), 10.0, ());
  TEST_EQUAL(piece.GetArrowOffset(offsets.front(), 1, 96), 8.0f, ());
  TEST_EQUAL(params.m_splines.front().m_spline->GetPath(), points, ());
}

UNIT_TEST(UserLineRenderParams_SimplifiedArrowSpacingAcrossAntimeridian)
{
  for (double const direction : {-1.0, 1.0})
  {
    df::UserLineRenderParams params;
    params.AddSpline({{20, 0}, {21, 0}, {22, 0}});
    params.AddSpline({{direction * 170, 0},
                      {direction * 171, 0},
                      {direction * 171, 3},
                      {direction * 171, -3},
                      {direction * 171, 0},
                      {-direction * 170, 0}});
    params.AddSpline({{30, 0}, {31, 0}, {32, 0}});

    auto const simplified = params.GetSimplifiedSplines(16.0);
    TEST_EQUAL(simplified.size(), 4, (direction));
    TEST_EQUAL(simplified[1].m_sourceOffset, 0.0, (direction));
    TEST_EQUAL(simplified[2].m_sourceOffset, 10.0, (direction));
    for (size_t const i : {1, 2})
    {
      TEST_EQUAL(simplified[i].m_spline->GetLength(), 10.0, (direction, i));
      TEST_EQUAL(simplified[i].m_sourceLength, 20.0, (direction, i));
    }
    TEST_EQUAL(simplified[1].GetArrowOffset(0, 1, 12), 6.0f, (direction));
    TEST_EQUAL(simplified[2].GetArrowOffset(0, 1, 12), 8.0f, (direction));

    m2::RectD const tile(-direction * 175 - 2, -1, -direction * 175 + 2, 1);
    std::vector<double> offsets;
    auto const clipped = m2::ClipSplineByRect(tile, simplified[2].m_spline, offsets);
    TEST_EQUAL(clipped.size(), 1, (direction));
    TEST_EQUAL(offsets.front(), 3.0, (direction));
    TEST_EQUAL(simplified[2].GetArrowOffset(offsets.front(), 1, 12), 5.0f, (direction));

    for (size_t const i : {0, 3})
    {
      TEST_EQUAL(simplified[i].m_sourceOffset, 0.0, (direction, i));
      TEST_EQUAL(simplified[i].m_sourceLength, 2.0, (direction, i));
      TEST_EQUAL(simplified[i].GetArrowOffset(0, 1, 12), 1.0f, (direction, i));
    }
    TEST_EQUAL(params.m_splines[2].m_sourceOffset, 22.0, (direction));
  }
}

UNIT_TEST(UserLineRenderParams_SimplifiedCollapsedPiecePreservesSection)
{
  df::UserLineRenderParams params;
  params.AddSpline({{180, 0}, {179, 1}, {180, 0}, {-179, 0}});
  params.AddSpline({{20, 0}, {21, 0}});

  auto const simplified = params.GetSimplifiedSplines(16.0);
  TEST_EQUAL(simplified.size(), 3, ());
  TEST(!simplified[0].m_spline->IsValid(), ());
  TEST_EQUAL(simplified[1].m_sourceOffset, 0.0, ());
  TEST_EQUAL(simplified[0].m_sourceLength, 1.0, ());
  TEST_EQUAL(simplified[1].m_sourceLength, 1.0, ());
  TEST_EQUAL(simplified[2].m_sourceOffset, 0.0, ());
  TEST_EQUAL(simplified[2].m_sourceLength, 1.0, ());
  TEST(df::UserLineRenderParams().GetSimplifiedSplines(16.0).empty(), ());
}

UNIT_CLASS_TEST(VisualParamsFixture, UserLineRenderParams_AntimeridianLinesAreIndexed)
{
  TestingGraphicsContext context;
  for (double const longitude : {-180.0, 180.0})
  {
    bool indexed = false;
    df::UserMarkGenerator generator([&](df::TUserMarksRenderData &&) { indexed = true; });
    auto params = make_unique_dp<df::UserLineRenderParams>();
    params->AddSpline({{longitude, 1}, {-longitude, 100}});
    // Empty layers exercise the real index and tile dispatch without issuing GPU draws.
    auto lines = make_unique_dp<df::UserLinesRenderCollection>();
    lines->emplace(1, std::move(params));
    generator.SetUserLines(std::move(lines));
    auto ids = make_unique_dp<df::IDCollections>();
    ids->m_lineIds.push_back(1);
    generator.SetGroup(1, std::move(ids));
    generator.SetGroupVisibility(1, true);

    for (int const zoom : {4, 8, 12})
    {
      auto const tile = df::GetTileKeyByPoint({longitude - std::copysign(0.001, longitude), 50.5}, zoom);
      for (int const world : {-1, 0, 1})
      {
        auto copy = tile;
        copy.m_x += world * (1 << (zoom - 1));
        indexed = false;
        generator.GenerateUserMarksGeometry(make_ref<dp::GraphicsContext>(&context), copy, {});
        TEST(indexed, (longitude, zoom, world));
      }
      indexed = false;
      generator.GenerateUserMarksGeometry(make_ref<dp::GraphicsContext>(&context), df::TileKey(0, 0, zoom), {});
      TEST(!indexed, (longitude, zoom));
    }
  }
}
}  // namespace user_line_render_params_tests
