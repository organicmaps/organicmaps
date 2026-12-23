#include "drape_frontend/line_shape.hpp"

#include "drape_frontend/visual_params.hpp"

#include "shaders/programs.hpp"

#include "drape/attribute_provider.hpp"
#include "drape/batcher.hpp"
#include "drape/glsl_types.hpp"
#include "drape/support_manager.hpp"
#include "drape/texture_manager.hpp"
#include "drape/utils/vertex_decl.hpp"

#include "indexer/scales.hpp"

#include "geometry/parametrized_segment.hpp"
#include "geometry/segment2d.hpp"

#include "base/math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <tuple>
#include <vector>

namespace df
{
namespace
{
// Overlapping parts of a translucent line must not blend twice. Equal depths can't guarantee it: in the perspective
// view they differ by rounding errors, so overlaps flicker when the map moves. Instead, close parts of the line get
// different depths, and the upper ones are drawn first. Parts of one level are too far apart to overlap noticeably.
// The same applies to different lines of one paint, e.g. where a ramp consists of several OSM ways.
// All levels together, shifted or not, take less than the distance between style priorities.
int constexpr kTranslucentLevels = 8;
float constexpr kTranslucentLevelDepth = 0.03f;
// Levels of joins are below levels of segments.
float constexpr kTranslucentLevelsDepth = 2 * kTranslucentLevels * kTranslucentLevelDepth;

// Skip joins generation for thin lines.
float constexpr kMinHalfWidthForJoins = 2.5f;

double SquaredDistance(TranslucentLines::Part const & a, TranslucentLines::Part const & b, bool isJoins)
{
  if (isJoins)
    return a.first.SquaredLength(b.first);
  // The most frequent case.
  if (a.first == b.first || a.first == b.second || a.second == b.first || a.second == b.second)
    return 0;
  if (m2::SegmentsIntersect(a.first, a.second, b.first, b.second))
    return 0;
  m2::ParametrizedSegment<m2::PointD> const segA(a.first, a.second);
  m2::ParametrizedSegment<m2::PointD> const segB(b.first, b.second);
  return std::min({segA.SquaredDistanceToPoint(b.first), segA.SquaredDistanceToPoint(b.second),
                   segB.SquaredDistanceToPoint(a.first), segB.SquaredDistanceToPoint(a.second)});
}

/// Calls |fn| once for each grid cell along |part|.
template <class FnT>
void ForEachCell(TranslucentLines::Part const & part, double cellSize, FnT && fn)
{
  auto const vector = part.second - part.first;
  // The distance between points is a half of a cell at most.
  auto const steps = static_cast<int>(std::ceil(2 * vector.Length() / cellSize));
  int32_t prevX = 0, prevY = 0;
  for (int i = 0; i <= steps; ++i)
  {
    auto const p = part.first + vector * (steps == 0 ? 0.0 : static_cast<double>(i) / steps);
    auto const x = static_cast<int32_t>(std::floor(p.x / cellSize));
    auto const y = static_cast<int32_t>(std::floor(p.y / cellSize));
    if (i == 0 || x != prevX || y != prevY)
      fn(x, y);
    prevX = x;
    prevY = y;
  }
}

uint64_t GetCellKey(int32_t x, int32_t y)
{
  return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(y);
}

class TextureCoordGenerator
{
public:
  explicit TextureCoordGenerator(dp::TextureManager::StippleRegion const & region)
    : m_region(region)
    , m_maskSize(m_region.GetMaskPixelSize())
  {}

  glsl::vec4 GetTexCoordsByDistance(float distance, bool isLeft) const
  {
    m2::RectF const & texRect = m_region.GetTexRect();
    return {distance / GetMaskLength(), texRect.minX(), texRect.SizeX(), isLeft ? texRect.minY() : texRect.maxY()};
  }

  uint32_t GetMaskLength() const { return m_maskSize.x; }

  dp::TextureManager::StippleRegion const & GetRegion() const { return m_region; }

private:
  dp::TextureManager::StippleRegion const m_region;
  m2::PointU const m_maskSize;
};

struct BaseBuilderParams
{
  dp::TextureManager::ColorRegion m_color;
  float m_pxHalfWidth;
  float m_depth;
  bool m_depthTestEnabled;
  DepthLayer m_depthLayer;
  dp::LineCap m_cap;
  dp::LineJoin m_join;
  bool m_blendInPaintOrder = false;

  /// Optional rainbow mode: per-side color UV coords for a color strip texture.
  /// When m_hasRainbow is true, left vertices use m_colorCoordLeft and right use m_colorCoordRight.
  bool m_hasRainbow = false;
  ref_ptr<dp::Texture> m_rainbowTexture;
  glsl::vec2 m_colorCoordLeft;
  glsl::vec2 m_colorCoordRight;
};

template <typename TVertex>
class BaseLineBuilder : public LineShapeInfo
{
public:
  BaseLineBuilder(BaseBuilderParams const & params, size_t geomsSize, size_t joinsSize)
    : m_params(params)
    , m_colorCoord(glsl::ToVec2(params.m_color.GetTexRect().Center()))
    , m_colorCoordLeft(params.m_hasRainbow ? params.m_colorCoordLeft : m_colorCoord)
    , m_colorCoordRight(params.m_hasRainbow ? params.m_colorCoordRight : m_colorCoord)
  {
    m_geometry.reserve(geomsSize);
  }

  dp::BindingInfo const & GetBindingInfo() override { return TVertex::GetBindingInfo(); }

  ref_ptr<void> GetLineData() override { return make_ref(m_geometry.data()); }

  uint32_t GetLineSize() override { return static_cast<uint32_t>(m_geometry.size()); }

  //  ref_ptr<void> GetJoinData() override
  //  {
  //    return make_ref(m_joinGeom.data());
  //  }

  //  uint32_t GetJoinSize() override
  //  {
  //    return static_cast<uint32_t>(m_joinGeom.size());
  //  }

  float GetHalfWidth() { return m_params.m_pxHalfWidth; }

  dp::BindingInfo const & GetCapBindingInfo() override { return GetBindingInfo(); }

  dp::RenderState GetCapState() override { return GetState(); }

  ref_ptr<void> GetCapData() override { return ref_ptr<void>(); }

  uint32_t GetCapSize() override { return 0; }

  float GetSide(bool isLeft) const { return isLeft ? 1.0f : -1.0f; }

protected:
  using V = TVertex;
  using TGeometryBuffer = gpu::VBReservedSizeT<V>;

  TGeometryBuffer m_geometry;
  // TGeometryBuffer m_joinGeom;

  BaseBuilderParams m_params;
  glsl::vec2 const m_colorCoord;
  glsl::vec2 const m_colorCoordLeft;
  glsl::vec2 const m_colorCoordRight;
};

class SolidLineBuilder : public BaseLineBuilder<gpu::LineVertex>
{
  using TBase = BaseLineBuilder<gpu::LineVertex>;
  using TNormal = gpu::LineVertex::TNormal;

  struct CapVertex
  {
    using TPosition = gpu::LineVertex::TPosition;
    using TNormal = gpu::LineVertex::TNormal;
    using TTexCoord = gpu::LineVertex::TTexCoord;

    CapVertex() {}
    CapVertex(TPosition const & pos, TNormal const & normal, TTexCoord const & color)
      : m_position(pos)
      , m_normal(normal)
      , m_color(color)
    {}

    TPosition m_position;
    TNormal m_normal;
    TTexCoord m_color;
  };

  using TCapBuffer = gpu::VBUnknownSizeT<CapVertex>;

public:
  using BuilderParams = BaseBuilderParams;

  SolidLineBuilder(BuilderParams const & params, size_t pointsInSpline)
    : TBase(params, pointsInSpline * 2, (pointsInSpline - 2) * 8)
  {}

  dp::RenderState GetState() override
  {
    auto state = CreateRenderState(gpu::Program::Line, m_params.m_depthLayer);
    state.SetColorTexture(m_params.m_hasRainbow ? m_params.m_rainbowTexture : m_params.m_color.GetTexture());
    state.SetDepthTestEnabled(m_params.m_depthTestEnabled);
    if (m_params.m_blendInPaintOrder)
      state.SetDepthFunction(dp::TestFunction::Less);
    return state;
  }

  dp::BindingInfo const & GetCapBindingInfo() override
  {
    if (m_params.m_blendInPaintOrder)
      return GetBindingInfo();
    ASSERT(!m_capGeometry.empty(), ());

    static std::unique_ptr<dp::BindingInfo> s_capInfo;
    if (s_capInfo == nullptr)
    {
      dp::BindingFiller<CapVertex> filler(3);
      filler.FillDecl<CapVertex::TPosition>("a_position");
      filler.FillDecl<CapVertex::TNormal>("a_normal");
      filler.FillDecl<CapVertex::TTexCoord>("a_colorTexCoords");

      s_capInfo.reset(new dp::BindingInfo(filler.m_info));
    }

    return *s_capInfo;
  }

  dp::RenderState GetCapState() override
  {
    if (m_params.m_blendInPaintOrder)
      return GetState();
    ASSERT(!m_capGeometry.empty(), ());

    auto state = CreateRenderState(gpu::Program::CapJoin, m_params.m_depthLayer);
    state.SetDepthTestEnabled(m_params.m_depthTestEnabled);
    state.SetColorTexture(m_params.m_color.GetTexture());
    state.SetDepthFunction(dp::TestFunction::Less);
    return state;
  }

  ref_ptr<void> GetCapData() override
  {
    return m_params.m_blendInPaintOrder ? make_ref<void>(m_fanGeometry.data()) : make_ref<void>(m_capGeometry.data());
  }

  uint32_t GetCapSize() override
  {
    return static_cast<uint32_t>(m_params.m_blendInPaintOrder ? m_fanGeometry.size() : m_capGeometry.size());
  }

  void SubmitVertex(glsl::vec3 const & pivot, glsl::vec2 const & normal, bool isLeft)
  {
    float const halfWidth = GetHalfWidth();
    m_geometry.emplace_back(pivot, TNormal(halfWidth * normal, halfWidth * GetSide(isLeft)),
                            isLeft ? m_colorCoordLeft : m_colorCoordRight);
  }

  void SubmitJoin(glsl::vec2 const & pos, float depth, glsl::vec2 const & tangentIn, glsl::vec2 const & tangentOut)
  {
    if (m_params.m_join != dp::RoundJoin)
      return;
    if (!m_params.m_blendInPaintOrder)
      return CreateRoundCap(pos, depth);

    // Covers the gap that the segments leave outside the turn. The side and the sweep direction take one sign, since
    // a reversal makes cross a zero of either sign, while either side fits it.
    float const cross = tangentIn.x * tangentOut.y - tangentIn.y * tangentOut.x;
    bool const left = cross >= 0;
    glsl::vec2 const outer = left ? glsl::vec2(tangentIn.y, -tangentIn.x) : glsl::vec2(-tangentIn.y, tangentIn.x);
    float const angle = std::atan2(std::fabs(cross), glsl::dot(tangentIn, tangentOut));
    CreateRoundFan(pos, outer, left ? angle : -angle);
  }

  void SubmitCap(glsl::vec2 const & pos, float depth)
  {
    // Caps of their own program would be drawn out of the paint order.
    ASSERT(m_params.m_cap == dp::ButtCap || !m_params.m_blendInPaintOrder, ());
    if (m_params.m_cap != dp::ButtCap)
      CreateRoundCap(pos, depth);
  }

private:
  // Unlike caps of their own program, line triangles keep the paint order of translucent lines in one bucket.
  void CreateRoundFan(glsl::vec2 const & pos, glsl::vec2 const & normal, float angle)
  {
    float constexpr kMaxStep = static_cast<float>(math::pi) / 8;
    int const steps = static_cast<int>(std::ceil(std::fabs(angle) / kMaxStep));
    float const halfWidth = GetHalfWidth();
    glsl::vec3 const center(pos, m_params.m_depth);
    glsl::vec2 rim = normal;
    for (int i = 1; i <= steps; ++i)
    {
      float const a = angle * i / steps;
      glsl::vec2 const next(normal.x * std::cos(a) - normal.y * std::sin(a),
                            normal.x * std::sin(a) + normal.y * std::cos(a));
      // Clockwise like the segments, since back faces are culled. Unlike cap offsets, the normals turn with the map.
      auto const & first = angle > 0 ? next : rim;
      auto const & second = angle > 0 ? rim : next;
      m_fanGeometry.emplace_back(center, TNormal(0, 0, 0), m_colorCoord);
      m_fanGeometry.emplace_back(center, TNormal(halfWidth * first, halfWidth), m_colorCoord);
      m_fanGeometry.emplace_back(center, TNormal(halfWidth * second, halfWidth), m_colorCoord);
      rim = next;
    }
  }

  void CreateRoundCap(glsl::vec2 const & pos, float depth)
  {
    // Here we use an equilateral triangle to render circle (incircle of a triangle).
    static float const kSqrt3 = sqrt(3.0f);
    float const radius = GetHalfWidth();

    m_capGeometry.emplace_back(CapVertex::TPosition(pos, depth), CapVertex::TNormal(-radius * kSqrt3, -radius, radius),
                               CapVertex::TTexCoord(m_colorCoord));
    m_capGeometry.emplace_back(CapVertex::TPosition(pos, depth), CapVertex::TNormal(radius * kSqrt3, -radius, radius),
                               CapVertex::TTexCoord(m_colorCoord));
    m_capGeometry.emplace_back(CapVertex::TPosition(pos, depth), CapVertex::TNormal(0, 2.0f * radius, radius),
                               CapVertex::TTexCoord(m_colorCoord));
  }

private:
  TCapBuffer m_capGeometry;
  TGeometryBuffer m_fanGeometry;
};

class SimpleSolidLineBuilder : public BaseLineBuilder<gpu::AreaVertex>
{
  using TBase = BaseLineBuilder<gpu::AreaVertex>;

public:
  using BuilderParams = BaseBuilderParams;

  SimpleSolidLineBuilder(BuilderParams const & params, size_t pointsInSpline, int lineWidth)
    : TBase(params, pointsInSpline, 0)
    , m_lineWidth(lineWidth)
  {}

  dp::RenderState GetState() override
  {
    auto state = CreateRenderState(gpu::Program::AreaOutline, m_params.m_depthLayer);
    state.SetDepthTestEnabled(m_params.m_depthTestEnabled);
    state.SetColorTexture(m_params.m_color.GetTexture());
    state.SetDrawAsLine(true);
    state.SetLineWidth(m_lineWidth);
    return state;
  }

  void SubmitVertex(glsl::vec3 const & pivot) { m_geometry.emplace_back(pivot, m_colorCoord); }

private:
  int m_lineWidth;
};

class DashedLineBuilder : public BaseLineBuilder<gpu::DashedLineVertex>
{
  using TBase = BaseLineBuilder<gpu::DashedLineVertex>;
  using TNormal = gpu::LineVertex::TNormal;

public:
  struct BuilderParams : BaseBuilderParams
  {
    dp::TextureManager::StippleRegion m_stipple;
    float m_baseGtoP;
  };

  DashedLineBuilder(BuilderParams const & params, size_t pointsInSpline)
    : TBase(params, pointsInSpline * 8, (pointsInSpline - 2) * 8)
    , m_texCoordGen(params.m_stipple)
    , m_baseGtoPScale(params.m_baseGtoP)
  {}

  float GetMaskLengthG() const { return m_texCoordGen.GetMaskLength() / m_baseGtoPScale; }

  dp::RenderState GetState() override
  {
    auto state = CreateRenderState(gpu::Program::DashedLine, m_params.m_depthLayer);
    state.SetDepthTestEnabled(m_params.m_depthTestEnabled);
    state.SetColorTexture(m_params.m_hasRainbow ? m_params.m_rainbowTexture : m_params.m_color.GetTexture());
    state.SetMaskTexture(m_texCoordGen.GetRegion().GetTexture());
    return state;
  }

  void SubmitVertex(glsl::vec3 const & pivot, glsl::vec2 const & normal, bool isLeft, float offsetFromStart)
  {
    float const halfWidth = GetHalfWidth();
    m_geometry.emplace_back(pivot, TNormal(halfWidth * normal, halfWidth * GetSide(isLeft)),
                            isLeft ? m_colorCoordLeft : m_colorCoordRight,
                            m_texCoordGen.GetTexCoordsByDistance(offsetFromStart, isLeft));
  }

private:
  TextureCoordGenerator m_texCoordGen;
  float const m_baseGtoPScale;
};
}  // namespace

float TranslucentLines::GetDepthShift(LineViewParams const & params)
{
  // Dashed lines are drawn after solid ones.
  if (!params.m_pattern.empty())
    return kTranslucentLevelsDepth;
  auto const firstColor = m_firstColors.emplace(params.m_depth, params.m_color.GetRGBA()).first->second;
  return firstColor == params.m_color.GetRGBA() ? 0.0f : kTranslucentLevelsDepth;
}

TranslucentLines::Levels TranslucentLines::Add(LineViewParams const & params, bool isJoins,
                                               std::vector<Part> const & parts)
{
  // A tile is shown at scales up to a half of a zoom level smaller than its own, where lines are wider on the map.
  double constexpr kScaleReserve = 1.5;
  double const halfWidth = kScaleReserve * GetScreenScale(params.m_zoomLevel) * params.m_width / 2;

  auto & layer = m_layers[{params.m_depth, params.m_color.GetRGBA(), !params.m_pattern.empty(), isJoins}];
  layer.m_maxHalfWidth = std::max(layer.m_maxHalfWidth, halfWidth);
  // Parts which may overlap are always in the same or adjacent cells.
  if (double const minCellSize = 4 * layer.m_maxHalfWidth; minCellSize > layer.m_cellSize)
  {
    layer.m_cellSize = minCellSize;
    layer.m_grid.clear();
    for (uint32_t i = 0; i < layer.m_parts.size(); ++i)
      ForEachCell(layer.m_parts[i].m_part, layer.m_cellSize,
                  [&](int32_t x, int32_t y) { layer.m_grid[GetCellKey(x, y)].push_back(i); });
  }

  uint32_t const line = layer.m_linesCount++;
  Levels levels;
  levels.reserve(parts.size());
  for (auto const & part : parts)
  {
    // Squared distances to the nearest part of this line and of the previous lines which conflicts with the level.
    // They are relative to the distance where the parts only touch each other, so 1 is for no conflicts.
    std::array<double, kTranslucentLevels> ownDistances, otherDistances;
    ownDistances.fill(1);
    otherDistances.fill(1);
    auto const checkCell = [&](int32_t x, int32_t y)
    {
      auto const it = layer.m_grid.find(GetCellKey(x, y));
      if (it == layer.m_grid.end())
        return;
      // Limits the work where lots of lines are piled up, the latest ones are enough there.
      size_t constexpr kMaxPartsToCheck = 64;
      auto const & cell = it->second;
      for (size_t i = cell.size() - std::min(cell.size(), kMaxPartsToCheck); i < cell.size(); ++i)
      {
        auto const & added = layer.m_parts[cell[i]];
        bool const isOwn = added.m_line == line;
        // Nothing changes if the level is already fully covered, levels above it are covered too.
        if ((isOwn ? ownDistances : otherDistances)[added.m_level] == 0)
          continue;
        double const distance =
            SquaredDistance(part, added.m_part, isJoins) / math::Pow2(halfWidth + added.m_halfWidth);
        if (isOwn)
        {
          ownDistances[added.m_level] = std::min(ownDistances[added.m_level], distance);
          continue;
        }
        // Lines are drawn one after another, so this one must be below all the previous ones.
        for (int level = added.m_level; level >= 0 && distance < otherDistances[level]; --level)
          otherDistances[level] = distance;
      }
    };
    ForEachCell(part, layer.m_cellSize, [&](int32_t x, int32_t y)
    {
      for (int32_t dx = -1; dx <= 1; ++dx)
        for (int32_t dy = -1; dy <= 1; ++dy)
          checkCell(x + dx, y + dy);
    });

    // The first free level. If there is none, the smallest overlap with this line, then with the previous ones.
    int bestLevel = 0;
    for (int level = 1; level < kTranslucentLevels; ++level)
      if (std::tie(ownDistances[level], otherDistances[level]) >
          std::tie(ownDistances[bestLevel], otherDistances[bestLevel]))
        bestLevel = level;
    levels.push_back(static_cast<uint8_t>(bestLevel));

    auto const index = static_cast<uint32_t>(layer.m_parts.size());
    layer.m_parts.push_back({part, halfWidth, line, levels.back()});
    ForEachCell(part, layer.m_cellSize, [&](int32_t x, int32_t y) { layer.m_grid[GetCellKey(x, y)].push_back(index); });
  }
  return levels;
}

LineShape::LineShape(m2::SharedSpline const & spline, LineViewParams const & params, TranslucentLines * drawnLines)
  : m_params(params)
  , m_spline(spline)
  , m_isSimple(false)
{
  ASSERT_GREATER(m_spline->GetPath().size(), 1, ());
  bool const isTranslucent = m_params.m_color.GetAlpha() < 255 && !m_params.m_blendInPaintOrder;
  bool const isDashed = !m_params.m_pattern.empty();
  int lineWidth;
  // GL lines have the only depth.
  if (drawnLines == nullptr || !isTranslucent || (!isDashed && CanBeSimplified(lineWidth)))
    return;

  std::vector<TranslucentLines::Part> segments, joins;
  ForEachSplineSection([&](m2::PointD const & p1, m2::PointD const & p2, glsl::vec2 const &, double, glsl::vec2 const &,
                           glsl::vec2 const &, int flag)
  {
    segments.emplace_back(p1, p2);
    // Dashed lines have no joins.
    if (isDashed)
      return;
    if ((flag & 0x1) ? HasCaps() : HasJoins())
      joins.emplace_back(p1, p1);
    if ((flag & 0x2) && HasCaps())
      joins.emplace_back(p2, p2);
  });

  m_depthShift = drawnLines->GetDepthShift(m_params);
  m_segmentLevels = drawnLines->Add(m_params, false /* isJoins */, segments);
  if (!joins.empty())
    m_joinLevels = drawnLines->Add(m_params, true /* isJoins */, joins);
}

bool LineShape::HasJoins() const
{
  // Paint-order lines have butt caps, so even thin ones need joins.
  return m_params.m_join == dp::RoundJoin &&
         (m_params.m_blendInPaintOrder || m_params.m_width / 2 > kMinHalfWidthForJoins);
}

bool LineShape::HasCaps() const
{
  return m_params.m_cap != dp::ButtCap;
}

template <class FnT>
void LineShape::ForEachLevel(FnT && fn) const
{
  if (m_segmentLevels.empty())
  {
    fn([](TranslucentLines::Levels const &, size_t) { return true; }, m_params.m_depth, m_params.m_depth);
    return;
  }

  uint32_t usedLevels = 0;
  for (auto const * levels : {&m_segmentLevels, &m_joinLevels})
    for (auto const level : *levels)
      usedLevels |= 1U << level;

  for (int level = 0; level < kTranslucentLevels; ++level)
  {
    if ((usedLevels & (1U << level)) == 0)
      continue;
    float const depth = m_params.m_depth + m_depthShift - level * kTranslucentLevelDepth;
    // Joins are drawn after all segments.
    float const joinDepth = depth - kTranslucentLevels * kTranslucentLevelDepth;
    fn([level](TranslucentLines::Levels const & levels, size_t index)
    {
      ASSERT_LESS(index, levels.size(), ());
      return levels[index] == level;
    }, depth, joinDepth);
  }
}

template <typename TBuilder>
void LineShape::Construct(TBuilder & builder) const
{
  ASSERT(false, ("No implementation"));
}

template <class FnT>
void LineShape::ForEachSplineSection(FnT && fn) const
{
  std::vector<m2::PointD> const & path = m_spline->GetPath();
  ASSERT(!path.empty(), ());
  size_t const sz = path.size() - 1;

  for (size_t i = 0, j = 1; j <= sz; ++j)
  {
    /// @todo Make this kind of filtration in Spline?
    // Area outlines are simplified by zoom, while this accuracy merges vertices of small rings at high zooms.
    if (!m_params.m_blendInPaintOrder && path[i].EqualDxDy(path[j], kMwmPointAccuracy) && j < sz)
      continue;

    std::pair<m2::PointD, double> tanlen;
    if (j == i + 1)
    {
      // Fast path - take calculated tangent and length.
      tanlen = m_spline->GetTangentAndLength(i);
    }
    else
    {
      tanlen.first = path[j] - path[i];
      tanlen.second = tanlen.first.Length();
      // A closed path, all points of which are too close to its start, has no sections.
      if (tanlen.second == 0)
        continue;
      tanlen.first = tanlen.first / tanlen.second;
    }

    glsl::vec2 const tangent = glsl::ToVec2(tanlen.first);

    fn(path[i], path[j], tangent, tanlen.second, {-tangent.y, tangent.x}, {tangent.y, -tangent.x},
       (i == 0 ? 0x1 : 0) + (j == sz ? 0x2 : 0));

    i = j;
  }
}

// Specialization optimized for dashed lines.
template <>
void LineShape::Construct<DashedLineBuilder>(DashedLineBuilder & builder) const
{
  float constexpr toShapeFactor = kShapeCoordScalar;  // the same as in ToShapeVertex2

  // Each segment should lie in pattern mask according to the "longest" possible pixel length in current tile.
  // Since, we calculate vertices once, usually for the "smallest" tile scale, need to apply divide factor here.
  // In other words, if m_baseGtoPScale = Scale(tileLevel), we should use Scale(tileLevel + 1) to calculate
  // 'maskLengthG'.
  /// @todo Logically, the factor should be 2, but drawing artifacts are still present at higher visual scales.
  /// Use 3 for the best quality, but need to review here, probably I missed something.
  float const maskLengthG = builder.GetMaskLengthG() / 3;

  // The dash phase continues along the line, so each level goes through all sections.
  ForEachLevel([&](auto && isOnLevel, float depth, float)
  {
    size_t index = 0;
    float offset = 0;
    ForEachSplineSection([&](m2::PointD const & point1, m2::PointD const & point2, glsl::vec2 const & tangent,
                             float toDraw, glsl::vec2 const & leftNormal, glsl::vec2 const & rightNormal, int)
    {
      bool const isSubmitted = isOnLevel(m_segmentLevels, index++);
      glsl::vec2 const p2 = ToShapeVertex2(point2);
      glsl::vec2 currPivot = ToShapeVertex2(point1);
      do
      {
        glsl::vec2 nextPivot;
        float nextOffset = offset + toDraw;
        if (maskLengthG >= nextOffset)
        {
          // Fast lane, where most of segments, that fit into mask, should draw.
          nextPivot = p2;
          toDraw = 0;
        }
        else
        {
          // Break path section here.
          float const len = maskLengthG - offset;
          ASSERT_GREATER(len, 0, ());
          nextPivot = currPivot + tangent * (len * toShapeFactor);

          nextOffset = maskLengthG;
          toDraw -= len;
        }

        if (isSubmitted)
        {
          builder.SubmitVertex({currPivot, depth}, rightNormal, false /* isLeft */, offset);
          builder.SubmitVertex({currPivot, depth}, leftNormal, true /* isLeft */, offset);
          builder.SubmitVertex({nextPivot, depth}, rightNormal, false /* isLeft */, nextOffset);
          builder.SubmitVertex({nextPivot, depth}, leftNormal, true /* isLeft */, nextOffset);
        }

        currPivot = nextPivot;
        offset = nextOffset;
        if (offset >= maskLengthG)
          offset = 0;
      }
      while (toDraw > 0);
    });
  });
}

// Specialization optimized for solid lines.
template <>
void LineShape::Construct<SolidLineBuilder>(SolidLineBuilder & builder) const
{
  bool const hasJoins = HasJoins();
  bool const hasCaps = HasCaps();
  ForEachLevel([&](auto && isOnLevel, float depth, float joinDepth)
  {
    size_t segmentIndex = 0;
    size_t joinIndex = 0;
    glsl::vec2 prevTangent(0, 0);
    ForEachSplineSection([&](m2::PointD const & point1, m2::PointD const & point2, glsl::vec2 const & tangent, double,
                             glsl::vec2 const & leftNormal, glsl::vec2 const & rightNormal, int flag)
    {
      glsl::vec2 const p1 = ToShapeVertex2(point1);
      glsl::vec2 const p2 = ToShapeVertex2(point2);
      if (isOnLevel(m_segmentLevels, segmentIndex++))
      {
        builder.SubmitVertex({p1, depth}, rightNormal, false /* isLeft */);
        builder.SubmitVertex({p1, depth}, leftNormal, true /* isLeft */);
        builder.SubmitVertex({p2, depth}, rightNormal, false /* isLeft */);
        builder.SubmitVertex({p2, depth}, leftNormal, true /* isLeft */);
      }

      // Generate joins. The order is the same as in the constructor.
      if (flag & 0x1)  // p1 - first point
      {
        if (hasCaps && isOnLevel(m_joinLevels, joinIndex++))
          builder.SubmitCap(p1, joinDepth);
      }
      else if (hasJoins && isOnLevel(m_joinLevels, joinIndex++))  // p1 - middle point
      {
        builder.SubmitJoin(p1, joinDepth, prevTangent, tangent);
      }
      if ((flag & 0x2) && hasCaps && isOnLevel(m_joinLevels, joinIndex++))  // p2 - last point
        builder.SubmitCap(p2, joinDepth);
      prevTangent = tangent;
    });
  });
}

// Specialization optimized for simple solid lines.
template <>
void LineShape::Construct<SimpleSolidLineBuilder>(SimpleSolidLineBuilder & builder) const
{
  std::vector<m2::PointD> const & path = m_spline->GetPath();
  ASSERT_GREATER(path.size(), 1, ());

  // Build geometry.
  for (m2::PointD const & pt : path)
    builder.SubmitVertex(glsl::vec3(ToShapeVertex2(pt), m_params.m_depth));
}

bool LineShape::CanBeSimplified(int & lineWidth) const
{
  // Disable simplification for world map.
  if (m_params.m_zoomLevel > 0 && m_params.m_zoomLevel <= scales::GetUpperCountryScale())
    return false;

  float const width = std::min(2.5f, dp::SupportManager::Instance().GetMaxLineWidth());
  if (m_params.m_width <= width)
  {
    lineWidth = std::max(1, static_cast<int>(m_params.m_width));
    return true;
  }

  lineWidth = 1;
  return false;
}

void LineShape::Prepare(ref_ptr<dp::TextureManager> textures) const
{
  auto commonParamsBuilder = [this, textures](BaseBuilderParams & p)
  {
    dp::TextureManager::ColorRegion colorRegion;
    textures->GetColorRegion(m_params.m_color, colorRegion);

    p.m_cap = m_params.m_cap;
    p.m_color = colorRegion;
    p.m_depthTestEnabled = m_params.m_depthTestEnabled;
    p.m_blendInPaintOrder = m_params.m_blendInPaintOrder;
    p.m_depth = m_params.m_depth;
    p.m_depthLayer = m_params.m_depthLayer;
    p.m_join = m_params.m_join;
    p.m_pxHalfWidth = m_params.m_width / 2;

    if (!m_params.m_rainbowColors.empty())
    {
      if (auto const rainbow = textures->GetRainbowRegion(m_params.m_rainbowColors))
      {
        p.m_hasRainbow = true;
        p.m_rainbowTexture = rainbow->m_texture;
        p.m_colorCoordLeft = rainbow->m_uvLeft;
        p.m_colorCoordRight = rainbow->m_uvRight;
      }
      // else: atlas full, fall back to single m_color.
    }
  };

  bool const hasRainbow = !m_params.m_rainbowColors.empty();

  // Rainbow lines must use the DashedLine program because the solid Line program samples color
  // per-vertex (VTF), which blends colors instead of producing crisp stripes. The DashedLine
  // program always samples per-fragment. For solid rainbow lines, use a fully-opaque stipple mask.
  dp::PenPatternT pattern = m_params.m_pattern;
  if (hasRainbow && pattern.empty())
    pattern = {2};  // Single 2px dash, no gap = fully opaque mask.

  if (pattern.empty())
  {
    int lineWidth = 1;
    // GL lines need another program.
    m_isSimple = !m_params.m_blendInPaintOrder && CanBeSimplified(lineWidth);
    if (m_isSimple)
    {
      SimpleSolidLineBuilder::BuilderParams p;
      commonParamsBuilder(p);

      auto builder = std::make_unique<SimpleSolidLineBuilder>(p, m_spline->GetPath().size(), lineWidth);
      Construct<SimpleSolidLineBuilder>(*builder);
      m_lineShapeInfo = std::move(builder);
    }
    else
    {
      SolidLineBuilder::BuilderParams p;
      commonParamsBuilder(p);

      auto builder = std::make_unique<SolidLineBuilder>(p, m_spline->GetPath().size());
      Construct<SolidLineBuilder>(*builder);
      m_lineShapeInfo = std::move(builder);
    }
  }
  else
  {
    dp::TextureManager::StippleRegion maskRegion;
    textures->GetStippleRegion(pattern, maskRegion);

    DashedLineBuilder::BuilderParams p;
    commonParamsBuilder(p);
    p.m_stipple = maskRegion;
    p.m_baseGtoP = static_cast<float>(m_params.m_baseGtoPScale);

    auto builder = std::make_unique<DashedLineBuilder>(p, m_spline->GetPath().size());
    Construct<DashedLineBuilder>(*builder);
    m_lineShapeInfo = std::move(builder);
  }
}

void LineShape::Draw(ref_ptr<dp::GraphicsContext> context, ref_ptr<dp::Batcher> batcher,
                     ref_ptr<dp::TextureManager> textures) const
{
  if (!m_lineShapeInfo)
    Prepare(textures);

  ASSERT(m_lineShapeInfo != nullptr, ());
  dp::RenderState state = m_lineShapeInfo->GetState();
  dp::AttributeProvider provider(1, m_lineShapeInfo->GetLineSize());
  provider.InitStream(0, m_lineShapeInfo->GetBindingInfo(), m_lineShapeInfo->GetLineData());
  if (!m_isSimple)
  {
    batcher->InsertListOfStrip(context, state, make_ref(&provider), dp::Batcher::VertexPerQuad);

    // Not used, keep comment for possible usage. LineJoin::RoundJoin is processed as _Cap_.
    //    uint32_t const joinSize = m_lineShapeInfo->GetJoinSize();
    //    if (joinSize > 0)
    //    {
    //      dp::AttributeProvider joinsProvider(1, joinSize);
    //      joinsProvider.InitStream(0, m_lineShapeInfo->GetBindingInfo(), m_lineShapeInfo->GetJoinData());
    //      batcher->InsertTriangleList(context, state, make_ref(&joinsProvider));
    //    }

    uint32_t const capSize = m_lineShapeInfo->GetCapSize();
    if (capSize > 0)
    {
      dp::AttributeProvider capProvider(1, capSize);
      capProvider.InitStream(0, m_lineShapeInfo->GetCapBindingInfo(), m_lineShapeInfo->GetCapData());
      batcher->InsertTriangleList(context, m_lineShapeInfo->GetCapState(), make_ref(&capProvider));
    }
  }
  else
  {
    batcher->InsertLineStrip(context, state, make_ref(&provider));
  }
}
}  // namespace df
