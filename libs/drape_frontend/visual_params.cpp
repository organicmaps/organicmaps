#include "drape_frontend/visual_params.hpp"

#include "indexer/scales.hpp"

#include "platform/platform.hpp"

#include "coding/point_coding.hpp"  // kMwmPointAccuracy

#include "geometry/mercator.hpp"

#include "base/assert.hpp"
#include "base/logging.hpp"
#include "base/macros.hpp"
#include "base/math.hpp"

#include "std/target_os.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace df
{
double constexpr kMinVisualScale = 1.35;

using VisualScale = std::pair<std::string, double>;

VisualParams & VisualParams::Instance()
{
  static VisualParams vizParams;
  return vizParams;
}

void VisualParams::Init(double vs, uint32_t tileSize)
{
  VisualParams & vizParams = Instance();
  vizParams.m_tileSize = tileSize;
  vizParams.m_visualScale = vs;

  // Here we set up glyphs rendering parameters separately for high-res and low-res screens.
  if (vs <= 1.0)
    vizParams.m_glyphVisualParams = {0.48f, 0.08f, 0.2f, 0.01f, 0.49f, 0.04f};
  else
    vizParams.m_glyphVisualParams = {0.5f, 0.06f, 0.2f, 0.01f, 0.49f, 0.04f};

  vizParams.m_isInited = true;

  LOG(LINFO, ("Visual scale =", vs, "; Tile size =", tileSize, "; Resources =", GetResourcePostfix(vs)));
}

double VisualParams::GetFontScale() const
{
  ASSERT(m_isInited, ());
  return m_fontScale;
}

void VisualParams::SetFontScale(double fontScale)
{
  ASSERT(m_isInited, ());
  m_fontScale = math::Clamp(fontScale, 0.5, 2.0);
}

void VisualParams::SetVisualScale(double vs)
{
  ASSERT(m_isInited, ());
  CHECK(vs >= 1.0 && vs <= kMaxVisualScale, (vs));
  m_visualScale = vs;

  LOG(LINFO, ("Visual scale =", vs));
}

std::string const & VisualParams::GetResourcePostfix(double visualScale)
{
  static VisualScale postfixes[] = {
      /// @todo Not used in mobile because of minimal visual scale (@see kMinVisualScale)
      {"mdpi", kMdpiScale},

      {"hdpi", kHdpiScale},     {"xhdpi", kXhdpiScale},     {"6plus", k6plusScale},
      {"xxhdpi", kXxhdpiScale}, {"xxxhdpi", kXxxhdpiScale},
  };

  // Looking for the nearest available scale.
  int postfixIndex = -1;
  double minValue = std::numeric_limits<double>::max();
  for (int i = 0; i < static_cast<int>(ARRAY_SIZE(postfixes)); i++)
  {
    double val = fabs(postfixes[i].second - visualScale);
    if (val < minValue)
    {
      minValue = val;
      postfixIndex = i;
    }
  }

  ASSERT_GREATER_OR_EQUAL(postfixIndex, 0, ());
  return postfixes[postfixIndex].first;
}

std::string const & VisualParams::GetResourcePostfix() const
{
  ASSERT(m_isInited, ());
  return VisualParams::GetResourcePostfix(m_visualScale);
}

double VisualParams::GetVisualScale() const
{
  ASSERT(m_isInited, ());
  return m_visualScale;
}

uint32_t VisualParams::GetTileSize() const
{
  CHECK(m_isInited, ());
  return m_tileSize;
}

uint32_t VisualParams::GetTouchRectRadius() const
{
  ASSERT(m_isInited, ());
  float const kRadiusInPixels = 20.0f;
  return static_cast<uint32_t>(kRadiusInPixels * GetVisualScale());
}

double VisualParams::GetDragThreshold() const
{
  ASSERT(m_isInited, ());
  double const kDragThresholdInPixels = 10.0;
  return kDragThresholdInPixels * GetVisualScale();
}

double VisualParams::GetScaleThreshold() const
{
  ASSERT(m_isInited, ());
  double const kScaleThresholdInPixels = 2.0;
  return kScaleThresholdInPixels * GetVisualScale();
}

VisualParams::GlyphVisualParams const & VisualParams::GetGlyphVisualParams() const
{
  ASSERT(m_isInited, ());
  return m_glyphVisualParams;
}

m2::RectD GetWorldRect()
{
  return mercator::Bounds::FullRect();
}

bool PrepareViewportForRestore(m2::AnyRectD & viewport)
{
  auto const bounds = viewport.GetGlobalRect();
  auto const world = GetWorldRect();
  // A rotated viewport can round just outside the world when saved at 12 significant digits.
  double constexpr kEps = 1e-8;
  if (bounds.IsEmptyInterior() || bounds.SizeX() > world.SizeX() + kEps || bounds.minY() < world.minY() - kEps ||
      bounds.maxY() > world.maxY() + kEps)
    return false;

  // Keep the entire view together when wrapping the center across the antimeridian.
  double const x = bounds.Center().x;
  if (x < world.minX() || x > world.maxX())
    viewport.Offset({mercator::WrapX(x) - x, 0.0});
  return true;
}

namespace
{
double GetTileScaleBase(m2::RectD const & r)
{
  double const sz = std::max(std::max(r.SizeX(), r.SizeY()), kMwmPointAccuracy);
  return std::max(1.0, std::log2(mercator::Bounds::kRangeX / sz));
}

double GetTileScaleBase(ScreenBase const & s, uint32_t tileSize)
{
  ScreenBase tmpS = s;
  tmpS.Rotate(-tmpS.GetAngle());

  auto const halfSize = tileSize / 2;

  m2::RectD glbRect;
  m2::PointD const pxCenter = tmpS.PixelRect().Center();
  tmpS.PtoG(m2::RectD(pxCenter - m2::PointD(halfSize, halfSize), pxCenter + m2::PointD(halfSize, halfSize)), glbRect);

  return GetTileScaleBase(glbRect);
}

/// @return Adjusting base tile scale to look the same across devices with different tile size and visual scale values.
double GetTileScaleIncrement(uint32_t tileSize, double visualScale)
{
  return std::log2(tileSize / 256.0 / visualScale);
}

double GetTileScaleIncrement()
{
  VisualParams const & p = VisualParams::Instance();
  return GetTileScaleIncrement(p.GetTileSize(), p.GetVisualScale());
}

double GetTileScaleBase(double drawScale)
{
  return std::max(1.0, drawScale - GetTileScaleIncrement());
}
}  // namespace

m2::RectD GetRectForDrawScale(int drawScale, m2::PointD const & center, uint32_t tileSize, double visualScale)
{
  // +1 - we will calculate half length for each side
  int const pow2 = std::max(1, drawScale - static_cast<int>(GetTileScaleIncrement(tileSize, visualScale))) + 1;
  double const len = mercator::Bounds::kRangeX / (1 << pow2);

  return m2::RectD(center.x - len, mercator::ClampY(center.y - len), center.x + len, mercator::ClampY(center.y + len));
}

m2::RectD GetRectForDrawScale(int drawScale, m2::PointD const & center)
{
  VisualParams const & p = VisualParams::Instance();
  return GetRectForDrawScale(drawScale, center, p.GetTileSize(), p.GetVisualScale());
}

uint32_t CalculateTileSize(uint32_t screenWidth, uint32_t screenHeight)
{
  uint32_t const maxSz = std::max(screenWidth, screenHeight);

  // we're calculating the tileSize based on (maxSz > 1024 ? rounded : ceiled)
  // to the nearest power of two value of the maxSz

  int const ceiledSz = 1 << static_cast<int>(ceil(std::log2(double(maxSz + 1))));
  int res = 0;

  if (maxSz < 1024)
  {
    res = ceiledSz;
  }
  else
  {
    int const flooredSz = ceiledSz / 2;
    // rounding to the nearest power of two.
    if (ceiledSz - maxSz < maxSz - flooredSz)
      res = ceiledSz;
    else
      res = flooredSz;
  }

#ifndef OMIM_OS_DESKTOP
  return static_cast<uint32_t>(math::Clamp(res / 2, 256, 1024));
#else
  return static_cast<uint32_t>(math::Clamp(res / 2, 512, 1024));
#endif
}

namespace
{
double GetDrawTileScale(double baseScale)
{
  return baseScale + GetTileScaleIncrement();
}

int GetDrawTileScale(double baseScale, uint32_t tileSize, double visualScale)
{
  return math::iround(baseScale + GetTileScaleIncrement(tileSize, visualScale));
}
}  // namespace

int GetDrawTileScale(ScreenBase const & s, uint32_t tileSize, double visualScale)
{
  return GetDrawTileScale(GetTileScaleBase(s, tileSize), tileSize, visualScale);
}

int GetDrawTileScale(m2::RectD const & r, uint32_t tileSize, double visualScale)
{
  return GetDrawTileScale(GetTileScaleBase(r), tileSize, visualScale);
}

int GetDrawTileScale(ScreenBase const & s)
{
  VisualParams const & p = VisualParams::Instance();
  return GetDrawTileScale(s, p.GetTileSize(), p.GetVisualScale());
}

int GetDrawTileScale(m2::RectD const & r)
{
  VisualParams const & p = VisualParams::Instance();
  return GetDrawTileScale(r, p.GetTileSize(), p.GetVisualScale());
}

int GetStyleZoom(ScreenBase const & screen)
{
  return std::clamp(GetDrawTileScale(screen), 1, scales::GetUpperStyleScale());
}

int GetTileBackgroundZoom(int drawZoom, bool isPerspective)
{
  // Perspective expands the far view; use the data grid to keep its raster coverage bounded.
  if (isPerspective)
    return std::min(drawZoom, scales::GetUpperScale());

  // HiDPI needs finer imagery, up to the provider's web zoom 19 (OM zoom 20).
  int const extraZoom = VisualParams::Instance().GetVisualScale() >= 2.0 ? 1 : 0;
  return std::min(drawZoom + extraZoom, scales::GetUpperStyleScale());
}

void ExtractZoomFactors(ScreenBase const & s, double & zoom, int & index, float & lerpCoef)
{
  double const zoomLevel = GetZoomLevel(s.GetScale());
  zoom = trunc(zoomLevel);
  index = static_cast<int>(zoom - 1.0);
  lerpCoef = static_cast<float>(zoomLevel - zoom);
}

double GetNormalizedZoomLevel(double screenScale, int minZoom)
{
  double constexpr kMaxZoom = scales::GetUpperStyleScale() + 1.0;
  return math::Clamp((GetZoomLevel(screenScale) - minZoom) / (kMaxZoom - minZoom), 0.0, 1.0);
}

double GetScreenScale(double zoomLevel)
{
  VisualParams const & p = VisualParams::Instance();
  auto const factor = pow(2.0, GetTileScaleBase(zoomLevel));
  auto const len = mercator::Bounds::kRangeX / factor;
  auto const pxLen = static_cast<double>(p.GetTileSize());
  return len / pxLen;
}

double GetZoomLevel(double screenScale)
{
  VisualParams const & p = VisualParams::Instance();
  auto const pxLen = static_cast<double>(p.GetTileSize());
  auto const len = pxLen * screenScale;
  auto const factor = mercator::Bounds::kRangeX / len;
  return math::Clamp(GetDrawTileScale(fabs(std::log2(factor))), 1.0, scales::GetUpperStyleScale() + 1.0);
}

float CalculateRadius(ScreenBase const & screen, ArrayView<float> const & zoom2radius)
{
  double zoom = 0.0;
  int index = 0;
  float lerpCoef = 0.0f;
  ExtractZoomFactors(screen, zoom, index, lerpCoef);
  float const radius = InterpolateByZoomLevels(index, lerpCoef, zoom2radius);
  return radius * static_cast<float>(VisualParams::Instance().GetVisualScale());
}

double DPI2VS(double densityDPI)
{
  ASSERT_GREATER(densityDPI, 0, ());

  // In case of tablets and iPads increased DPI is used to make visual scale bigger.
  if (GetPlatform().IsTablet())
    densityDPI *= 1.2;

  return math::Clamp(densityDPI / 160.0, kMinVisualScale, kMaxVisualScale);
}

double CSF2VS(double contentSF)
{
  ASSERT(contentSF >= 1.0, ());
  return math::Clamp(contentSF, kMinVisualScale, kMaxVisualScale);
}

}  // namespace df
