#pragma once

#include "drape_frontend/animation/opacity_animation.hpp"
#include "drape_frontend/frame_values.hpp"
#include "drape_frontend/render_node.hpp"

#include "drape/graphics_context.hpp"

#include "geometry/point2d.hpp"
#include "geometry/screenbase.hpp"

#include <optional>
#include <vector>

namespace dp
{
class TextureManager;
}  // namespace dp

namespace gpu
{
class ProgramManager;
}  // namespace gpu

namespace df
{
class SelectionShape
{
public:
  enum ESelectedObject
  {
    OBJECT_EMPTY,
    OBJECT_POI,
    OBJECT_USER_MARK,
    OBJECT_MY_POSITION,
    OBJECT_TRACK
  };

  SelectionShape(ref_ptr<dp::GraphicsContext> context, ref_ptr<dp::TextureManager> mng);

  // Keep the selection and its geometry when the renderer recaches the markers.
  void UpdateMarkers(SelectionShape && markers);
  void SetPosition(m2::PointD const & position) { m_position = position; }
  void Show(ESelectedObject obj, m2::PointD const & position, double positionZ, bool animateSelection);
  void Hide();
  void Render(ref_ptr<dp::GraphicsContext> context, ref_ptr<gpu::ProgramManager> mng, ScreenBase const & screen,
              int zoomLevel, FrameValues const & frameValues);

  std::optional<m2::PointD> GetPixelPosition(ScreenBase const & screen) const;
  double GetRadius() const { return m_radius; }
  double GetPositionZ() const { return m_positionZ; }

  ESelectedObject GetSelectedObject() const;

  void AddSelectionGeometry(drape_ptr<RenderNode> && renderNode, int recacheId);
  /// Drops any previously added selection geometry and bumps the recache id so stale flushes
  /// from an in-flight build get discarded. The selection marker itself is not affected.
  void ResetSelectionGeometry();
  int GetRecacheId() const { return m_recacheId; }
  m2::RectD GetSelectionGeometryBoundingBox() const;
  bool HasSelectionGeometry() const { return !m_selectionGeometry.empty(); }

private:
  m2::PointD m_position;
  double m_positionZ;
  double m_radius;
  ESelectedObject m_selectedObject;
  std::optional<OpacityAnimation> m_scaleAnimation;

  drape_ptr<RenderNode> m_renderNode;
  drape_ptr<RenderNode> m_trackRenderNode;

  std::vector<drape_ptr<RenderNode>> m_selectionGeometry;
  int m_recacheId = -1;
};
}  // namespace df
