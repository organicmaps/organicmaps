#include "testing/testing.hpp"

#include "drape_frontend/visual_params.hpp"

#include "indexer/scales.hpp"

#include "platform/settings.hpp"

#include "geometry/mercator.hpp"

#include "base/scope_guard.hpp"

namespace visual_params_tests
{
UNIT_TEST(RestoreViewportAcrossAntimeridian)
{
  m2::AnyRectD const view({180.25, 30}, ang::AngleD(0.5), {-2, -1, 2, 1});
  m2::AnyRectD saved;
  TEST(settings::FromString(settings::ToString(view), saved), ());
  TEST(df::PrepareViewportForRestore(saved), ());
  TEST(saved.EqualDxDy(m2::AnyRectD({-179.75, 30}, view.Angle(), view.GetLocalRect()), 1e-8), ());
}

UNIT_TEST(RestoreViewportRespectsWorldBounds)
{
  // At minimum zoom a rotated 4:3 view can round a fraction past one world width on disk.
  ang::AngleD const angle(0.25);
  double const w = 180.0 / (angle.cos() + 0.75 * angle.sin());
  m2::AnyRectD const view({0, 0}, angle, {-w, -0.75 * w, w, 0.75 * w});
  m2::AnyRectD saved;
  TEST(settings::FromString(settings::ToString(view), saved), ());
  TEST(df::PrepareViewportForRestore(saved), ());

  m2::AnyRectD tooWide(m2::RectD(-181, -80, 181, 80));
  TEST(!df::PrepareViewportForRestore(tooWide), ());
  m2::AnyRectD beyondPole(m2::RectD(179, 179, 181, 181));
  TEST(!df::PrepareViewportForRestore(beyondPole), ());
}

UNIT_TEST(DrawTileScale_DependsOnVisualScale)
{
  uint32_t constexpr kTileSize = 1024;
  int constexpr kBaseScale = 10;
  double constexpr kRectSize = mercator::Bounds::kRangeX / (1 << kBaseScale);
  m2::RectD const rect(0.0, 0.0, kRectSize, kRectSize);

  TEST_EQUAL(df::GetDrawTileScale(rect, kTileSize, 3.0), kBaseScale, ());
  TEST_EQUAL(df::GetDrawTileScale(rect, kTileSize, 2.0), kBaseScale + 1, ());
}

UNIT_TEST(StyleZoom_DisplayScaleChange)
{
  df::VisualParams::Init(3.0, 512);
  SCOPE_GUARD(restoreParams, [] { df::VisualParams::Init(1.0, 1024); });

  ScreenBase screen;
  screen.SetFromRect(m2::AnyRectD(mercator::Bounds::FullRect()));
  TEST_EQUAL(df::GetDrawTileScale(screen), 0, ());
  TEST_EQUAL(df::GetStyleZoom(screen), 1, ());

  int constexpr maxZoom = scales::GetUpperStyleScale();
  screen.SetScale(df::GetScreenScale(maxZoom));
  TEST_EQUAL(df::GetStyleZoom(screen), maxZoom, ());

  df::VisualParams::Instance().SetVisualScale(2.0);
  TEST_EQUAL(df::GetDrawTileScale(screen), maxZoom + 1, ());
  TEST_EQUAL(df::GetStyleZoom(screen), maxZoom, ());
}
}  // namespace visual_params_tests
