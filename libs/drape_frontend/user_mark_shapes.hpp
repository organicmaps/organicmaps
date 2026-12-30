#pragma once

#include "drape_frontend/tile_key.hpp"
#include "drape_frontend/user_marks_provider.hpp"

#include "drape/batcher.hpp"
#include "drape/texture_manager.hpp"

#include "geometry/spline.hpp"

#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace df
{
using MarksIDGroups = std::map<kml::MarkGroupId, drape_ptr<IDCollections>>;

/// Prepared by DrapeEngine::GenerateMarkRenderInfo for user-mark geometry and overlays.
struct UserMarkRenderParams
{
  kml::MarkId m_markId = kml::kInvalidMarkId;
  int m_minZoom = 1;
  int m_minTitleZoom = 1;
  m2::PointD m_pivot = m2::PointD(0.0, 0.0);
  m2::PointD m_pixelOffset = m2::PointD(0.0, 0.0);
  dp::Anchor m_anchor = dp::Center;
  drape_ptr<UserPointMark::ColoredSymbolZoomInfo> m_coloredSymbols;
  drape_ptr<UserPointMark::SymbolNameZoomInfo> m_symbolNames;
  drape_ptr<UserPointMark::TitlesInfo> m_titleDecl;
  drape_ptr<UserPointMark::SymbolSizes> m_symbolSizes;
  drape_ptr<UserPointMark::SymbolOffsets> m_symbolOffsets;
  df::ColorConstant m_color;
  // Explicit theme-independent color; nullopt => resolve the preset m_color string instead.
  std::optional<dp::Color> m_customColor;
  bool m_symbolIsPOI = false;
  bool m_hasTitlePriority = false;
  uint16_t m_priority = 0;
  SpecialDisplacement m_displacement = SpecialDisplacement::UserMark;
  uint32_t m_index = 0;
  bool m_depthTestEnabled = true;
  float m_depth = 0.0;
  bool m_customDepth = false;
  DepthLayer m_depthLayer = DepthLayer::UserMarkLayer;
  DepthLayer m_titleDepthLayer = DepthLayer::UserMarkLayer;
  bool m_isVisible = true;
  FeatureID m_featureId;
  mutable bool m_animateCreation = false;
  bool m_isMarkAboveText = false;
  float m_symbolOpacity = 1.0f;
  bool m_isSymbolSelectable = true;
};

struct LineLayer
{
  LineLayer() = default;
  LineLayer(dp::Color color, float width, float depth) : m_color(color), m_width(width), m_depth(depth) {}

  dp::Color m_color;
  float m_width = 0.0;
  float m_depth = 0.0;
};

struct LineSpline
{
  m2::SharedSpline m_spline;
  // Mercator distances along this geometry within its continuous section, across world boundaries.
  double m_sourceOffset = 0.0;
  double m_sourceLength = 0.0;

  float GetArrowOffset(double clippedOffset, double pixelToGlobalScale, float step) const;
};

struct UserLineRenderParams
{
  // Splits antimeridian crossings at world boundaries for tile indexing and clipping.
  // Skips points closer than Spline's minimum segment length to the previously kept point,
  // and lines left with fewer than two points.
  void AddSpline(std::vector<m2::PointD> const & points);

  // Recomputes section distances along the simplified geometry, keeping disconnected sections separate.
  std::vector<LineSpline> GetSimplifiedSplines(double minSqrLength) const;

  int m_minZoom = 1;
  DepthLayer m_depthLayer = DepthLayer::UserLineLayer;
  std::vector<LineLayer> m_layers;
  std::vector<LineSpline> m_splines;
  bool m_visible = true;
};

struct UserAreaRenderParams
{
  dp::Color m_fillColor = dp::Color::Transparent();
  dp::Color m_outlineColor;
  float m_outlineWidth = 0;  ///< 0 means no outline.
  m2::RectD m_limitRect;
  /// Closed Mercator rings of each polygon: the outer ring followed by its holes.
  std::vector<std::vector<m2::SharedSpline>> m_polygons;
  /// Bounds of each polygon, so that tiles skip the others.
  std::vector<m2::RectD> m_polygonRects;
  /// Only for filled areas: vertices of the same rings, which TessellateUserArea releases (splines skip short
  /// segments), and clockwise fill triangles, which it makes when a tile needs them.
  std::vector<std::vector<std::vector<m2::PointD>>> m_fillRings;
  std::vector<std::vector<m2::PointD>> m_triangles;
};

using UserMarksRenderCollection = std::unordered_map<kml::MarkId, drape_ptr<UserMarkRenderParams>>;
using UserLinesRenderCollection = std::unordered_map<kml::MarkId, drape_ptr<UserLineRenderParams>>;
using UserAreasRenderCollection = std::unordered_map<kml::AreaId, drape_ptr<UserAreaRenderParams>>;
using UserGroupsVisibilitySet = std::unordered_set<kml::MarkGroupId>;

class SourceBase
{
public:
  explicit SourceBase(UserGroupsVisibilitySet const * visibility) : m_visibility(visibility) {}
  void AddGroup(ref_ptr<MarksIDGroups> group) { m_groups.push_back(group); }
  bool IsEmpty() const { return m_groups.empty(); }

protected:
  template <class FnT>
  void ForEachVisibleGroup(FnT && fn) const
  {
    for (auto const & group : m_groups)
      for (auto const & [groupId, ids] : *group)
        if (m_visibility->contains(groupId))
          fn(*ids);
  }

private:
  UserGroupsVisibilitySet const * m_visibility;
  std::vector<ref_ptr<MarksIDGroups>> m_groups;
};

class MarksSource : public SourceBase
{
public:
  using SourceBase::SourceBase;

  /// Iterates marks across all visible groups, filtering by minZoom and tile containment.
  /// @param fn is called with UserMarkRenderParams const &.
  template <class FnT>
  void ForEachMark(TileKey const & tileKey, UserMarksRenderCollection const & marks, FnT && fn) const
  {
    auto const tileRect = tileKey.GetWrappedDataRect();
    ForEachVisibleGroup([&](IDCollections const & ids)
    {
      for (auto const markId : ids.m_markIds)
      {
        auto it = marks.find(markId);
        if (it == marks.end())
          continue;

        auto const & rp = *it->second;
        if (rp.m_isVisible && rp.m_minZoom <= tileKey.m_zoomLevel && tileRect.IsPointInside(rp.m_pivot))
          fn(rp);
      }
    });
  }
};

class TracksSource : public SourceBase
{
public:
  using SourceBase::SourceBase;

  /// Iterates unique tracks across all visible groups, skipping individually-hidden tracks
  /// (m_visible) and those above their minZoom.
  /// @param fn is called with UserLineRenderParams const &.
  template <class FnT>
  void ForEachUniqueTrack(int zoom, UserLinesRenderCollection const & lines, FnT && fn) const
  {
    std::unordered_set<kml::TrackId> visited;
    ForEachVisibleGroup([&](IDCollections const & ids)
    {
      for (auto const lineId : ids.m_lineIds)
        if (visited.insert(lineId).second)
        {
          auto it = lines.find(lineId);
          if (it != lines.end() && it->second->m_visible && it->second->m_minZoom <= zoom)
            fn(*it->second);
        }
    });
  }
};

struct UserMarkRenderData
{
  UserMarkRenderData(dp::RenderState const & state, drape_ptr<dp::RenderBucket> && bucket, TileKey const & tileKey)
    : m_state(state)
    , m_bucket(std::move(bucket))
    , m_tileKey(tileKey)
  {}

  dp::RenderState m_state;
  drape_ptr<dp::RenderBucket> m_bucket;
  TileKey m_tileKey;
};

using TUserMarksRenderData = std::vector<UserMarkRenderData>;

// Hit testing and search-symbol suppression need the same anchor and pixel offset as the sprite vertices.
drape_ptr<dp::OverlayHandle> CreateUserMarkOverlayHandle(UserMarkRenderParams const & renderInfo,
                                                         TileKey const & tileKey, m2::RectD const & pixelRect);

void CacheUserMarks(ref_ptr<dp::GraphicsContext> context, TileKey const & tileKey, ref_ptr<dp::TextureManager> textures,
                    MarksSource const & source, UserMarksRenderCollection const & renderParams, dp::Batcher & batcher);

void CacheUserLines(ref_ptr<dp::GraphicsContext> context, TileKey const & tileKey, ref_ptr<dp::TextureManager> textures,
                    TracksSource const & source, UserLinesRenderCollection const & renderParams, dp::Batcher & batcher);

/// Areas beyond the ordinary Mercator extent get no geometry.
drape_ptr<UserAreaRenderParams> GenerateAreaRenderInfo(kml::AreaData const & area);
/// Fills UserAreaRenderParams::m_triangles of the polygon once. It is slow, so it runs on the backend thread and
/// only for polygons that a tile needs.
void TessellateUserArea(UserAreaRenderParams & area, size_t polygon);

/// Pieces of a closed ring in the rect for its outline, simplified unless minSqrLength is 0. All vertices of the ring
/// are inner points of the pieces to get line joins: the end pieces of a ring that starts in the rect are joined, and
/// a ring in the rect repeats its first segment, which the depth test draws once. A start in the middle of an edge
/// wouldn't do, as simplification can move a corner there.
std::vector<m2::SharedSpline> ClipUserAreaRing(m2::SharedSpline const & ring, m2::RectD const & rect,
                                               double minSqrLength);

/// The tile rect inflated by the outline width: a vertex on a tile side is an inner point of the outline pieces of
/// both tiles, to get a line join, and outlines beyond the tile whose strokes reach into it are cached too.
/// @todo The padding doesn't keep the paint order of overlapping translucent outlines across tiles: a neighbor tile
/// that comes first may blend a later outline over this tile's pixels without an earlier one beyond its padding.
/// It needs a global area order of outline draws or strokes clipped by their tiles.
m2::RectD GetUserAreaOutlineRect(UserAreaRenderParams const & area, TileKey const & tileKey, double vs);

/// Areas in paint order with their outline depths, the same in all tiles and growing with the paint order. Their
/// fills get the same order below all outlines, so that fill copies of the replaced tiles fail the depth test.
/// Caching tessellates polygons on demand.
using UserAreasToCache = std::vector<std::pair<UserAreaRenderParams *, float>>;
void CacheUserAreas(ref_ptr<dp::GraphicsContext> context, TileKey const & tileKey, ref_ptr<dp::TextureManager> textures,
                    UserAreasToCache const & areas, dp::Batcher & batcher);
}  // namespace df
