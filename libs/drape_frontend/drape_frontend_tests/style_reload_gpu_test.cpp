#include "testing/testing.hpp"

#include "drape_frontend/drape_frontend_tests/shape_test_fixture.hpp"
#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"
#include "drape_frontend/selection_shape.hpp"

#include "drape/support_manager.hpp"

#include "indexer/classificator_loader.hpp"

#include "qt_tstfrm/test_main_loop.hpp"

#include <QtCore/QTemporaryFile>

namespace style_reload_gpu_test
{
using df::test_support::VisualParamsFixture;

UNIT_CLASS_TEST(VisualParamsFixture, StyleReload_RefreshesPatternsAndKeepsSelection)
{
  RunTestInOpenGLOffscreenEnvironment("Style reload", []
  {
    classificator::Load();
    df::test_support::CurrentOGLContext context;
    context.Init(dp::ApiVersion::OpenGLES3);
    auto const ctx = make_ref(&context);
    dp::SupportManager::Instance().Init(ctx);
    dp::TextureManager textures;
    df::test_support::InitTextureManager(ctx, textures);

    df::SelectionShape selection(ctx, make_ref(&textures));
    selection.Show(df::SelectionShape::OBJECT_POI, {1, 2}, 0, false);
    textures.UpdateDynamicTextures(ctx);

    QTemporaryFile patterns;
    TEST(patterns.open(), ());
    auto const path = patterns.fileName();
    // A taller city-wall pattern at 150% display scale needs 21 rows.
    TEST_GREATER(patterns.write("8 8 6 8\n"), 0, ());
    patterns.close();
    dp::TextureManager::Params params;
    params.m_visualScale = 1.5;
    params.m_resPostfix = df::VisualParams::GetResourcePostfix(params.m_visualScale);
    params.m_patterns = path.toStdString();
    textures.ReloadStyleTextures(ctx, params);
    textures.UpdateDynamicTextures(ctx);

    dp::TextureManager::StippleRegion region;
    textures.GetStippleRegion({12, 12, 9, 12}, region);
    TEST_NOT_EQUAL(region.GetTexture()->GetID(), 0, ());
    TEST_EQUAL(region.GetMaskPixelSize().y, 21, ());
    TEST_LESS_OR_EQUAL(region.GetTexRect().maxY(), 1.0f, ());
    selection.UpdateMarkers(df::SelectionShape(ctx, make_ref(&textures)));
    TEST_EQUAL(selection.GetSelectedObject(), df::SelectionShape::OBJECT_POI, ());
  });
}
}  // namespace style_reload_gpu_test
