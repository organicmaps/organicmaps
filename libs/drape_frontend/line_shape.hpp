#pragma once

#include "drape_frontend/map_shape.hpp"
#include "drape_frontend/render_state_extension.hpp"
#include "drape_frontend/shape_view_params.hpp"

#include "drape/binding_info.hpp"

#include "geometry/spline.hpp"

#include <compare>
#include <cstdint>
#include <map>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

namespace df
{
class LineShapeInfo
{
public:
  virtual ~LineShapeInfo() = default;

  virtual dp::BindingInfo const & GetBindingInfo() = 0;
  virtual dp::RenderState GetState() = 0;

  virtual ref_ptr<void> GetLineData() = 0;
  virtual uint32_t GetLineSize() = 0;

  //  virtual ref_ptr<void> GetJoinData() = 0;
  //  virtual uint32_t GetJoinSize() = 0;

  virtual dp::BindingInfo const & GetCapBindingInfo() = 0;
  virtual dp::RenderState GetCapState() = 0;
  virtual ref_ptr<void> GetCapData() = 0;
  virtual uint32_t GetCapSize() = 0;
};

/// Chooses depth levels for parts (segments and joins) of translucent lines of one tile, so that parts which overlap
/// don't blend twice, even if they belong to different lines. Lines must be added in their drawing order.
class TranslucentLines
{
public:
  using Part = std::pair<m2::PointD, m2::PointD>;
  using Levels = std::vector<uint8_t>;

  /// \returns the shift which keeps a line above lines of the first color of the same depth, whatever levels they have.
  float GetDepthShift(LineViewParams const & params);

  /// \param params are params of the line, lines of different depths or colors blend over each other as usual.
  /// \param isJoins is true for joins and caps, which are drawn after segments of all the lines.
  Levels Add(LineViewParams const & params, bool isJoins, std::vector<Part> const & parts);

private:
  struct AddedPart
  {
    Part m_part;
    double m_halfWidth;
    uint32_t m_line;
    uint8_t m_level;
  };

  struct Layer
  {
    std::vector<AddedPart> m_parts;
    // Indices of parts by grid cells.
    std::unordered_map<uint64_t, std::vector<uint32_t>> m_grid;
    double m_cellSize = 0;
    double m_maxHalfWidth = 0;
    uint32_t m_linesCount = 0;
  };

  struct Key
  {
    float m_depth;
    uint32_t m_color;
    bool m_isDashed;
    bool m_isJoins;

    auto operator<=>(Key const &) const = default;
  };

  std::map<Key, Layer> m_layers;
  std::map<float, uint32_t> m_firstColors;
};

class LineShape : public MapShape
{
public:
  /// \param drawnLines are translucent lines of the same tile. Without them all parts have the same depth.
  LineShape(m2::SharedSpline const & spline, LineViewParams const & params, TranslucentLines * drawnLines = nullptr);

  void Prepare(ref_ptr<dp::TextureManager> textures) const override;
  void Draw(ref_ptr<dp::GraphicsContext> context, ref_ptr<dp::Batcher> batcher,
            ref_ptr<dp::TextureManager> textures) const override;

private:
  glsl::vec2 ToShapeVertex2(m2::PointD const & vertex) const
  {
    return glsl::ToVec2(ConvertToLocal(vertex, m_params.m_tileCenter, kShapeCoordScalar));
  }

  template <class FnT>
  void ForEachSplineSection(FnT && fn) const;

  template <typename TBuilder>
  void Construct(TBuilder & builder) const;

  bool CanBeSimplified(int & lineWidth) const;

  bool HasJoins() const;
  bool HasCaps() const;

  /// Calls |fn| for each used depth level.
  template <class FnT>
  void ForEachLevel(FnT && fn) const;

  LineViewParams m_params;
  m2::SharedSpline m_spline;
  // Empty if all parts have the same depth.
  TranslucentLines::Levels m_segmentLevels;
  TranslucentLines::Levels m_joinLevels;
  float m_depthShift = 0;
  mutable std::unique_ptr<LineShapeInfo> m_lineShapeInfo;
  mutable bool m_isSimple;
};
}  // namespace df
