#include "testing/testing.hpp"

#include "drape_frontend/drape_frontend_tests/shape_test_fixture.hpp"
#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"
#include "drape_frontend/poi_symbol_shape.hpp"
#include "drape_frontend/shape_view_params.hpp"

#include "drape/overlay_tree.hpp"
#include "drape/support_manager.hpp"

#include "qt_tstfrm/test_main_loop.hpp"

#include <vector>

namespace symbol_displacement_gpu_test
{
using df::test_support::VisualParamsFixture;

// A named fountain node inside an unnamed fountain area: https://www.openstreetmap.org/node/2478091664
UNIT_CLASS_TEST(VisualParamsFixture, SymbolDisplacement_PreferCaptioned)
{
  RunTestInOpenGLOffscreenEnvironment("Symbol displacement", []()
  {
    df::test_support::CurrentOGLContext graphicsContext;
    graphicsContext.Init(dp::ApiVersion::OpenGLES3);
    auto const context = make_ref(&graphicsContext);
    dp::SupportManager::Instance().Init(context);

    dp::TextureManager textures;
    df::test_support::InitTextureManager(context, textures);

    ScreenBase screen;
    screen.OnSize(0, 0, 1024, 1024);
    screen.SetFromRect(m2::AnyRectD(m2::RectD(-512, -512, 512, 512)));

    struct Symbol
    {
      uint32_t m_featureIndex;
      bool m_hasCaption;
      float m_depth = 0;
    };

    // Returns the index of the only feature which is left visible.
    auto const place = [&](std::vector<Symbol> const & symbols)
    {
      std::vector<drape_ptr<dp::RenderBucket>> buckets;
      dp::Batcher batcher(100 /* indexBufferSize */, 100 /* vertexBufferSize */);
      batcher.StartSession([&buckets](dp::RenderState const &, drape_ptr<dp::RenderBucket> && bucket)
      { buckets.push_back(std::move(bucket)); });
      for (auto const & s : symbols)
      {
        df::PoiSymbolViewParams params;
        params.m_featureId = FeatureID(MwmSet::MwmId(), s.m_featureIndex);
        params.m_depthLayer = df::DepthLayer::OverlayLayer;
        params.m_depth = s.m_depth;
        params.m_symbolName = "fountain-s";
        params.m_noCaption = !s.m_hasCaption;
        df::PoiSymbolShape(m2::PointD::Zero(), params, df::TileKey(0, 0, 17), 0 /* textIndex */)
            .Draw(context, make_ref(&batcher), make_ref(&textures));
      }
      batcher.EndSession(context);

      dp::OverlayTree tree(1.0 /* visualScale */);
      tree.StartOverlayPlacing(screen, 17 /* zoomLevel */);
      for (auto const & bucket : buckets)
        bucket->CollectOverlayHandles(make_ref(&tree));
      tree.EndOverlayPlacing();

      auto const & visible = tree.GetHandlesCache();
      TEST_EQUAL(visible.size(), 1, ());
      return (*visible.begin())->GetOverlayID().m_featureId.m_index;
    };

    // The caption wins regardless of the features order.
    TEST_EQUAL(place({{1, true}, {2, false}}), 1, ());
    TEST_EQUAL(place({{1, false}, {2, true}}), 2, ());
    // Equal symbols are still ordered by the feature index.
    TEST_EQUAL(place({{1, true}, {2, true}}), 2, ());
    TEST_EQUAL(place({{1, false}, {2, false}}), 2, ());
    // The caption does not outweigh the style priority.
    TEST_EQUAL(place({{1, false, 1.0f}, {2, true, 0.0f}}), 1, ());
  });
}
}  // namespace symbol_displacement_gpu_test
