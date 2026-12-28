#pragma once

#include "drape_frontend/animation/opacity_animation.hpp"
#include "drape_frontend/frame_values.hpp"
#include "drape_frontend/render_node.hpp"

#include "drape/graphics_context.hpp"

#include "geometry/point2d.hpp"
#include "geometry/screenbase.hpp"

#include <optional>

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

  void SetPosition(m2::PointD const & position) { m_position = position; }
  void Show(ESelectedObject obj, m2::PointD const & position, double positionZ, bool animateSelection);
  void Hide();
  void Render(ref_ptr<dp::GraphicsContext> context, ref_ptr<gpu::ProgramManager> mng, ScreenBase const & screen,
              int zoomLevel, FrameValues const & frameValues);

  std::optional<m2::PointD> GetPixelPosition(ScreenBase const & screen) const;
  double GetRadius() const { return m_radius; }
  double GetPositionZ() const { return m_positionZ; }

  ESelectedObject GetSelectedObject() const;

  bool SetSelectionGeometry(drape_ptr<RenderNode> && renderNode, int recacheId);
  int GetRecacheId() const { return m_recacheId; }
  m2::RectD const & GetSelectionGeometryBoundingBox() const { return m_selectionGeometry->GetBoundingBox(); }
  bool HasSelectionGeometry() const { return m_selectionGeometry != nullptr; }

private:
  // Discard geometry still in flight when the selected object changes.
  void ResetSelectionGeometry();

  m2::PointD m_position;
  double m_positionZ;
  double m_radius;
  ESelectedObject m_selectedObject;
  std::optional<OpacityAnimation> m_scaleAnimation;

  drape_ptr<RenderNode> m_renderNode;
  drape_ptr<RenderNode> m_trackRenderNode;

  drape_ptr<RenderNode> m_selectionGeometry;
  int m_recacheId = -1;
};
}  // namespace df
