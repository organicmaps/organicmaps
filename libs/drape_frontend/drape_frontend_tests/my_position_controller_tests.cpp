#include "testing/testing.hpp"

#include "drape_frontend/animation_system.hpp"
#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"
#include "drape_frontend/my_position_controller.hpp"

#include "base/math.hpp"

#include "geometry/mercator.hpp"
#include "geometry/screenbase.hpp"

#include <chrono>

namespace my_position_controller_tests
{
using df::test_support::VisualParamsFixture;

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

class FollowCameraListener final : public df::MyPositionController::Listener
{
public:
  using Target = std::optional<df::ArrowPose>;
  void PositionChanged(m2::PointD const &, bool) override {}
  void ChangeModelView(m2::PointD const &, int, Target const &) override { m_azimuth.reset(); }
  void ChangeModelView(double azimuth, Target const &) override { m_azimuth = azimuth; }
  void ChangeModelView(m2::RectD const &, Target const &) override { m_azimuth.reset(); }
  void ChangeModelView(m2::PointD const & userPos, double azimuth, m2::PointD const & anchor, int,
                       Target const &) override
  {
    m_position = userPos;
    m_azimuth = azimuth;
    m_anchor = anchor;
  }
  void ChangeModelView(double, m2::PointD const & userPos, double azimuth, m2::PointD const & anchor,
                       Target const & target) override
  {
    ChangeModelView(userPos, azimuth, anchor, 0, target);
  }
  std::optional<double> m_azimuth;
  m2::PointD m_position;
  m2::PointD m_anchor;
};

UNIT_CLASS_TEST(VisualParamsFixture, FollowOrientationSurvivesPanningRouteChangesAndLostFix)
{
  using df::FollowOrientation;
  ScreenBase screen;
  screen.OnSize(0, 0, 800, 600);
  screen.SetFromRect(m2::AnyRectD(m2::RectD(-2.0, -2.0, 2.0, 2.0)));
  df::AnimationSystem animations;
  FollowCameraListener listener;
  df::MyPositionController controller({location::Follow, 0.0, {}, false, false, {}}, nullptr, animations);
  controller.SetListener(make_ref(&listener));
  controller.OnUpdateScreen(screen);
  controller.SetFollowOrientation(FollowOrientation::HeadingUp, false, screen);
  TEST_EQUAL(controller.GetCurrentMode(), location::PendingPosition, ());
  TEST(!listener.m_azimuth, ());

  location::GpsInfo fix;
  fix.m_bearing = 90;
  fix.m_horizontalAccuracy = 5;
  fix.m_timestamp = 1;
  controller.OnLocationUpdate(fix, false, screen);
  TEST_EQUAL(controller.GetCurrentMode(), location::Follow, ());
  TEST_EQUAL(listener.m_azimuth.value_or(-1.0), math::DegToRad(90.0), ());

  controller.SetFollowOrientation(FollowOrientation::NorthUp, true, screen);
  controller.ActivateRouting(16, false, true);
  TEST(controller.IsRouteFollowingActive(), ());
  TEST_EQUAL(listener.m_azimuth.value_or(-1.0), 0.0, ());
  TEST_EQUAL(listener.m_anchor, screen.PixelRectIn3d().Center(), ());
  controller.StopLocationFollow();
  controller.SetFollowOrientation(FollowOrientation::NorthUp, false, screen);
  TEST_EQUAL(controller.GetCurrentMode(), location::NotFollow, ());
  controller.SetFollowOrientation(FollowOrientation::NorthUp, true, screen);
  TEST(controller.IsRouteFollowingActive(), ());
  controller.LoseLocation();
  controller.SetFollowOrientation(FollowOrientation::NorthUp, true, screen);
  TEST_EQUAL(controller.GetCurrentMode(), location::PendingPosition, ());
  fix.m_bearing = 145;
  fix.m_longitude = 0.001;
  fix.m_timestamp = 2;
  controller.OnLocationUpdate(fix, true, screen);
  TEST_EQUAL(listener.m_position, controller.Position(), ());
  TEST_EQUAL(listener.m_azimuth.value_or(-1.0), 0.0, ());
  controller.SetFollowOrientation(FollowOrientation::HeadingUp, true, screen);
  TEST_EQUAL(listener.m_azimuth.value_or(-1.0), math::DegToRad(145.0), ());

  controller.DeactivateRouting();
  TEST_EQUAL(listener.m_azimuth.value_or(-1.0), math::DegToRad(145.0), ());
  controller.SetFollowOrientation(FollowOrientation::Automatic, false, screen);
  TEST_EQUAL(listener.m_azimuth.value_or(-1.0), 0.0, ());
  controller.UpdatePosition();
  TEST(!listener.m_azimuth, ("Phone follow is a center-only update again."));
}
}  // namespace my_position_controller_tests
