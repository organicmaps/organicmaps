#include "testing/testing.hpp"

#include "drape/overlay_tree.hpp"

#include "indexer/mwm_set.hpp"

#include <memory>

namespace overlay_tree_tests
{
class EdgeOverlays
{
  struct RegisteredMwm : MwmInfo
  {
    RegisteredMwm() { SetStatus(STATUS_REGISTERED); }
  };

  MwmSet::MwmId const m_mwm{std::make_shared<RegisteredMwm>()};

public:
  EdgeOverlays()
  {
    m_screen.OnSize(0, 0, 800, 600);
    m_screen.SetFromRect(m2::AnyRectD(m2::RectD(-100, -100, 100, 100)));
  }

  dp::SquareHandle MakeHandle(uint32_t index, double y, bool bound = false) const
  {
    return {dp::OverlayID(FeatureID(m_mwm, index)),
            dp::Center,
            m_screen.PtoG(m2::PointD(20, y)),
            {24, 24},
            {},
            index /* priority */,
            bound,
            0 /* minVisibleScale */,
            true /* isBillboard */};
  }

  ScreenBase m_screen;
};

UNIT_CLASS_TEST(EdgeOverlays, RemoveDisplacerHiddenBySelection)
{
  auto first = MakeHandle(3, 300);
  auto second = MakeHandle(2, 300);
  auto selected = MakeHandle(1, 300);
  dp::OverlayTree tree(1.0);
  tree.SetSelectedFeature(selected.GetOverlayID().m_featureId);
  tree.StartOverlayPlacing(m_screen, 10);
  tree.Add(make_ref(&first));
  tree.Add(make_ref(&second));
  tree.Add(make_ref(&selected));
  tree.EndOverlayPlacing();

  TEST(!first.IsVisible(), ());
  TEST(selected.IsVisible(), ());
  TEST(!tree.IsNeedUpdate(), ());
  TEST(tree.Remove(make_ref(&first)), ());
  TEST(tree.IsNeedUpdate(), ());
}

UNIT_CLASS_TEST(EdgeOverlays, RemoveRejectedBoundCaption)
{
  auto symbol = MakeHandle(1, 300);
  auto caption = MakeHandle(1, 340, true /* bound */);
  caption.SetOverlayRank(dp::OverlayRank1);
  auto rival = MakeHandle(9, 360);
  dp::OverlayTree tree(1.0);
  tree.StartOverlayPlacing(m_screen, 10);
  tree.Add(make_ref(&symbol));
  tree.Add(make_ref(&caption));
  tree.Add(make_ref(&rival));
  tree.EndOverlayPlacing();

  TEST(!symbol.IsVisible(), ());
  TEST(!caption.IsVisible(), ());
  TEST(rival.IsVisible(), ());
  TEST(!tree.IsNeedUpdate(), ());
  TEST(tree.Remove(make_ref(&caption)), ());
  TEST(tree.IsNeedUpdate(), ());
}
}  // namespace overlay_tree_tests
