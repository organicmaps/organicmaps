#include "testing/testing.hpp"

#include "drape_frontend/drape_frontend_tests/shape_test_fixture.hpp"
#include "drape_frontend/tile_utils.hpp"
#include "drape_frontend/visual_params.hpp"

#include "drape/color.hpp"

#include "geometry/mercator.hpp"
#include "geometry/parametrized_segment.hpp"

#include <QtGui/QColor>
#include <QtGui/QImage>

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <vector>

namespace track_direction_gpu_test
{
using df::test_support::ImagesEqual;

// Keep stroke edges off pixel centers to avoid rasterization ties.
m2::PointD constexpr kPixelOffset(0.25, -0.25);

int GetPixelSpanY(QImage const & image, int centerY, std::function<bool(QColor const &)> const & predicate)
{
  int minY = image.height();
  int maxY = -1;
  for (int y = centerY - 5; y <= centerY + 5; ++y)
  {
    for (int x = 70; x < image.width() - 70; ++x)
    {
      if (!predicate(image.pixelColor(x, y)))
        continue;
      minY = std::min(minY, y);
      maxY = std::max(maxY, y);
    }
  }
  return maxY < minY ? 0 : maxY - minY + 1;
}

double DistanceToPolyline(m2::PointD const & point, std::vector<m2::PointD> const & polyline)
{
  double squareDistance = std::numeric_limits<double>::max();
  for (size_t i = 1; i < polyline.size(); ++i)
  {
    m2::ParametrizedSegment<m2::PointD> const segment(polyline[i - 1], polyline[i]);
    squareDistance = std::min(squareDistance, segment.ClosestPointTo(point).SquaredLength(point));
  }
  return std::sqrt(squareDistance);
}

struct TestTrack
{
  std::vector<m2::PointD> m_pathInPixels;
  std::vector<df::LineLayer> m_layers;
  bool m_selected = false;
  std::vector<std::vector<m2::PointD>> m_otherPathsInPixels = {};
  bool m_visible = true;
};

struct RenderOptions
{
  int m_zoom = 11;
  dp::Color m_background = dp::Color::White();
  bool m_wrapped = false;
  bool m_groupVisible = true;
  bool m_eastNeighbor = false;
  int m_panX = 0;
};

QImage RenderTracks(char const * title, uint32_t width, uint32_t height, std::vector<TestTrack> const & tracks,
                    RenderOptions const & options = {})
{
  df::VisualParams::Init(1.0 /* visualScale */, 512 /* tileSize */);
  auto tileKey = df::GetTileKeyByPoint(mercator::Bounds::FullRect().Center(), options.m_zoom);
  if (options.m_wrapped)
    tileKey.m_x += 1 << (options.m_zoom - 1);
  double const scale = df::GetScreenScale(options.m_zoom);

  df::test_support::ShapeTestFixture fixture;
  fixture.SetWorldToPixelScale(static_cast<float>(1.0 / scale));
  fixture.SetBackgroundColor(options.m_background);
  fixture.Render(title, width, height, [&](df::test_support::ShapeTestFixture & f)
  {
    kml::MarkGroupId constexpr kGroupId = 1;
    df::UserGroupsVisibilitySet visibility;
    if (options.m_groupVisible)
      visibility.insert(kGroupId);
    df::MarksIDGroups groups;
    auto ids = make_unique_dp<df::IDCollections>();
    df::UserLinesRenderCollection renderParams;
    auto const rect = tileKey.GetWrappedDataRect();
    auto center = rect.Center();
    if (options.m_eastNeighbor)
      center.x = rect.maxX();
    f.SetViewCenter(center + m2::PointD(tileKey.GetTileXOffset() + options.m_panX * scale, 0));

    for (size_t i = 0; i < tracks.size(); ++i)
    {
      auto const lineId = static_cast<kml::TrackId>(i + 1);
      ids->m_lineIds.push_back(lineId);
      auto const & track = tracks[i];
      auto params = make_unique_dp<df::UserLineRenderParams>();
      params->m_layers = track.m_layers;
      params->m_depthLayer = track.m_selected ? df::DepthLayer::SelectedUserLineLayer : df::DepthLayer::UserLineLayer;
      params->m_visible = track.m_visible;
      auto const addPath = [&](std::vector<m2::PointD> const & points)
      {
        std::vector<m2::PointD> path;
        path.reserve(points.size());
        for (auto const & point : points)
          path.push_back(center + (point + kPixelOffset) * scale);
        params->m_splines.emplace_back(std::move(path));
      };
      addPath(track.m_pathInPixels);
      for (auto const & path : track.m_otherPathsInPixels)
        addPath(path);
      renderParams.emplace(lineId, std::move(params));
    }

    groups.emplace(kGroupId, std::move(ids));
    df::TracksSource source(&visibility);
    source.AddGroup(make_ref(&groups));
    f.AddUserLines(tileKey, source, renderParams);
    if (options.m_eastNeighbor)
      f.AddUserLines({tileKey.m_x + 1, tileKey.m_y, tileKey.m_zoomLevel}, source, renderParams);
  });
  return fixture.GetLastImage();
}
}  // namespace track_direction_gpu_test

UNIT_TEST(TrackDecorationsFollowSelectionGpuTest)
{
  using namespace track_direction_gpu_test;
  uint32_t constexpr kWidth = 360;
  uint32_t constexpr kHeight = 160;
  // Separate the sections so this test isolates selection from arrow spacing.
  TestTrack track{.m_pathInPixels = {{-120, 30}, {120, 30}},
                  .m_layers = {{dp::Color::Blue(), 5.0f, 0.0f}},
                  .m_otherPathsInPixels = {{{-120, -30}, {120, -30}}}};
  for (bool const selected : {false, true})
  {
    track.m_selected = selected;
    auto const image = RenderTracks("Track decorations follow selection", kWidth, kHeight, {track});
    int constexpr y1 = kHeight / 2 - 30;
    int constexpr y2 = kHeight / 2 + 30;
    // Swapping the two sections changes which endpoints belong to the whole track.
    // Every stroke and its direction on screen stay the same.
    auto swappedTrack = track;
    std::swap(swappedTrack.m_pathInPixels, swappedTrack.m_otherPathsInPixels.front());
    auto const swapped = RenderTracks("Same track with swapped sections", kWidth, kHeight, {swappedTrack});
    int constexpr startX = kWidth / 2 - 120;
    int constexpr finishX = kWidth / 2 + 120;
    auto const cap = [](QImage const & img, int x, int y) { return img.copy(x - 7, y - 7, 15, 15); };
    TEST_EQUAL(cap(image, startX, y1) != cap(swapped, startX, y1), selected, ("First point", selected));
    TEST_EQUAL(cap(image, finishX, y2) != cap(swapped, finishX, y2), selected, ("Last point", selected));
    for (int const y : {y1, y2})
    {
      bool hasArrow = false;
      for (int x = 75; x < 285; ++x)
        if (image.pixelColor(x, y).red() > 100)
          hasArrow = true;
      TEST_EQUAL(hasArrow, selected, (selected, y));
    }
  }
}

UNIT_TEST(SelectedLoopHasCombinedEndpointGpuTest)
{
  using namespace track_direction_gpu_test;
  TestTrack loop{{{-60, 0}, {60, 0}, {60, 40}, {-55, 0}}, {{dp::Color::Blue(), 5.0f, 0.0f}}, true};
  auto const image = RenderTracks("Selected loop with nearby ends", 240, 160, {loop}, {.m_zoom = 8});
  TEST_GREATER(image.pixelColor(60, 80).red(), 225, ("Contrasting dot at the combined start and finish"));
  // Below the endpoint zoom the track can still show direction.
  auto const overview = RenderTracks("Loop overview", 240, 160, {loop}, {.m_zoom = 7});
  TEST_EQUAL(overview.pixel(60, 80), QColor(Qt::blue).rgba(), ());
}

UNIT_TEST(SelectedTrackArrowPassesBehindEndpointGpuTest)
{
  using namespace track_direction_gpu_test;
  // The second section's arrow crosses the start of the first.
  TestTrack track{.m_pathInPixels = {{0, 0}, {100, 0}},
                  .m_layers = {{dp::Color::Blue(), 5.0f, 0.0f}},
                  .m_selected = true,
                  .m_otherPathsInPixels = {{{0, -144}, {0, 200}}}};
  auto const crossing = RenderTracks("Arrow at the track start", 240, 240, {track});
  track.m_otherPathsInPixels.front().front().y -= 32;
  auto const clear = RenderTracks("Arrow away from the track start", 240, 240, {track});
  TEST(crossing.copy(118, 118, 4, 4) == clear.copy(118, 118, 4, 4), ("Arrow covers the start symbol"));
}

UNIT_TEST(ShortThinSelectedTrackShowsDirectionGpuTest)
{
  using namespace track_direction_gpu_test;
  TestTrack track{{{-18, 0}, {18, 0}}, {{dp::Color::Blue(), 1.0f, 0.0f}}, true};
  auto const forward = RenderTracks("Short selected track", 100, 80, {track}, {.m_zoom = 8});
  std::reverse(track.m_pathInPixels.begin(), track.m_pathInPixels.end());
  auto const reverse = RenderTracks("Reversed short selected track", 100, 80, {track}, {.m_zoom = 8});
  TEST(forward.copy(43, 37, 14, 6) != reverse.copy(43, 37, 14, 6), ("Reversing must change the central chevron"));
}

UNIT_TEST(TrackDirectionArrowContrastGpuTest)
{
  using namespace track_direction_gpu_test;

  uint32_t constexpr kWidth = 400;
  uint32_t constexpr kHeight = 240;
  // A wider casing of the same color keeps the selection outline outside the sampled rows.
  auto const image = RenderTracks(
      "Selected track direction arrow contrast", kWidth, kHeight,
      {{{{-160, 90}, {160, 90}}, {{dp::Color::Black(), 15.0f, -1.0f}, {dp::Color::Black(), 5.0f, 0.0f}}, true},
       {{{-160, 30}, {160, 30}}, {{dp::Color::White(), 15.0f, -1.0f}, {dp::Color::White(), 5.0f, 0.0f}}, true},
       {{{-160, -30}, {160, -30}}, {{dp::Color::Red(), 15.0f, -1.0f}, {dp::Color::Red(), 5.0f, 0.0f}}, true},
       {{{-160, -90}, {160, -90}}, {{dp::Color::Yellow(), 15.0f, -1.0f}, {dp::Color::Yellow(), 5.0f, 0.0f}}, true}});

  auto const isLight = [](QColor const & color)
  { return color.red() > 225 && color.green() > 225 && color.blue() > 225; };
  auto const isDark = [](QColor const & color)
  { return color.red() < 180 && color.green() < 180 && color.blue() < 180; };

  TEST_GREATER(GetPixelSpanY(image, kHeight / 2 - 90, isLight), 0, ("White chevron is invisible on black"));
  TEST_GREATER(GetPixelSpanY(image, kHeight / 2 - 30, isDark), 0, ("Dark chevron is invisible on white"));
  TEST_GREATER(GetPixelSpanY(image, kHeight / 2 + 30, isLight), 0, ("White chevron is invisible on red"));
  TEST_GREATER(GetPixelSpanY(image, kHeight / 2 + 90, isDark), 0, ("Dark chevron is invisible on yellow"));
  TEST_GREATER_OR_EQUAL(
      GetPixelSpanY(image, kHeight / 2 - 90, [](QColor const & color) { return color.lightness() > 60; }), 3,
      ("Chevron does not use the track width"));
}

namespace track_direction_gpu_test
{
void TestArrowsOnCurve(char const * title, std::vector<m2::PointD> const & path)
{
  int constexpr kWidth = 400;
  int constexpr kHeight = 300;
  float constexpr kTrackWidth = 5.0f;
  TestTrack track{path, {{dp::Color::White(), kTrackWidth, 0.0f}}, true};
  auto const image = RenderTracks(title, kWidth, kHeight, {track}, {.m_zoom = 16});
  // Extend the offscreen start to shift the arrows along exactly the same visible stroke and outline.
  auto const extension = (path[1] - path[0]).Normalize() * 32.0;
  track.m_pathInPixels.insert(track.m_pathInPixels.begin(), path.front() - extension);
  auto const reference = RenderTracks("Shifted arrow positions", kWidth, kHeight, {track}, {.m_zoom = 16});
  std::vector<m2::PointD> screenPath;
  for (auto const & point : path)
    screenPath.emplace_back(kWidth / 2 + point.x + kPixelOffset.x, kHeight / 2 - point.y - kPixelOffset.y);

  uint32_t arrowPixels = 0;
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < kWidth; ++x)
    {
      if (reference.pixelColor(x, y).lightness() - image.pixelColor(x, y).lightness() < 80)
        continue;
      double const distance = DistanceToPolyline({static_cast<double>(x), static_cast<double>(y)}, screenPath);
      ++arrowPixels;
      TEST_LESS_OR_EQUAL(distance, 0.5 * kTrackWidth + 1.0 /* antialiasing */, (x, y));
    }
  TEST_GREATER(arrowPixels, 0u, (title));
}
}  // namespace track_direction_gpu_test

UNIT_TEST(TrackDirectionArrowContainedOnTurnsGpuTest)
{
  track_direction_gpu_test::TestArrowsOnCurve(
      "Track arrows contained on turns",
      {{-300, 80}, {-120, 80}, {-80, 40}, {-80, -50}, {20, -50}, {60, -10}, {160, -10}, {300, -10}});
}

UNIT_TEST(TrackDirectionArrowVisibleOnGentleCurveGpuTest)
{
  std::vector<m2::PointD> path;
  for (int x = -300; x <= 300; x += 4)
    path.emplace_back(x, 20.0 * std::sin(x / 120.0));
  track_direction_gpu_test::TestArrowsOnCurve("Track arrows visible on gentle curve", path);
}

UNIT_TEST(SelectedTrackSwitchbackArrowSpacingGpuTest)
{
  using namespace track_direction_gpu_test;
  int constexpr kWidth = 480;
  int constexpr kHeight = 240;
  // Both passes of this selected track have arrows at the same x coordinates, 16 dp apart.
  TestTrack const track{.m_pathInPixels = {{-160, 0}, {168, 0}, {168, 16}, {-160, 16}},
                        .m_layers = {{dp::Color::Blue(), 5.0f, 0.0f}},
                        .m_selected = true};
  auto const image = RenderTracks("Arrow spacing on a selected switchback", kWidth, kHeight, {track});
  auto const hasArrow = [&](int x, int y)
  {
    for (int dy = -1; dy <= 1; ++dy)
      for (int dx = -6; dx <= 6; ++dx)
        if (image.pixelColor(kWidth / 2 + x + dx, kHeight / 2 - y + dy).green() > 100)
          return true;
    return false;
  };
  for (int x : {-112, -16, 80})
    TEST_NOT_EQUAL(hasArrow(x, 0), hasArrow(x, 16), ("Expected one arrow on the selected switchback", x));
}

UNIT_TEST(SelectedTrackArrowSpacingAcrossTilesGpuTest)
{
  using namespace track_direction_gpu_test;
  int constexpr kWidth = 320;
  int constexpr kHeight = 300;
  // The selected track has one section on either side of the tile edge.
  for (int const distance : {47, 49})
  {
    int const westX = 10 - distance;
    TestTrack const track{.m_pathInPixels = {{10, -130}, {10, 130}},
                          .m_layers = {{dp::Color::Blue(), 5.0f, 0.0f}},
                          .m_selected = true,
                          .m_otherPathsInPixels = {{{double(westX), -130}, {double(westX), 130}}}};
    for (int const pan : {0, 23})
    {
      auto const image = RenderTracks("Arrow spacing across tile edges while panning", kWidth, kHeight, {track},
                                      {.m_eastNeighbor = true, .m_panX = pan});
      auto const hasArrow = [&](int x, int y)
      {
        for (int dx = -1; dx <= 1; ++dx)
          for (int dy = -5; dy <= 5; ++dy)
            if (image.pixelColor(kWidth / 2 + x - pan + dx, kHeight / 2 - y + dy).red() > 100)
              return true;
        return false;
      };
      for (int const y : {-82, 14, 110})
      {
        int const arrowCount = static_cast<int>(hasArrow(10, y)) + static_cast<int>(hasArrow(westX, y));
        TEST_EQUAL(arrowCount, distance < 48 ? 1 : 2, (distance, y, pan));
      }
    }
  }
}

UNIT_TEST(SelectedTrackAboveOverlappingTracksGpuTest)
{
  using namespace track_direction_gpu_test;
  uint32_t constexpr kWidth = 512;
  uint32_t constexpr kHeight = 160;
  int constexpr kCenterY = kHeight / 2;
  TestTrack const selected{
      .m_pathInPixels = {{-200, 0}, {200, 0}}, .m_layers = {{dp::Color::Blue(), 5.0f, 0.0f}}, .m_selected = true};
  TestTrack const other{.m_pathInPixels = {{200, 0}, {-200, 0}}, .m_layers = {{dp::Color::Red(), 5.0f, 1000.0f}}};
  auto const reference = RenderTracks("Selected track alone", kWidth, kHeight, {selected});

  for (auto const & tracks : {std::vector<TestTrack>{selected, other}, std::vector<TestTrack>{other, selected}})
  {
    auto const image = RenderTracks("Selected track stays above other tracks", kWidth, kHeight, tracks);
    for (int y = kCenterY - 10; y <= kCenterY + 10; ++y)
      for (int x = 80; x < static_cast<int>(kWidth) - 80; ++x)
        TEST_EQUAL(image.pixel(x, y), reference.pixel(x, y), ("Another track covers the selected track", x, y));
  }
  uint32_t arrowPixels = 0;
  for (int y = kCenterY - 1; y <= kCenterY + 1; ++y)
    for (int x = 80; x < static_cast<int>(kWidth) - 80; ++x)
    {
      auto const color = reference.pixelColor(x, y);
      arrowPixels += color.red() > 225 && color.green() > 225 && color.blue() > 225;
    }
  TEST_GREATER(arrowPixels, 0u, ("The selected track lost its direction arrows"));
  TEST_EQUAL(reference.pixel(kWidth / 2 - 200, kHeight / 2), QColor(Qt::blue).rgba(), ("Start color changed"));
  TEST_EQUAL(reference.pixel(kWidth / 2 + 200, kHeight / 2), QColor(Qt::blue).rgba(), ("Finish color changed"));
}

UNIT_TEST(SelectedTrackOutlineContrastGpuTest)
{
  using namespace track_direction_gpu_test;
  uint32_t constexpr kWidth = 400;
  uint32_t constexpr kHeight = 120;
  for (int const zoom : {8, 11})
  {
    for (auto const background : {dp::Color::White(), dp::Color::Black()})
    {
      for (auto const color : {dp::Color::Black(), dp::Color::White(), dp::Color::Red(), dp::Color::Yellow()})
      {
        auto const image = RenderTracks(
            "Selected track outline on light and dark backgrounds", kWidth, kHeight,
            {{.m_pathInPixels = {{-160, 0}, {160, 0}}, .m_layers = {{color, 5.0f, 0.0f}}, .m_selected = true}},
            {.m_zoom = zoom, .m_background = background});
        uint32_t outlinePixels = 0;
        for (int x = 70; x < static_cast<int>(kWidth) - 70; ++x)
          for (int dy : {-5, -4, -3, 3, 4, 5})
          {
            auto const pixel = image.pixelColor(x, kHeight / 2 + dy);
            bool const contrasting =
                background == dp::Color::White() ? pixel.lightness() < 100 : pixel.lightness() > 200;
            outlinePixels += contrasting;
          }
        TEST_GREATER(outlinePixels, 100u,
                     ("No visible selection outside the original stroke", zoom, background, color));
      }
    }
  }
}

UNIT_TEST(SelectedTrackPreservesLayersAndSectionsGpuTest)
{
  using namespace track_direction_gpu_test;
  uint32_t constexpr kWidth = 800;
  uint32_t constexpr kHeight = 200;
  int constexpr kCenterX = kWidth / 2;
  int constexpr kCenterY = kHeight / 2;
  TestTrack const selected{.m_pathInPixels = {{-500, 45}, {-60, 45}},
                           .m_layers = {{dp::Color::Red(), 9.0f, 0.0f}, {dp::Color::Blue(), 3.0f, 10.0f}},
                           .m_selected = true,
                           .m_otherPathsInPixels = {{{60, -45}, {500, -45}}}};
  auto const image =
      RenderTracks("Selected track keeps its layers, gaps and tile clipping", kWidth, kHeight, {selected});
  auto const wrapped =
      RenderTracks("Selected track in a wrapped tile", kWidth, kHeight, {selected}, {.m_wrapped = true});
  TEST(ImagesEqual("selected-track-wrapped", wrapped, image), ("Wrapped tile changes the selected geometry"));
  for (int y = kCenterY - 30; y <= kCenterY + 30; ++y)
    for (int x = kCenterX - 30; x <= kCenterX + 30; ++x)
      TEST_EQUAL(image.pixel(x, y), QColor(Qt::white).rgba(), ("Selection bridges disconnected sections", x, y));
  TEST_EQUAL(image.pixel(kWidth / 2 - 100, kHeight / 2 - 45), QColor(Qt::blue).rgba(), ("Top layer changed"));
  TEST_EQUAL(image.pixel(kWidth / 2 + 100, kHeight / 2 + 45), QColor(Qt::blue).rgba(), ("A section disappeared"));
  TEST_EQUAL(image.pixel(kWidth / 2 - 100, kHeight / 2 - 48), QColor(Qt::red).rgba(), ("Original casing disappeared"));

  int const zoom = 11;
  auto const tile = df::GetTileKeyByPoint(mercator::Bounds::FullRect().Center(), zoom);
  auto const halfTilePixels = 0.5 * tile.GetWrappedDataRect().SizeX() / df::GetScreenScale(zoom);
  int const outsideTile = static_cast<int>(kWidth / 2 + halfTilePixels + 12);
  TEST_LESS(outsideTile, static_cast<int>(kWidth), ());
  TEST_EQUAL(image.pixel(outsideTile, kHeight / 2 + 45), QColor(Qt::white).rgba(), ("Selection escapes its tile"));
}

UNIT_TEST(SelectedTrackRespectsVisibilityGpuTest)
{
  using namespace track_direction_gpu_test;
  TestTrack selected{
      .m_pathInPixels = {{-80, 0}, {80, 0}}, .m_layers = {{dp::Color::Blue(), 5.0f, 0.0f}}, .m_selected = true};
  auto const empty = RenderTracks("No visible tracks", 240, 120, {});
  auto const hiddenGroup =
      RenderTracks("Selected track in a hidden group", 240, 120, {selected}, {.m_groupVisible = false});
  TEST(ImagesEqual("selected-track-hidden-group", hiddenGroup, empty), ("Hidden group still draws a selection"));
  selected.m_visible = false;
  auto const hiddenTrack = RenderTracks("Hidden selected track", 240, 120, {selected});
  TEST(ImagesEqual("selected-track-hidden-track", hiddenTrack, empty),
       ("Hidden track still draws an outline or decorations"));
}

UNIT_TEST(SelectedTrackTranslucentLayersGpuTest)
{
  using namespace track_direction_gpu_test;
  uint32_t constexpr kWidth = 400;
  uint32_t constexpr kHeight = 120;
  for (auto const background : {dp::Color::White(), dp::Color::Black()})
  {
    TestTrack track{.m_pathInPixels = {{-160, 0}, {160, 0}},
                    .m_layers = {{dp::Color(255, 0, 0, 128), 9.0f, -20.0f}, {dp::Color(255, 255, 0, 128), 3.0f, 10.0f}},
                    .m_selected = true};
    auto const image =
        RenderTracks("Selected translucent track layers", kWidth, kHeight, {track}, {.m_background = background});
    TEST_EQUAL(image.pixel(kWidth / 2, kHeight / 2), QColor(Qt::yellow).rgba(),
               ("Selection borders tint the top layer", background));
    TEST_EQUAL(image.pixel(kWidth / 2, kHeight / 2 - 3), QColor(Qt::red).rgba(),
               ("Selection borders tint the casing", background));

    track.m_layers = {{dp::Color::Red(), 9.0f, -20.0f}, {dp::Color::Yellow(), 3.0f, 10.0f}};
    auto const opaque =
        RenderTracks("Selected opaque track layers", kWidth, kHeight, {track}, {.m_background = background});
    // The Apple software renderer can round blended RGB one level differently at antialiased caps.
    TEST(ImagesEqual(
             background == dp::Color::White() ? "selected-track-translucent-white" : "selected-track-translucent-black",
             image, opaque, 1 /* blendedRgbTolerance */),
         ("Selected tracks use their original RGB colors without tinting", background));
  }
}
