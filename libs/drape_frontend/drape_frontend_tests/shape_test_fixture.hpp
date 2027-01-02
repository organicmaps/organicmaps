#pragma once

#include "drape_frontend/map_shape.hpp"
#include "drape_frontend/user_mark_shapes.hpp"

#include "drape/batcher.hpp"
#include "drape/framebuffer.hpp"
#include "drape/oglcontext.hpp"
#include "drape/render_bucket.hpp"
#include "drape/render_state.hpp"
#include "drape/texture_manager.hpp"

#include "shaders/program_manager.hpp"

#include <QtGui/QImage>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace df::test_support
{
/// Lightweight OGLContext wrapper that assumes a GL context is already current
/// (e.g., set up by RunTestInOpenGLOffscreenEnvironment).
class CurrentOGLContext : public dp::OGLContext
{
public:
  void MakeCurrent() override {}
  void DoneCurrent() override {}
  void Present() override;

  void SetFramebuffer(ref_ptr<dp::BaseFramebuffer>) override {}
  void ForgetFramebuffer(ref_ptr<dp::BaseFramebuffer>) override {}
  void ApplyFramebuffer(std::string const &) override {}
};

/// Initializes texMng with the real colors, patterns and fonts.
void InitTextureManager(ref_ptr<dp::GraphicsContext> context, dp::TextureManager & texMng);

/// GPU-based test fixture for MapShape subclasses.
/// Renders shapes through the real OpenGL shader pipeline to an offscreen FBO.
///
/// Usage:
///   ShapeTestFixture fixture;
///   fixture.Render("Test Name", 400, 300, [](ShapeTestFixture & f)
///   {
///     f.AddShape(make_unique_dp<LineShape>(spline, params));
///   });
///   QImage const & img = fixture.GetLastImage();
///
class ShapeTestFixture
{
public:
  using ShapeCreatorFn = std::function<void(ShapeTestFixture &)>;

  /// Create shapes, render them through the GPU pipeline, and store the result as QImage.
  /// Handles GL context lifecycle (RunTestInOpenGLOffscreenEnvironment).
  /// @param createShapes — functor that calls AddShape() to populate geometry.
  void Render(char const * title, uint32_t width, uint32_t height, ShapeCreatorFn const & createShapes);

  /// Add a shape to the current batch. Only valid inside the Render() callback.
  void AddShape(drape_ptr<MapShape> && shape);

  /// Cache user lines into the current batch. Only valid inside the Render() callback.
  void AddUserLines(TileKey const & tileKey, TracksSource const & source,
                    UserLinesRenderCollection const & renderParams);
  /// Caches user areas in a batch of the tile, as the backend does.
  void AddUserAreas(TileKey const & tileKey, UserAreasToCache const & areas);

  /// Sets the scale from world coordinates to pixels. Must be called before Render().
  void SetWorldToPixelScale(float scale) { m_worldToPixelScale = scale; }
  void SetBackgroundColor(dp::Color color) { m_backgroundColor = color; }
  /// Sets the perspective transformation, as for the 3D view. Must be called before Render().
  void SetPivotTransform(glsl::mat4 const & transform) { m_pivotTransform = transform; }
  /// Sets the world point in the image center for tiles of user areas, the center of the first one by default.
  void SetViewCenter(m2::PointD const & center) { m_viewCenter = center; }

  /// The last rendered frame; valid after Render() returns.
  QImage const & GetLastImage() const { return m_lastImage; }

  /// Only valid inside the Render() callback.
  ref_ptr<dp::TextureManager> GetTextureManager() const { return make_ref(m_texMng); }

private:
  void Init(uint32_t width, uint32_t height);
  void Flush();
  void Render();
  void ReleaseGLResources();

  struct BucketEntry
  {
    dp::RenderState m_state;
    drape_ptr<dp::RenderBucket> m_bucket;
    /// Of the tile center from the view center, in pixels.
    glsl::vec2 m_tileShift = {0, 0};
  };

  uint32_t m_width = 0;
  uint32_t m_height = 0;
  float m_worldToPixelScale = 1.0f;
  dp::Color m_backgroundColor = dp::Color::White();
  glsl::mat4 m_pivotTransform = glsl::mat4(1.0f);
  std::optional<m2::PointD> m_viewCenter;
  drape_ptr<dp::Framebuffer> m_framebuffer;

  std::unique_ptr<dp::GraphicsContext> m_context;
  std::unique_ptr<dp::TextureManager> m_texMng;
  std::unique_ptr<gpu::ProgramManager> m_progMng;
  std::unique_ptr<dp::Batcher> m_batcher;

  std::vector<BucketEntry> m_buckets;
  QImage m_lastImage;
};

/// Compares rendered images of the same size. blendedRgbTolerance applies only to pixels with equal, non-opaque alpha.
/// On mismatch, logs difference statistics and saves <name>-actual.png, <name>-expected.png and
/// <name>-difference-mask.png in the writable directory for CI upload.
bool ImagesEqual(char const * name, QImage const & actual, QImage const & expected, int blendedRgbTolerance = 0);
}  // namespace df::test_support
