#include "testing/testing.hpp"

#include "drape_frontend/drape_frontend_tests/shape_test_fixture.hpp"
#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"
#include "drape_frontend/route_renderer.hpp"

#include "drape/framebuffer.hpp"
#include "drape/gl_includes.hpp"
#include "drape/support_manager.hpp"
#include "drape/utils/projection.hpp"

#include "indexer/classificator_loader.hpp"

#include "qt_tstfrm/test_main_loop.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace route_preview_gpu_test
{
using df::test_support::VisualParamsFixture;

UNIT_CLASS_TEST(VisualParamsFixture, RoutePreview_ReplacesAndClearsDotsOnTheSameScreen)
{
  classificator::Load();
  RunTestInOpenGLOffscreenEnvironment("Route preview", []()
  {
    df::test_support::CurrentOGLContext graphics;
    graphics.Init(dp::ApiVersion::OpenGLES3);
    auto const context = make_ref(&graphics);
    dp::SupportManager::Instance().Init(context);
    gpu::ProgramManager programs;
    programs.Init(context);

    int constexpr kSize = 512;
    dp::Framebuffer target(dp::TextureFormat::RGBA8);
    target.SetSize(context, kSize, kSize);
    target.Bind();
    graphics.SetViewport(0, 0, kSize, kSize);
    graphics.SetClearColor(dp::Color::White());
    ScreenBase const screen({0, 0, kSize, kSize}, m2::AnyRectD(m2::RectD(-1, -1, 1, 1)));
    df::FrameValues frame;
    frame.m_projection = glsl::make_mat4(dp::MakeProjection(dp::ApiVersion::OpenGLES3, 0, kSize, kSize, 0).data());

    uint32_t requested = 0;
    df::RouteRenderer renderer([&](uint32_t count) { requested = count; });
    auto const render = [&](std::vector<m2::PointD> points)
    {
      renderer.SetPreview(std::move(points));
      renderer.UpdatePreview(screen);
      while (requested)
      {
        auto data = make_unique_dp<df::CirclesPackRenderData>();
        data->m_pointsCount = std::exchange(requested, 0);
        df::CirclesPackShape::Draw(context, *data);
        renderer.AddPreviewRenderData(context, std::move(data), make_ref(&programs));
        renderer.UpdatePreview(screen);
      }
      graphics.Clear(dp::ClearBits::ColorBit, 0);
      renderer.RenderRoute(context, make_ref(&programs), screen, false, frame);
    };
    int constexpr kBandHeight = kSize / 4;
    std::vector<uint8_t> pixels(kSize * kBandHeight * 4);
    auto const hasDots = [&](int band)
    {
      glReadPixels(0, band * kBandHeight, kSize, kBandHeight, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
      return std::ranges::any_of(pixels, [](uint8_t channel) { return channel != 255; });
    };

    // Fill several buffers in the lower half, then reuse just one for a short leg above it.
    std::vector<m2::PointD> points;
    for (int i = 0; i < 24; ++i)
      points.emplace_back(i % 2 == 0 ? -0.9 : 0.9, -0.9 + i * 0.03);
    render(std::move(points));
    TEST(hasDots(0) && hasDots(1), ());
    render({{-0.2, 0.75}, {0.2, 0.75}});
    TEST(!hasDots(0) && !hasDots(1), ("Replacing the preview must clear the previous dots"));
    TEST(hasDots(3), ("The new leg must be drawn"));
    render({});
    TEST(!hasDots(3), ());
  });
}
}  // namespace route_preview_gpu_test
