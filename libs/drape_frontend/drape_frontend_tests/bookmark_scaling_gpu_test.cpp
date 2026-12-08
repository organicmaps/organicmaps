#include "testing/testing.hpp"

#include "drape_frontend/drape_frontend_tests/shape_test_fixture.hpp"
#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"
#include "drape_frontend/tile_utils.hpp"
#include "drape_frontend/user_mark_shapes.hpp"

#include "shaders/programs.hpp"

#include "drape/batcher.hpp"
#include "drape/overlay_handle.hpp"
#include "drape/render_bucket.hpp"
#include "drape/support_manager.hpp"

#include "qt_tstfrm/test_main_loop.hpp"

#include <QtGui/QColor>

#include <cmath>
#include <optional>
#include <utility>

namespace bookmark_scaling_gpu_test
{
using df::test_support::VisualParamsFixture;

namespace
{
struct IconBounds
{
  QRect m_bookmark;
  QRect m_control;
};

// Bookmarks of one visible group, cached as the backend caches them.
struct Bookmarks
{
  static kml::MarkGroupId constexpr kGroupId = 1;

  Bookmarks()
  {
    m_groups.emplace(kGroupId, make_unique_dp<df::IDCollections>());
    m_source.AddGroup(make_ref(&m_groups));
  }

  df::UserMarkRenderParams & Add(kml::MarkId id, m2::PointD const & pivot, bool usesFontScale)
  {
    m_groups[kGroupId]->m_markIds.push_back(id);
    auto & mark = *(m_marks[id] = make_unique_dp<df::UserMarkRenderParams>());
    mark.m_markId = id;
    mark.m_pivot = pivot;
    mark.m_anchor = dp::Bottom;
    mark.m_symbolUsesFontScale = usesFontScale;
    mark.m_symbolNames = make_unique_dp<df::UserPointMark::SymbolNameZoomInfo>();
    mark.m_symbolNames->emplace(1, "bookmark-default-m");
    return mark;
  }

  df::UserGroupsVisibilitySet const m_visibility = {kGroupId};
  df::MarksIDGroups m_groups;
  df::MarksSource m_source{&m_visibility};
  df::UserMarksRenderCollection m_marks;
};

IconBounds GetIconBounds(QImage const & image)
{
  IconBounds bounds;
  for (int y = 0; y < image.height(); ++y)
    for (int x = 0; x < image.width(); ++x)
    {
      auto const color = image.pixelColor(x, y);
      if (color.red() > color.blue() + 50 && color.red() > color.green() + 50)
        bounds.m_bookmark |= QRect(x, y, 1, 1);
      else if (color.blue() > color.red() + 50 && color.blue() > color.green() + 50)
        bounds.m_control |= QRect(x, y, 1, 1);
    }
  return bounds;
}
}  // namespace

UNIT_CLASS_TEST(VisualParamsFixture, BookmarkIconsFollowFontScaleGpuTest)
{
  int constexpr kZoom = 14;
  auto const tile = df::GetTileKeyByPoint({0, 0}, kZoom);
  auto const center = tile.GetWrappedDataRect().Center();
  double const pixelToGlobalScale = df::GetScreenScale(kZoom);
  Bookmarks bookmarks;
  auto const addMark = [&](kml::MarkId id, double x, dp::Color color, bool usesFontScale)
  {
    auto & mark = bookmarks.Add(id, center + m2::PointD(x, 0) * pixelToGlobalScale, usesFontScale);
    mark.m_depthTestEnabled = false;
    mark.m_isSymbolSelectable = false;
    mark.m_customColor = color;
  };
  addMark(1, -64, dp::Color::Red(), true /* usesFontScale */);
  addMark(2, 64, dp::Color::Blue(), false /* usesFontScale */);

  uint32_t constexpr kHeight = 192;
  // Reuse the same cached mark parameters, as a Dynamic Type change does.
  auto const render = [&](double scale)
  {
    df::VisualParams::Instance().SetFontScale(scale);
    df::test_support::ShapeTestFixture fixture;
    fixture.SetWorldToPixelScale(static_cast<float>(1.0 / pixelToGlobalScale));
    fixture.Render("Bookmark font scaling", 256, kHeight,
                   [&](auto & f) { f.AddUserMarks(tile, bookmarks.m_source, bookmarks.m_marks); });

    auto const bounds = GetIconBounds(fixture.GetLastImage());
    TEST(!bounds.m_bookmark.isEmpty(), ("Bookmark sprite was not rendered", scale));
    TEST(!bounds.m_control.isEmpty(), ("Control sprite was not rendered", scale));
    return bounds;
  };

  auto const checkPixelBounds = [](int actual, double expected, char const * dimension, double scale)
  {
    // The baseline and scaled bounds are rounded independently during rasterization.
    double constexpr kPixelTolerance = 2.0;
    TEST_LESS_OR_EQUAL(std::abs(actual - expected), kPixelTolerance, (dimension, actual, expected, scale));
  };

  auto const baseline = render(1.0);
  // The last 1.0 checks that scaled caching left the cached parameters intact.
  for (double const scale : {1.4, 2.0, 0.8, 1.0})
  {
    auto const bounds = render(scale);
    TEST(bounds.m_control == baseline.m_control, ("Control sprite changed", scale));
    checkPixelBounds(bounds.m_bookmark.width(), baseline.m_bookmark.width() * scale, "Bookmark width", scale);
    checkPixelBounds(bounds.m_bookmark.height(), baseline.m_bookmark.height() * scale, "Bookmark height", scale);
    // The projection puts the tip above the icon. Atlas padding from the anchor to the first pixel scales too.
    double constexpr kAnchorY = kHeight / 2.0;
    double const expectedTop = kAnchorY + (baseline.m_bookmark.top() - kAnchorY) * scale;
    checkPixelBounds(bounds.m_bookmark.top(), expectedTop, "Pin tip moved", scale);
  }
}

UNIT_CLASS_TEST(VisualParamsFixture, BookmarkCaptionFollowsScaledIconGpuTest)
{
  int constexpr kZoom = 14;
  auto const tile = df::GetTileKeyByPoint({0, 0}, kZoom);
  auto const center = tile.GetWrappedDataRect().Center();
  Bookmarks bookmarks;
  auto & mark = bookmarks.Add(1 /* id */, center, true /* usesFontScale */);
  // Gives the icon an overlay handle with the bounds of its quad.
  mark.m_isSymbolSelectable = true;
  // As Bookmark::GetTitleDeclEx() places a caption on the right.
  dp::TitleDecl title;
  title.m_anchor = dp::Left;
  title.m_primaryText = "Caption";
  title.m_primaryTextFont.m_size = 11;
  title.m_primaryOffset.x = 1;
  mark.m_titleDecl = make_unique_dp<df::UserPointMark::TitlesInfo>();
  mark.m_titleDecl->push_back(std::move(title));

  ScreenBase screen;
  screen.OnSize(0, 0, 256, 256);
  double const halfSize = 128 * df::GetScreenScale(kZoom);
  screen.SetFromRect(
      m2::AnyRectD(m2::RectD(center - m2::PointD(halfSize, halfSize), center + m2::PointD(halfSize, halfSize))));

  RunTestInOpenGLOffscreenEnvironment("Bookmark caption placement", [&]()
  {
    df::test_support::CurrentOGLContext context;
    context.Init(dp::ApiVersion::OpenGLES3);
    dp::SupportManager::Instance().Init(make_ref(&context));
    dp::TextureManager textures;
    df::test_support::InitTextureManager(make_ref(&context), textures);

    std::optional<double> baselineGap;
    for (double const scale : {1.0, 1.8})
    {
      df::VisualParams::Instance().SetFontScale(scale);
      std::optional<m2::RectD> icon;
      std::optional<m2::RectD> caption;
      {
        uint32_t constexpr kBatchSize = 5000;
        dp::Batcher batcher(kBatchSize, kBatchSize);
        dp::SessionGuard guard(make_ref(&context), batcher,
                               [&](dp::RenderState const & state, drape_ptr<dp::RenderBucket> && bucket)
        {
          auto & rect = state.GetProgram<gpu::Program>() == gpu::Program::Bookmark ? icon : caption;
          bucket->ForEachOverlay([&](ref_ptr<dp::OverlayHandle> handle)
          { rect = handle->GetPixelRect(screen, false /* perspective */); });
        });
        df::CacheUserMarks(make_ref(&context), tile, make_ref(&textures), bookmarks.m_source, bookmarks.m_marks,
                           batcher);
      }
      TEST(icon && caption, (scale));

      // The caption stays at the same distance to the right of the icon and centered on it vertically.
      double const gap = caption->minX() - icon->maxX();
      TEST_GREATER_OR_EQUAL(gap, 0.0, (scale, *icon, *caption));
      if (!baselineGap)
        baselineGap = gap;
      TEST_LESS_OR_EQUAL(std::abs(gap - *baselineGap), 1.0, (scale, gap, *baselineGap));
      TEST_LESS_OR_EQUAL(std::abs(caption->Center().y - icon->Center().y), 1.0, (scale, *icon, *caption));
    }
  });
}
}  // namespace bookmark_scaling_gpu_test
