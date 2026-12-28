#include "drape_frontend/selection_shape.hpp"
#include "drape_frontend/animation/interpolations.hpp"
#include "drape_frontend/map_shape.hpp"
#include "drape_frontend/screen_operations.hpp"
#include "drape_frontend/selection_shape_generator.hpp"
#include "drape_frontend/shape_view_params.hpp"
#include "drape_frontend/tile_utils.hpp"
#include "drape_frontend/visual_params.hpp"

#include "shaders/program_manager.hpp"

#include "drape/texture_manager.hpp"

#include <array>

namespace df
{
namespace
{
// clang-format off
std::array<float, 20> const kHalfLineWidthInPixel = {
    // 1   2     3     4     5     6     7     8     9     10
    1.0f, 1.2f, 1.5f, 1.5f, 1.7f, 2.0f, 2.0f, 2.3f, 2.5f, 2.7f,
    // 11   12    13    14    15   16    17    18    19     20
    3.0f, 3.5f, 4.5f, 5.5f, 7.0, 9.0f, 10.0f, 14.0f, 22.0f, 27.0f};
// clang-format on
}  // namespace

SelectionShape::SelectionShape(ref_ptr<dp::GraphicsContext> context, ref_ptr<dp::TextureManager> mng)
  : m_position(m2::PointD::Zero())
  , m_positionZ(0.0)
  , m_selectedObject(OBJECT_EMPTY)
{
  m_renderNode = SelectionShapeGenerator::GenerateSelectionMarker(context, mng);
  m_trackRenderNode = SelectionShapeGenerator::GenerateTrackSelectionMarker(context, mng);
  m_radius = 15.0f * VisualParams::Instance().GetVisualScale();
}

void SelectionShape::UpdateMarkers(SelectionShape && markers)
{
  m_renderNode = std::move(markers.m_renderNode);
  m_trackRenderNode = std::move(markers.m_trackRenderNode);
  m_radius = markers.m_radius;
}

void SelectionShape::Show(ESelectedObject obj, m2::PointD const & position, double positionZ, bool animateSelection)
{
  m_position = position;
  m_positionZ = positionZ;
  m_selectedObject = obj;
  ResetSelectionGeometry();
  if (animateSelection && obj != OBJECT_TRACK)
    m_scaleAnimation.emplace(kPopUpTimeSec, 0.0, 1.0);
  else
    m_scaleAnimation.reset();
}

void SelectionShape::Hide()
{
  m_selectedObject = OBJECT_EMPTY;
  m_scaleAnimation.reset();
  ResetSelectionGeometry();
}

std::optional<m2::PointD> SelectionShape::GetPixelPosition(ScreenBase const & screen) const
{
  if (m_selectedObject == OBJECT_EMPTY)
    return {};

  m2::PointD pos = m_position;
  double posZ = m_positionZ;
  if (!m_selectionGeometry.empty())
  {
    pos = GetSelectionGeometryBoundingBox().Center();
    posZ = 0.0;
  }

  m2::PointD const pt = GtoPWrap(pos, screen);
  if (!screen.IsReverseProjection3d(pt))
    return screen.PtoP3d(pt, -posZ);
  return {};
}

void SelectionShape::Render(ref_ptr<dp::GraphicsContext> context, ref_ptr<gpu::ProgramManager> mng,
                            ScreenBase const & screen, int zoomLevel, FrameValues const & frameValues)
{
  if (m_selectedObject == OBJECT_EMPTY)
    return;

  if (m_selectionGeometry.empty())
  {
    m2::PointD const adjustedPos = AdjustPointForViewport(m_position, screen);

    gpu::ShapesProgramParams params;
    frameValues.SetTo(params);
    TileKey const key = GetTileKeyByPoint(adjustedPos, ClipTileZoomByMaxDataZoom(zoomLevel));
    params.m_modelView = glsl::make_mat4(key.GetTileBasedModelView(screen).m_data);

    m2::PointD const pos = MapShape::ConvertToLocal(adjustedPos, key.GetGlobalRect().Center(), kShapeCoordScalar);
    params.m_position = glsl::vec3(pos.x, pos.y, -m_positionZ);

    float accuracy = m_selectedObject == OBJECT_TRACK ? 1.0f : static_cast<float>(m_radius);
    if (m_scaleAnimation)
    {
      accuracy *= static_cast<float>(GetPopUpScale(m_scaleAnimation->GetOpacity()));
      if (m_scaleAnimation->IsFinished())
        m_scaleAnimation.reset();
    }
    if (screen.isPerspective())
    {
      m2::PointD const pt1 = screen.GtoP(adjustedPos);
      m2::PointD const pt2(pt1.x + 1, pt1.y);
      auto const scale = static_cast<float>(screen.PtoP3d(pt2).x - screen.PtoP3d(pt1).x);
      accuracy /= scale;
    }
    params.m_accuracy = accuracy;
    if (m_selectedObject == OBJECT_TRACK)
      m_trackRenderNode->Render(context, mng, params);
    else
      m_renderNode->Render(context, mng, params);
  }
  else
  {
    // Render selection geometry.
    double zoom = 0.0;
    int index = 0;
    float lerpCoef = 0.0f;
    ExtractZoomFactors(screen, zoom, index, lerpCoef);
    float const currentHalfWidth =
        InterpolateByZoomLevels(index, lerpCoef, kHalfLineWidthInPixel) * VisualParams::Instance().GetVisualScale();
    auto const screenHalfWidth = static_cast<float>(currentHalfWidth * screen.GetScale());

    gpu::ShapesProgramParams geomParams;
    frameValues.SetTo(geomParams);
    geomParams.m_lineParams = glsl::vec2(currentHalfWidth, screenHalfWidth);
    for (auto const & geometry : m_selectionGeometry)
    {
      geomParams.m_modelView = glsl::make_mat4(AdjustedScreen(screen, geometry->GetPivot()).GetShapeModelView().m_data);
      geometry->Render(context, mng, geomParams);
    }
  }
}

SelectionShape::ESelectedObject SelectionShape::GetSelectedObject() const
{
  return m_selectedObject;
}

void SelectionShape::AddSelectionGeometry(drape_ptr<RenderNode> && renderNode, int recacheId)
{
  if (m_recacheId != recacheId)
    return;

  m_scaleAnimation.reset();
  m_selectionGeometry.push_back(std::move(renderNode));
}

void SelectionShape::ResetSelectionGeometry()
{
  m_recacheId++;
  m_selectionGeometry.clear();
}

m2::RectD SelectionShape::GetSelectionGeometryBoundingBox() const
{
  m2::RectD rect;
  for (auto const & geometry : m_selectionGeometry)
    rect.Add(geometry->GetBoundingBox());
  return rect;
}
}  // namespace df
