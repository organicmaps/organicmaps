#include "testing/testing.hpp"

#include "drape_frontend/animation_system.hpp"
#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"

#include "drape_frontend/arrow3d.hpp"
#include "drape_frontend/drape_hints.hpp"
#include "drape_frontend/my_position_controller.hpp"
#include "drape_frontend/visual_params.hpp"

#include "platform/location.hpp"

#include "geometry/mercator.hpp"
#include "geometry/rect2d.hpp"
#include "geometry/screenbase.hpp"

#include <chrono>

namespace my_position_controller_tests
{
using df::test_support::VisualParamsFixture;

// Other tests in this binary rely on the visual scale set by VisualParamsFixture.
class ScopedVisualScale
{
public:
  explicit ScopedVisualScale(double vs) : m_prev(df::VisualParams::Instance().GetVisualScale())
  {
    df::VisualParams::Instance().SetVisualScale(vs);
  }
  ~ScopedVisualScale() { df::VisualParams::Instance().SetVisualScale(m_prev); }

private:
  double const m_prev;
};

m2::RectD const kViewport(0.0, 0.0, 600.0, 800.0);

// Returns the bottom offset of the position anchor in routing mode, in device pixels.
double GetRoutingOffsetY(df::MyPositionController & controller)
{
  m2::PointD anchor = m2::PointD::Zero();
  controller.CorrectScalePoint(anchor);
  return kViewport.maxY() - anchor.y;
}

// The routing anchor must follow the visual scale, which changes at runtime when the map is moved
// to a display with another scale (CarPlay/Android Auto connect and disconnect).
UNIT_CLASS_TEST(VisualParamsFixture, MyPositionController_RoutingOffsetFollowsVisualScale)
{
  df::MyPositionController::Params params(location::FollowAndRotate, 0.0 /* timeInBackground */, df::Hints{},
                                          true /* isRoutingActive */, false /* isAutozoomEnabled */,
                                          [](location::EMyPositionMode, bool) {});
  df::AnimationSystem animations;
  df::MyPositionController controller(std::move(params), nullptr /* notifier */, animations);
  controller.SetVisibleViewport(kViewport);

  // A position is needed to leave PendingPosition for FollowAndRotate, where the routing anchor is used.
  location::GpsInfo info;
  info.m_latitude = 0.0;
  info.m_longitude = 0.0;
  info.m_horizontalAccuracy = 10.0;
  controller.OnLocationUpdate(info, true /* isNavigable */, ScreenBase());
  TEST(controller.GetCurrentMode() == location::FollowAndRotate, (controller.GetCurrentMode()));

  double const visualScale = df::VisualParams::Instance().GetVisualScale();
  double constexpr kChangedVisualScale = 3.0;

  // The default offset is fully derived from the visual scale.
  double const defaultOffset = GetRoutingOffsetY(controller);
  TEST_GREATER(defaultOffset, 0.0, ());
  {
    ScopedVisualScale const guard(kChangedVisualScale);
    TEST_ALMOST_EQUAL_ABS(GetRoutingOffsetY(controller), defaultOffset * kChangedVisualScale / visualScale, 1e-9, ());
  }
  TEST_ALMOST_EQUAL_ABS(GetRoutingOffsetY(controller), defaultOffset, 1e-9, ());

  // An offset reported by the UI is in device pixels and is not scaled, but the arrow's size on top of it is.
  int constexpr kUiOffset = 5;
  controller.UpdateRoutingOffsetY(false /* useDefault */, kUiOffset);
  double const uiOffset = GetRoutingOffsetY(controller);
  TEST_ALMOST_EQUAL_ABS(uiOffset, kUiOffset + df::Arrow3d::GetMaxBottomSize() * visualScale, 1e-9, ());
  {
    ScopedVisualScale const guard(kChangedVisualScale);
    TEST_ALMOST_EQUAL_ABS(GetRoutingOffsetY(controller),
                          kUiOffset + df::Arrow3d::GetMaxBottomSize() * kChangedVisualScale, 1e-9, ());
  }

  controller.UpdateRoutingOffsetY(true /* useDefault */, 0 /* offsetY */);
  TEST_ALMOST_EQUAL_ABS(GetRoutingOffsetY(controller), defaultOffset, 1e-9, ());
}

UNIT_CLASS_TEST(VisualParamsFixture, StopFollowModesAndFirstFix)
{
  ScreenBase screen;
  screen.OnSize(0, 0, 800, 600);
  screen.SetFromRect(m2::AnyRectD(m2::RectD(-100, -100, 100, 100)));
  location::GpsInfo fix;
  fix.m_latitude = 47;
  fix.m_longitude = 8;
  fix.m_horizontalAccuracy = 5;
  fix.m_timestamp = 1;

  df::AnimationSystem animations;
  for (auto mode : {location::Follow, location::FollowAndRotate, location::NotFollow})
  {
    df::MyPositionController controller(
        {mode, 0.0 /* timeInBackground */, {}, false /* isRoutingActive */, false /* isAutozoomEnabled */, {}}, nullptr,
        animations);
    controller.OnUpdateScreen(screen);
    controller.OnLocationUpdate(fix, false /* isNavigable */, screen);
    TEST_EQUAL(controller.GetCurrentMode(), mode, ());
    controller.StopLocationFollow();
    TEST_EQUAL(controller.GetCurrentMode(), location::NotFollow, ());
  }

  df::MyPositionController pending({location::Follow,
                                    0.0 /* timeInBackground */,
                                    {},
                                    false /* isRoutingActive */,
                                    false /* isAutozoomEnabled */,
                                    {}},
                                   nullptr, animations);
  pending.OnUpdateScreen(screen);
  TEST_EQUAL(pending.GetCurrentMode(), location::PendingPosition, ());
  pending.StopLocationFollow();
  pending.OnLocationUpdate(fix, false /* isNavigable */, screen);
  TEST_EQUAL(pending.GetCurrentMode(), location::NotFollow, ());
}

UNIT_CLASS_TEST(VisualParamsFixture, ArrowAnimatesWithinTheTimeLimit)
{
  ScreenBase screen;
  screen.OnSize(0, 0, 800, 600);
  screen.SetFromRect(m2::AnyRectD(m2::RectD(-2.0, -2.0, 2.0, 2.0)));
  df::AnimationSystem animations;
  df::MyPositionController controller({location::NotFollow, 0.0, {}, false, false, {}}, nullptr, animations);
  controller.OnUpdateScreen(screen);

  location::GpsInfo fix;
  fix.m_horizontalAccuracy = 5.0;
  fix.m_timestamp = 1.0;
  controller.OnLocationUpdate(fix, false, screen);
  auto const start = controller.Position();

  // A short move starts at the displayed pose and takes kShortMoveTimeSec. The controller reads the clock itself, so
  // the test checks only the ends of the move.
  auto const duration =
      std::chrono::duration_cast<df::AnimationClock::duration>(std::chrono::duration<double>(df::kShortMoveTimeSec));
  fix.m_longitude = mercator::XToLon(start.x + 0.3);
  fix.m_timestamp += 1.0;
  controller.OnLocationUpdate(fix, false, screen);
  auto const moving = animations.GetArrowPose();
  TEST(moving.has_value(), ());
  TEST_EQUAL(moving->m_position, start, ());
  animations.Advance(df::AnimationClock::now() + duration);
  TEST(controller.GetDrawablePosition().EqualDxDy(controller.Position(), 1e-9), ());

  // A move that needs more than kMaxAnimationTimeSec snaps the arrow.
  fix.m_longitude = mercator::XToLon(start.x + 150.0);
  fix.m_timestamp += 1.0;
  controller.OnLocationUpdate(fix, false, screen);
  TEST(!animations.GetArrowPose().has_value(), ());
  TEST(controller.GetDrawablePosition().EqualDxDy(controller.Position(), 1e-9), ());
}
}  // namespace my_position_controller_tests
