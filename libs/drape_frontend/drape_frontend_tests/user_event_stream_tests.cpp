#include "testing/testing.hpp"

#include "drape_frontend/animation/arrow_animation.hpp"
#include "drape_frontend/animation/interpolation_holder.hpp"
#include "drape_frontend/animation/show_hide_animation.hpp"
#include "drape_frontend/animation_system.hpp"
#include "drape_frontend/drape_frontend_tests/visual_params_fixture.hpp"
#include "drape_frontend/screen_operations.hpp"
#include "drape_frontend/selection_tracking.hpp"
#include "drape_frontend/user_event_stream.hpp"

#include "indexer/scales.hpp"

#include "geometry/angles.hpp"
#include "geometry/any_rect2d.hpp"
#include "geometry/mercator.hpp"

#include "base/scope_guard.hpp"
#include "base/thread.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <functional>
#include <list>
#include <thread>
#include <utility>

namespace user_event_stream_test
{
using df::test_support::VisualParamsFixture;
using namespace std::placeholders;
using namespace std::chrono_literals;

namespace
{
// The shorter side of the CameraAnimationFixture viewport.
double constexpr kViewportSide = 600.0;

// The time of a move over viewportSides lengths of the shorter viewport side that changes the zoom by zoomLevels.
double GetMoveTime(double viewportSides, double zoomLevels)
{
  double const pan =
      viewportSides == 0.0 ? 0.0 : std::max(df::kShortMoveTimeSec, viewportSides / df::kMoveViewportsPerSec);
  return std::min(std::max(pan, zoomLevels * df::kMoveTimeSecPerZoomLevel), df::kMaxMoveTimeSec);
}

// The time of a flight that changes the zoom by zoomLevels on arrival.
double GetFlyTime(double zoomLevels)
{
  return std::min(df::kMinFlyTimeSec + df::kFlyTimeSecPerZoomLevel * zoomLevels, df::kMaxFlyTimeSec);
}

// The scale of a flight over the given pixels of the screen.
double GetFlightScale(ScreenBase const & screen, double pixels)
{
  return screen.GetScale() * pixels / (df::kFlyViewports * kViewportSide);
}

// The time of a zoom step by the scale ratio.
double GetZoomTime(double ratio)
{
  return ratio * df::kZoomTimeSecPerScaleRatio;
}

// The zoom level that is levels away from the one of the screen, as search and bookmarks request.
int GetZoom(ScreenBase const & screen, int levels)
{
  return static_cast<int>(df::GetZoomLevel(screen.GetScale())) + levels;
}

// The zoom levels between the screen and the zoom.
double GetZoomLevels(ScreenBase const & screen, int zoom)
{
  return std::fabs(std::log2(screen.GetScale() / df::GetScreenScale(zoom)));
}

struct ListenerStub : df::UserEventStream::Listener
{
  void OnTap(m2::PointD const &, bool) override {}
  void OnForceTap(m2::PointD const &) override {}
  void OnDoubleTap(m2::PointD const &) override {}
  void OnTwoFingersTap() override {}
  bool OnSingleTouchFiltrate(m2::PointD const &, df::TouchEvent::ETouchType) override { return false; }
  void OnDragStarted() override {}
  void OnDragEnded(m2::PointD const &) override {}
  void OnScaleStarted() override {}
  void OnRotated() override {}
  void OnScrolled(m2::PointD const &) override {}
  void CorrectScalePoint(m2::PointD &) const override {}
  void CorrectGlobalScalePoint(m2::PointD &) const override {}
  void CorrectScalePoint(m2::PointD &, m2::PointD &) const override {}
  void OnScaleEnded() override {}
  void OnScaleRequested() override {}
  void OnTouchMapAction(df::TouchEvent::ETouchType, bool) override {}
};

// Zooms around the user position as MyPositionController does in the follow modes.
struct PositionListener : ListenerStub
{
  void CorrectScalePoint(m2::PointD & pt) const override { pt = m_pixel; }
  void CorrectGlobalScalePoint(m2::PointD & pt) const override { pt = m_position; }
  bool OnNewVisibleViewport(m2::RectD const &, m2::RectD const &, bool, m2::PointD &) override { return false; }

  m2::PointD m_position;
  m2::PointD m_pixel;
};
}  // namespace

class CameraAnimationFixture : public VisualParamsFixture
{
public:
  CameraAnimationFixture()
  {
    AddEvent<df::ResizeEvent>(800, static_cast<int>(kViewportSide));
    auto const time = AddEvent<df::SetRectEvent>(m2::RectD(-2.0, -2.0, 2.0, 2.0), false, false, false);
    Process(time);
  }

  template <typename Event, typename... Args>
  df::AnimationClock::time_point AddEvent(Args &&... args)
  {
    auto event = make_unique_dp<Event>(std::forward<Args>(args)...);
    auto const time = event->GetRequestTime();
    m_stream.AddEvent(std::move(event));
    return time;
  }

  void Finger(df::TouchEvent::ETouchType type, float x = 300, float y = 300)
  {
    auto touch = make_unique_dp<df::TouchEvent>();
    touch->SetTouchType(type);
    touch->SetFirstTouch({m2::PointF(x, y), 1});
    touch->SetFirstMaskedPointer(0);
    m_stream.AddEvent(std::move(touch));
  }

  ScreenBase const & Process(df::AnimationClock::time_point time)
  {
    bool changed, resized, active;
    return m_stream.ProcessEvents(changed, resized, active, time);
  }

  static df::AnimationClock::time_point At(df::AnimationClock::time_point time, double seconds)
  {
    return time + std::chrono::duration_cast<df::AnimationClock::duration>(std::chrono::duration<double>(seconds));
  }

  df::AnimationSystem m_animations;
  df::UserEventStream m_stream{m_animations};
};

UNIT_CLASS_TEST(CameraAnimationFixture, QueuedZoomReachesTargetInFirstLateFrame)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  m2::PointD const pixel(205, 227);
  auto const point = start.PtoG(pixel);
  auto const requestedAt = AddEvent<df::ScaleEvent>(2.0, pixel, true);

  auto const & screen = Process(At(requestedAt, GetZoomTime(2.0) + 0.3));
  TEST_ALMOST_EQUAL_ABS(screen.GetScale(), start.GetScale() / 2.0, 1e-10, ());
  TEST(screen.GtoP(point).EqualDxDy(pixel, 1e-6), (screen.GtoP(point), pixel));
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, RepeatedZoomAccumulatesBeforeFirstFrame)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  m2::PointD const pixel(290, 335);
  auto const point = start.PtoG(pixel);
  AddEvent<df::ScaleEvent>(2.0, pixel, true);
  auto const requestedAt = AddEvent<df::ScaleEvent>(2.0, pixel, true);

  // Both steps end in the time of the last one.
  auto const & intermediate = Process(At(requestedAt, GetZoomTime(2.0) * 0.2));
  TEST_LESS(intermediate.GetScale(), start.GetScale(), ());
  TEST_GREATER(intermediate.GetScale(), start.GetScale() / 4.0, ());
  TEST(intermediate.GtoP(point).EqualDxDy(pixel, 1e-6), (intermediate.GtoP(point), pixel));

  auto const & settled = Process(At(requestedAt, GetZoomTime(2.0) + 0.001));
  TEST_ALMOST_EQUAL_ABS(settled.GetScale(), start.GetScale() / 4.0, 1e-10, ());
  TEST(settled.GtoP(point).EqualDxDy(pixel, 1e-6), (settled.GtoP(point), pixel));
}

UNIT_CLASS_TEST(CameraAnimationFixture, QuickZoomStepsEndInTheTimeOfTheLastOne)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const center = start.PixelRect().Center();
  auto const first = AddEvent<df::ScaleEvent>(2.0, center, true);
  Process(At(first, GetZoomTime(2.0) / 2.0));

  // Qt's + and Alt++ shortcuts request different zoom factors.
  auto const second = AddEvent<df::ScaleEvent>(1.5, center, true);
  double const duration = GetZoomTime(1.5);
  Process(At(second, duration - 0.001));
  TEST(m_animations.IsCameraMoving(), ());
  auto const & settled = Process(At(second, duration + 0.001));
  TEST_ALMOST_EQUAL_ABS(settled.GetScale(), start.GetScale() / 3.0, 1e-10, ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, RepeatedZoomAccumulatesThroughPositionUpdates)
{
  PositionListener listener;
  m_stream.SetListener(make_ref(&listener));
  for (bool const followAndRotate : {false, true})
  {
    // The opposite step cancels the zoom, but not the recenter.
    for (double const factor : {2.0, 0.5})
    {
      ScreenBase const start = m_stream.GetCurrentScreen();
      listener.m_pixel = start.PixelRect().Center() + m2::PointD(0.0, followAndRotate ? 100.0 : 0.0);
      listener.m_position = start.PtoG(start.P3dtoP(listener.m_pixel + m2::PointD(40.0, 0.0)));
      AddEvent<df::ScaleEvent>(2.0, listener.m_pixel, true);
      if (followAndRotate)
      {
        // The arrow is off the screen center, so the turn also moves the screen origin.
        AddEvent<df::FollowAndRotateEvent>(listener.m_position, listener.m_pixel, 0.1, df::kDoNotChangeZoom);
      }
      else
      {
        AddEvent<df::SetCenterEvent>(listener.m_position, df::kDoNotChangeZoom, true, false,
                                     df::ArrowPose{listener.m_position, 0.0});
      }
      auto const requestedAt = AddEvent<df::ScaleEvent>(factor, listener.m_pixel, true);

      auto const & settled = Process(At(requestedAt, GetZoomTime(2.0) + 0.001));
      TEST_ALMOST_EQUAL_ABS(settled.GetScale(), start.GetScale() / (2.0 * factor), 1e-10, (followAndRotate, factor));
      TEST(settled.GtoP(listener.m_position).EqualDxDy(listener.m_pixel, 1e-6),
           (followAndRotate, factor, settled.GtoP(listener.m_position)));
    }
  }
  m_stream.SetListener(nullptr);
}

UNIT_CLASS_TEST(CameraAnimationFixture, OppositeZoomStepsCancel)
{
  Process(AddEvent<df::SetCenterEvent>(m2::PointD::Zero(), 12, false, false));
  ScreenBase const start = m_stream.GetCurrentScreen();
  // Off-center steps may come back with a rounding error, but they still cancel each other. So do the Android wheel
  // factor and its reciprocal, which don't restore the scale exactly at z12.
  m2::PointD const pixel(205, 227);
  for (double const factor : {2.0, double{1.7f}})
  {
    AddEvent<df::ScaleEvent>(factor, pixel, true);
    auto const time = AddEvent<df::ScaleEvent>(1.0 / factor, pixel, true);
    TEST(Process(At(time, 0.001)) == start, (factor));
    TEST(!m_animations.IsCameraMoving(), (factor));
  }
}

UNIT_CLASS_TEST(CameraAnimationFixture, ZoomStepGoesOnFromTheRequestTime)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const center = start.PixelRect().Center();
  auto const first = AddEvent<df::ScaleEvent>(2.0, center, true);
  Process(first);
  // The next step comes later than the last frame. Its zoom starts from the scale at that time.
  std::this_thread::sleep_for(50ms);
  auto const second = AddEvent<df::ScaleEvent>(2.0, center, true);
  double const elapsed = std::chrono::duration<double>(second - first).count();
  double const expected = start.GetScale() * (1.0 - 0.5 * std::min(1.0, elapsed / GetZoomTime(2.0)));
  TEST_ALMOST_EQUAL_ABS(Process(second).GetScale() / expected, 1.0, 1e-6, (elapsed));

  auto const & settled = Process(At(second, GetZoomTime(2.0) + 0.001));
  TEST_ALMOST_EQUAL_ABS(settled.GetScale(), start.GetScale() / 4.0, 1e-10, ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, ZoomStepScalesLinearly)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  m2::PointD const pixel(205, 227);
  auto const point = start.PtoG(pixel);
  auto const requestedAt = AddEvent<df::ScaleEvent>(2.0, pixel, true);

  auto const & moving = Process(At(requestedAt, GetZoomTime(2.0) * 0.5));
  TEST_ALMOST_EQUAL_ABS(moving.GetScale(), start.GetScale() * 0.75, 1e-10, ());
  TEST(moving.GtoP(point).EqualDxDy(pixel, 1e-6), (moving.GtoP(point), pixel));
  TEST(m_animations.IsCameraMoving(), ());

  auto const & settled = Process(At(requestedAt, GetZoomTime(2.0) + 0.001));
  TEST_ALMOST_EQUAL_ABS(settled.GetScale(), start.GetScale() / 2.0, 1e-10, ());
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, QuickZoomStepsChangeTheLevelEvenly)
{
  for (double const factor : {2.0, 0.5})
  {
    for (bool const headingUpdate : {false, true})
    {
      ScreenBase const start = m_stream.GetCurrentScreen();
      auto const center = start.PixelRect().Center();
      // The second step zooms by more than a level from the scale at its request. The level changes linearly, so that
      // the zoom doesn't jump in the last frames of a zoom-in or in the first frames of a zoom-out.
      auto const second = AddEvent<df::ScaleEvent>(factor, center, true);
      // The first step is halfway through at the request of the second one. No frame has shown it yet.
      ScreenBase firstTarget = start;
      firstTarget.Scale(factor);
      m_animations.StartMapAnimation(
          df::GetScaleAnimation(start, start.GetScale(), firstTarget, start.GetOrg(), center, GetZoomTime(2.0),
                                m2::PointD::Zero(), 0.0 /* arrowMoveDuration */, At(second, -GetZoomTime(2.0) / 2.0)));
      double const stepStart = Process(second).GetScale();
      TEST_ALMOST_EQUAL_ABS(stepStart, (start.GetScale() + firstTarget.GetScale()) / 2.0, 1e-10, (factor));
      auto const deadline = At(second, GetZoomTime(2.0));
      double const endScale = start.GetScale() / (factor * factor);
      TEST_GREATER(std::fabs(std::log2(stepStart / endScale)), 1.0, (factor));
      double const middle = Process(At(second, GetZoomTime(2.0) / 2.0)).GetScale();
      TEST_ALMOST_EQUAL_ABS(std::log2(middle), std::log2(stepStart * endScale) / 2.0, 1e-3, (factor));

      // A heading update that inherits the zoom keeps its deadline and its curve, although less than a level is left.
      // It comes later than the displayed frame, which an event with its own request time can't do, and the zoom goes
      // on from its scale at that time.
      if (headingUpdate)
      {
        TEST_LESS(std::fabs(std::log2(middle / endScale)), 1.0, (factor));
        ScreenBase const displayed = m_stream.GetCurrentScreen();
        ScreenBase target = displayed;
        target.SetFromParams(displayed.GetOrg(), -0.1, endScale);
        auto follow = df::GetFollowAnimation(displayed, target, displayed.GetOrg(), center, false /* isAutoZoom */,
                                             At(second, GetZoomTime(2.0) * 0.6), m_animations.GetMapAnimation(),
                                             m2::PointD::Zero());
        TEST(follow.has_value(), (factor));
        m_animations.StartMapAnimation(std::move(*follow));
        double const rest = Process(At(second, GetZoomTime(2.0) * 0.8)).GetScale();
        TEST_ALMOST_EQUAL_ABS(std::log2(rest), 0.2 * std::log2(stepStart) + 0.8 * std::log2(endScale), 1e-9, (factor));
        Process(deadline - 5ms);
        TEST(m_animations.IsCameraMoving(), (factor));
      }
      TEST_ALMOST_EQUAL_ABS(Process(deadline + 1ms).GetScale(), endScale, 1e-10, (factor, headingUpdate));
    }
  }
}

UNIT_CLASS_TEST(CameraAnimationFixture, ZoomOutAtThePoleZoomsOut)
{
  // The top of the screen is 10 px from the north pole, so the zoom-out also moves the map to keep it in the world.
  // Two quick steps change the zoom level linearly.
  auto const & world = df::GetWorldRect();
  for (int const steps : {1, 2})
  {
    ScreenBase const start = m_stream.GetCurrentScreen();
    double const top = (start.PixelRect().SizeY() / 2.0 + 10.0) * start.GetScale();
    Process(AddEvent<df::SetCenterEvent>(m2::PointD(0.0, world.maxY() - top), df::kDoNotChangeZoom, false, false));
    auto const center = start.PixelRect().Center();
    df::AnimationClock::time_point time;
    for (int i = 0; i < steps; ++i)
      time = AddEvent<df::ScaleEvent>(0.5, center, true);

    // The pole comes to the top of the screen and never moves away from it.
    double gap = 10.0;
    for (double t = 0.0; t < GetZoomTime(2.0); t += 0.01)
    {
      auto const & screen = Process(At(time, t));
      double const pixels = (world.maxY() - screen.ClipRect().maxY()) / screen.GetScale();
      TEST(pixels >= -1e-6 && pixels <= gap + 1e-6, (steps, t, pixels, gap));
      gap = pixels;
    }
    auto const & settled = Process(At(time, GetZoomTime(2.0) + 0.001));
    TEST(!m_animations.IsCameraMoving(), (steps));
    TEST_ALMOST_EQUAL_ABS(settled.GetScale(), start.GetScale() * (1 << steps), 1e-12, (steps));
  }
}

UNIT_CLASS_TEST(CameraAnimationFixture, FollowingZoomOutAtThePoleKeepsTheGapShrinking)
{
  // The first step shifts the map to keep it in the world, so the next one finds the user position off its pixel. That
  // isn't a recenter.
  PositionListener listener;
  auto const & world = df::GetWorldRect();
  auto const center = m_stream.GetCurrentScreen().PixelRect().Center();
  double const scale = m_stream.GetCurrentScreen().GetScale();
  listener.m_pixel = center;
  listener.m_position = m2::PointD(0.0, world.maxY() - (center.y + 200.0) * scale);
  Process(AddEvent<df::SetCenterEvent>(listener.m_position, df::kDoNotChangeZoom, false, false));
  m_stream.SetListener(make_ref(&listener));

  auto const getGap = [&](ScreenBase const & screen)
  { return (world.maxY() - screen.ClipRect().maxY()) / screen.GetScale(); };
  auto const first = AddEvent<df::ScaleEvent>(0.5, center, true);
  double gap = getGap(Process(At(first, GetZoomTime(2.0) * 0.5)));
  auto const second = AddEvent<df::ScaleEvent>(0.5, center, true);
  for (double t = 0.0; t < GetZoomTime(2.0); t += 0.01)
  {
    double const pixels = getGap(Process(At(second, t)));
    TEST(pixels >= -1e-6 && pixels <= gap + 1e-6, (t, pixels, gap));
    gap = pixels;
  }
  m_stream.SetListener(nullptr);
}

UNIT_CLASS_TEST(CameraAnimationFixture, ZoomStepChecksTheWorldBoundsAtTheDisplayedAngle)
{
  // The map is turned by 45 degrees, and the north pole is 1250 px above the screen center.
  Process(AddEvent<df::SetCenterEvent>(m2::PointD::Zero(), 10, false, false));
  ScreenBase const north = m_stream.GetCurrentScreen();
  auto const center = north.PixelRect().Center();
  m2::PointD const position(0.0, df::GetWorldRect().maxY() - 1250.0 * north.GetScale());
  AddEvent<df::RotateEvent>(math::pi4, false);
  Process(AddEvent<df::SetCenterEvent>(position, df::kDoNotChangeZoom, false, false));

  // A north-up heading update inherits the first step. The second step keeps the displayed angle, at which the
  // zoomed-out screen fits into the world only below the position.
  AddEvent<df::ScaleEvent>(0.5, center, true);
  AddEvent<df::FollowAndRotateEvent>(position, center, 0.0, df::kDoNotChangeZoom);
  auto const time = AddEvent<df::ScaleEvent>(0.5, center, true);
  auto const & settled = Process(At(time, GetZoomTime(2.0) + 0.001));
  TEST_ALMOST_EQUAL_ABS(settled.GetScale(), north.GetScale() * 4.0, 1e-12, ());
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, QuickZoomStepsKeepTheArrowOfARecenterAtItsPixel)
{
  PositionListener listener;
  m_stream.SetListener(make_ref(&listener));
  ScreenBase const start = m_stream.GetCurrentScreen();
  listener.m_pixel = start.PixelRect().Center();
  listener.m_position = start.PtoG(listener.m_pixel + m2::PointD(40.0, 0.0));
  m_animations.HoldArrowPose({start.GetOrg(), 0.0});
  // The arrow of a position update between quick steps moves for longer than the last step zooms.
  double const factor = 1.7f;
  TEST_LESS(GetZoomTime(factor), df::kShortMoveTimeSec, ());
  AddEvent<df::ScaleEvent>(factor, listener.m_pixel, true);
  AddEvent<df::ScaleEvent>(factor, listener.m_pixel, true);
  auto const fixTime = AddEvent<df::SetCenterEvent>(listener.m_position, df::kDoNotChangeZoom, true, false,
                                                    df::ArrowPose{listener.m_position, 0.0});
  auto const time = AddEvent<df::ScaleEvent>(factor, listener.m_pixel, true);

  // The zoom level is linear, but the position under the arrow pixel moves in time with the arrow, which the request
  // of the fix started a moment earlier.
  double const lead = 40.0 / df::kShortMoveTimeSec * std::chrono::duration<double>(time - fixTime).count();
  for (double t = 0.2; t < 1.0; t += 0.1)
  {
    auto const & screen = Process(At(time, df::kShortMoveTimeSec * t));
    auto const arrow = m_animations.GetArrowPose();
    TEST(arrow.has_value(), (t));
    double const offset = screen.GtoP(arrow->m_position).Length(listener.m_pixel);
    TEST_LESS(offset, 1e-3 + lead * start.GetScale() / screen.GetScale(), (t));
  }
  m_stream.SetListener(nullptr);
}

UNIT_CLASS_TEST(CameraAnimationFixture, ZoomStepDoesNotWaitForAnArrowItDoesNotFollow)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  m_animations.HoldArrowPose({start.GetOrg(), 0.0});
  auto const time = AddEvent<df::ScaleEvent>(2.0, start.PixelRect().Center(), true);
  m_animations.AnimateArrowTo({start.GetOrg() + m2::PointD(1.0, 0.0), 0.0}, time, 1.0 /* moveDuration */,
                              0.0 /* rotateDuration */);
  Process(At(time, GetZoomTime(2.0) + 0.001));
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, RecenterDuringQuickZoomStepsBringsThePositionCloser)
{
  // My Position is pressed during a zoom-in by three levels. The arrow stays or moves only by a small part of the way.
  for (double const arrowMove : {0.0, 1.0})
  {
    Process(AddEvent<df::SetCenterEvent>(m2::PointD::Zero(), 8, false, false));
    ScreenBase const start = m_stream.GetCurrentScreen();
    auto const center = start.PixelRect().Center();
    double offset = 110.0;
    auto const position = start.PtoG(center + m2::PointD(offset, 0.0));
    df::ArrowPose const arrowEnd{position, 0.0};
    if (arrowMove != 0.0)
      m_animations.HoldArrowPose({start.PtoG(center + m2::PointD(offset - arrowMove, 0.0)), 0.0});
    auto const time = AddEvent<df::SetCenterEvent>(position, df::kDoNotChangeZoom, true, false,
                                                   arrowMove != 0.0 ? std::optional(arrowEnd) : std::nullopt);
    ScreenBase target = start;
    target.Scale(8.0);
    m_animations.StartMapAnimation(
        df::GetScaleAnimation(start, start.GetScale(), target, start.GetOrg(), center, GetZoomTime(2.0),
                              m2::PointD::Zero(), 0.0 /* arrowMoveDuration */, At(time, -GetZoomTime(2.0) * 0.4)));
    for (double t = 0.0; t < df::kShortMoveTimeSec; t += 0.01)
    {
      auto const & screen = Process(At(time, t));
      double const pixels = screen.GtoP(m_animations.GetArrowPose().value_or(arrowEnd).m_position).Length(center);
      TEST_LESS(pixels, offset + 1e-6, (arrowMove, t));
      offset = pixels;
    }
    auto const & settled = Process(At(time, df::kMaxAnimationTimeSec));
    TEST(settled.GtoP(position).EqualDxDy(center, 1e-3), (arrowMove, settled.GtoP(position)));
    TEST_ALMOST_EQUAL_ABS(settled.GetScale() / target.GetScale(), 1.0, 1e-9, (arrowMove));
    Process(At(time, df::kMaxAnimationTimeSec + 0.1));
  }
}

UNIT_CLASS_TEST(CameraAnimationFixture, ZoomStepDoesNotHurryARecenterForAStoppingArrow)
{
  PositionListener listener;
  m_stream.SetListener(make_ref(&listener));
  ScreenBase const start = m_stream.GetCurrentScreen();
  listener.m_pixel = start.PixelRect().Center();
  listener.m_position = start.PtoG(listener.m_pixel + m2::PointD(100.0, 0.0));
  m_animations.HoldArrowPose({start.PtoG(listener.m_pixel + m2::PointD(99.0, 0.0)), 0.0});
  auto const time = AddEvent<df::ScaleEvent>(2.0, listener.m_pixel, true);
  // The arrow stops 5 ms after the step.
  m_animations.AnimateArrowTo({listener.m_position, 0.0}, time, 0.005 /* moveDuration */, 0.0 /* rotateDuration */);
  TEST_GREATER(Process(At(time, 0.01)).GtoP(listener.m_position).Length(listener.m_pixel), 80.0, ());
  TEST(Process(At(time, GetZoomTime(2.0) + 0.001)).GtoP(listener.m_position).EqualDxDy(listener.m_pixel, 1e-3), ());
  m_stream.SetListener(nullptr);
}

UNIT_CLASS_TEST(CameraAnimationFixture, ZoomStepAddsToTheDisplayedScaleAfterTheZoomEnds)
{
  // The zoomed-out map doesn't fit into the world with the position at the center, so the displayed scale stays smaller
  // than the end one. The follow turns the map after its zoom ends.
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const center = start.PixelRect().Center();
  m2::PointD const position(0.0, df::GetWorldRect().maxY() - 450.0 * start.GetScale());
  Process(AddEvent<df::SetCenterEvent>(position, df::kDoNotChangeZoom, false, false));
  AddEvent<df::ScaleEvent>(0.5, center, true);
  auto const time = AddEvent<df::FollowAndRotateEvent>(position, center, math::pi2, df::kDoNotChangeZoom);
  double const displayed = Process(At(time, GetZoomTime(2.0) + 0.05)).GetScale();
  TEST(m_animations.IsCameraMoving(), ());
  TEST_LESS(displayed, start.GetScale() * 1.9, ());

  auto const & settled = Process(At(AddEvent<df::ScaleEvent>(2.0, center, true), df::kMaxAnimationTimeSec));
  TEST_ALMOST_EQUAL_ABS(settled.GetScale() / displayed, 0.5, 1e-9, ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, ZoomStepsStopAtTheMaximumZoom)
{
  auto const zoomToTheUpperStyleScale = [this]
  { Process(AddEvent<df::SetCenterEvent>(m2::PointD::Zero(), scales::GetUpperStyleScale(), false, false)); };
  zoomToTheUpperStyleScale();
  ScreenBase const start = m_stream.GetCurrentScreen();
  // A step 300 px off the center keeps the tapped point when it stops at the maximum zoom.
  m2::PointD const pixel = start.PixelRect().Center() + m2::PointD(300.0, 0.0);
  auto const point = start.PtoG(pixel);
  auto const & max = Process(At(AddEvent<df::ScaleEvent>(2.0, pixel, true), df::kMaxAnimationTimeSec));
  TEST_GREATER(max.GetScale(), start.GetScale() / 2.0, ());
  TEST(max.GtoP(point).EqualDxDy(pixel, 1e-6), (max.GtoP(point)));
  double const duration = GetZoomTime(start.GetScale() / max.GetScale());

  // A step beyond the maximum zoom neither restarts the running zoom nor moves the tapped point.
  zoomToTheUpperStyleScale();
  auto const time = AddEvent<df::ScaleEvent>(2.0, pixel, true);
  AddEvent<df::ScaleEvent>(2.0, pixel, true);
  Process(At(time, duration - 0.005));
  TEST(m_animations.IsCameraMoving(), ());
  auto const & settled = Process(At(time, duration + 0.001));
  TEST(!m_animations.IsCameraMoving(), ());
  TEST(settled.GtoP(point).EqualDxDy(pixel, 1e-6), (settled.GtoP(point)));
}

UNIT_CLASS_TEST(CameraAnimationFixture, PanStepsReplaceThePreviousDestinationAndAccumulate)
{
  // Three quarters of the shorter viewport side.
  auto const centerTime = AddEvent<df::SetCenterEvent>(m2::PointD(3.0, 0.0), df::kDoNotChangeZoom, true, false);
  ScreenBase expected = Process(At(centerTime, GetMoveTime(0.75, 0.0) * 0.5));
  TEST(m_animations.IsCameraMoving(), ());

  // The second step moves the destination of the first one and keeps its time.
  double constexpr kStep = 0.1;
  AddEvent<df::MoveEvent>(kStep, 0.0, true);
  auto const panTime = AddEvent<df::MoveEvent>(kStep, 0.0, true);
  double const stepPixels = kStep * expected.PixelRectIn3d().SizeX();
  expected.Move(2.0 * stepPixels, 0.0);

  auto const & screen = Process(At(panTime, GetMoveTime(stepPixels / kViewportSide, 0.0) + 0.001));
  TEST(screen.GetOrg().EqualDxDy(expected.GetOrg(), 1e-9), (screen.GetOrg(), expected.GetOrg()));
}

UNIT_CLASS_TEST(CameraAnimationFixture, DragStopsFollowAtDisplayedPosition)
{
  auto const & start = m_stream.GetCurrentScreen();
  auto const anchor = start.PixelRect().Center();
  auto const position = start.PtoG(anchor + m2::PointD(100, 0));
  int const zoom = static_cast<int>(df::GetZoomLevel(start.GetScale())) + 1;
  auto const requestedAt = AddEvent<df::FollowAndRotateEvent>(position, anchor, 0.4, zoom);

  ScreenBase const displayed = Process(requestedAt + 50ms);
  TEST(m_animations.IsCameraMoving(), ());
  Finger(df::TouchEvent::TOUCH_DOWN);
  Finger(df::TouchEvent::TOUCH_MOVE, 330, 300);
  Finger(df::TouchEvent::TOUCH_MOVE, 350, 300);
  auto const & screen = Process(requestedAt + 65ms);
  TEST(m_stream.IsInUserAction(), ());
  TEST(screen == displayed, (screen.GetOrg(), displayed.GetOrg()));
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, TapLetsAutoZoomFinish)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  double const target = start.GetScale() * 0.7;
  auto const time = AddEvent<df::FollowAndRotateEvent>(start.GetOrg(), start.PixelRect().Center(), 0.0, target);
  Process(time + 60ms);
  Finger(df::TouchEvent::TOUCH_DOWN);
  Finger(df::TouchEvent::TOUCH_UP);
  Process(time + 85ms);
  TEST(m_animations.IsCameraMoving(), ());
  double const duration = df::kAutoZoomTimeSecPerScaleRatio / 0.7;
  TEST_ALMOST_EQUAL_ABS(Process(At(time, duration + 0.001)).GetScale(), target, 1e-10, ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, DoubleTapAndHoldTakesOverFromFollow)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  Finger(df::TouchEvent::TOUCH_DOWN);
  Finger(df::TouchEvent::TOUCH_UP);
  Finger(df::TouchEvent::TOUCH_DOWN);
  auto const time =
      AddEvent<df::FollowAndRotateEvent>(start.GetOrg(), start.PixelRect().Center(), 0.0, start.GetScale() * 0.8);
  Finger(df::TouchEvent::TOUCH_MOVE, 300, 335);
  Finger(df::TouchEvent::TOUCH_MOVE, 300, 360);
  auto const & screen = Process(time + 70ms);
  TEST(m_stream.IsInUserAction(), ());
  TEST(!m_animations.IsCameraMoving(), ());
  TEST_LESS(screen.GetScale(), start.GetScale() * 0.5, ());
}

namespace
{
struct SelectionOffsetListener : ListenerStub
{
  bool OnNewVisibleViewport(m2::RectD const &, m2::RectD const &, bool needOffset, m2::PointD & offset) override
  {
    offset = m_offset;
    return needOffset;
  }

  m2::PointD const m_offset{0.1, 0.05};
};

// Keeps a selected point visible the way FrontendRenderer::OnNewVisibleViewport() does.
struct SelectionTrackingListener : ListenerStub
{
  static double constexpr kHalfSize = 30;

  SelectionTrackingListener(df::UserEventStream const & stream, m2::PointD const & selection)
    : m_stream(stream)
    , m_selection(selection)
  {}

  bool OnNewVisibleViewport(m2::RectD const & oldViewport, m2::RectD const & newViewport, bool needOffset,
                            m2::PointD & offset) override
  {
    if (!needOffset)
      return false;

    auto const screen = m_stream.GetTargetScreen();
    auto const pos = screen.GtoP(m_selection);
    auto const pixelOffset = m_info.CalcOffset(oldViewport, newViewport, m2::RectD(pos, kHalfSize, kHalfSize), pos);
    if (pixelOffset == m2::PointD::Zero())
      return false;

    offset = screen.PtoG(pos + pixelOffset) - screen.PtoG(pos);
    return true;
  }

  df::UserEventStream const & m_stream;
  m2::PointD const m_selection;
  df::SelectionTrackInfo m_info;
};
}  // namespace

UNIT_CLASS_TEST(CameraAnimationFixture, UnchangedVisibleViewportPreservesCameraAnimation)
{
  auto const viewport = m_stream.GetVisibleViewport();
  m2::PointD const destination(0.5, 0.0);
  auto const time = AddEvent<df::SetCenterEvent>(destination, df::kDoNotChangeZoom, true, true);
  AddEvent<df::SetVisibleViewportEvent>(viewport);

  auto const & moving = Process(At(time, df::kShortMoveTimeSec * 0.25));
  TEST(m_animations.IsCameraMoving(), ());
  TEST_LESS(moving.GetOrg().x, destination.x, ());
  TEST(Process(At(time, df::kShortMoveTimeSec + 0.001)).GetOrg().EqualDxDy(destination, 1e-6), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, ChangedVisibleViewportAnimatesToTheTrackedCenter)
{
  m2::PointD const destination(0.5, 0.0);
  auto const time = AddEvent<df::SetCenterEvent>(destination, df::kDoNotChangeZoom, true, true);
  Process(At(time, df::kShortMoveTimeSec * 0.25));

  m2::RectD const viewport(0.0, 0.0, 800.0, 420.0);
  auto const layoutTime = AddEvent<df::SetVisibleViewportEvent>(viewport);
  auto const & moving = Process(At(layoutTime, df::kShortMoveTimeSec * 0.5));
  TEST(m_animations.IsCameraMoving(), ());
  TEST_LESS(moving.GetOrg().x, destination.x, ());

  auto const & settled = Process(At(layoutTime, df::kShortMoveTimeSec + 0.001));
  TEST(!m_animations.IsCameraMoving(), ());
  TEST(settled.GtoP(destination).EqualDxDy(viewport.Center(), 1e-6), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, VisibleViewportOffsetAnimatesWhileIdle)
{
  SelectionOffsetListener listener;
  m_stream.SetListener(make_ref(&listener));
  auto const start = m_stream.GetCurrentScreen().GetOrg();
  auto const layoutTime = AddEvent<df::SetVisibleViewportEvent>(m2::RectD(0.0, 0.0, 800.0, 420.0));
  auto const & moving = Process(At(layoutTime, df::kShortMoveTimeSec * 0.5));
  TEST(m_animations.IsCameraMoving(), ());
  // The move eases out: more than a half of the offset in a half of the time.
  double const moved = moving.GetOrg().Length(start) / listener.m_offset.Length();
  TEST(moved > 0.5 && moved < 1.0, (moved));
  TEST(moving.GetOrg().EqualDxDy(start - listener.m_offset * moved, 1e-9), (moving.GetOrg()));
  TEST(Process(At(layoutTime, df::kShortMoveTimeSec + 0.001)).GetOrg().EqualDxDy(start - listener.m_offset, 1e-9), ());
  m_stream.SetListener(nullptr);
}

UNIT_CLASS_TEST(CameraAnimationFixture, UnchangedVisibleViewportMovesANewSelectionIntoView)
{
  // A new selection sends the same visible viewport again to move the selection into it.
  SelectionOffsetListener listener;
  m_stream.SetListener(make_ref(&listener));
  auto const start = m_stream.GetCurrentScreen().GetOrg();
  auto const time = AddEvent<df::SetVisibleViewportEvent>(m_stream.GetVisibleViewport());
  TEST(Process(At(time, df::kShortMoveTimeSec + 0.001)).GetOrg().EqualDxDy(start - listener.m_offset, 1e-9), ());
  m_stream.SetListener(nullptr);
}

UNIT_CLASS_TEST(CameraAnimationFixture, SelectionOffsetMovesTheCameraDestination)
{
  SelectionOffsetListener listener;
  m_stream.SetListener(make_ref(&listener));
  m2::PointD const destination(0.5, 0.0);
  auto const time = AddEvent<df::SetCenterEvent>(destination, df::kDoNotChangeZoom, true, false);
  Process(At(time, df::kShortMoveTimeSec * 0.25));
  auto const layoutTime = AddEvent<df::SetVisibleViewportEvent>(m2::RectD(0.0, 0.0, 800.0, 420.0));
  Process(At(layoutTime, df::kShortMoveTimeSec * 0.3));
  TEST(m_animations.IsCameraMoving(), ());
  auto const & settled = Process(At(layoutTime, df::kShortMoveTimeSec + 0.001));
  TEST(settled.GetOrg().EqualDxDy(destination - listener.m_offset, 1e-6), ());
  m_stream.SetListener(nullptr);
}

// A track opened from a list is selected before its camera move is applied. The place page that rises next must keep
// the track start visible on the fitted camera, not on the previous one.
UNIT_CLASS_TEST(CameraAnimationFixture, SelectionTrackingFollowsQueuedCameraMove)
{
  m2::RectD const track(1.0, -1.0, 3.0, 0.0);
  m2::PointD const trackStart(2.8, -0.8);
  SelectionTrackingListener listener(m_stream, trackStart);
  m_stream.SetListener(make_ref(&listener));

  auto const time =
      AddEvent<df::SetRectEvent>(track, false /* rotate */, true /* isAnim */, true /* useVisibleViewport */);
  m2::RectD const panelUp(0.0, 0.0, 800.0, 400.0);
  AddEvent<df::SetVisibleViewportEvent>(panelUp);
  Process(time);
  TEST(m_animations.IsCameraMoving(), ());

  // The fit centres the track horizontally, and the panel only lifts the start to its top edge.
  auto const & settled = Process(time + 1s);
  TEST(!m_animations.IsCameraMoving(), ());
  TEST_ALMOST_EQUAL_ABS(settled.GetOrg().x, track.Center().x, 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(settled.GtoP(trackStart).y, panelUp.maxY() - SelectionTrackingListener::kHalfSize, 1e-6, ());
  m_stream.SetListener(nullptr);
}

UNIT_CLASS_TEST(CameraAnimationFixture, CenterAnimatesPanAndZoomTogether)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const & viewport = start.PixelRect();
  auto const destination = start.PtoG(viewport.Center() + m2::PointD(2.0 * viewport.SizeX(), 0.0));
  int const zoom = GetZoom(start, 2);
  double const targetScale = df::GetScreenScale(zoom);
  double const duration = GetMoveTime(2.0 * viewport.SizeX() / kViewportSide, GetZoomLevels(start, zoom));
  auto const time = AddEvent<df::SetCenterEvent>(destination, zoom, true, false);

  auto const & moving = Process(At(time, duration * 0.1));
  TEST_GREATER(moving.GetOrg().x, start.GetOrg().x, ());
  TEST_LESS(moving.GetOrg().x, destination.x, ());
  TEST_GREATER(moving.GetScale(), targetScale, ());
  TEST_LESS(moving.GetScale(), start.GetScale(), ());

  auto const & settled = Process(At(time, duration + 0.001));
  TEST(settled.GetOrg().EqualDxDy(destination, 1e-9), ());
  TEST_ALMOST_EQUAL_ABS(settled.GetScale(), targetScale, 1e-10, ());
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, NearbyCenterMovesWithoutZoomingOut)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  // Four lengths of the shorter viewport side.
  double const duration = GetMoveTime(4.0, 0.0 /* zoomLevels */);
  auto const destination = start.PtoG(start.PixelRect().Center() + m2::PointD(4.0 * kViewportSide, 0.0));
  auto const time = AddEvent<df::SetCenterEvent>(destination, df::kDoNotChangeZoom, true, false);

  auto const & moving = Process(At(time, duration * 0.5));
  double const moved = moving.GetOrg().Length(start.GetOrg()) / destination.Length(start.GetOrg());
  TEST(moved > 0.5 && moved < 1.0, (moved));
  TEST_EQUAL(moving.GetScale(), start.GetScale(), ());
  TEST(Process(At(time, duration + 0.001)).GetOrg().EqualDxDy(destination, 1e-9), ());
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, NearbyZoomInPansFirstAndZoomsThroughout)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const destination = start.PtoG(start.PixelRect().Center() + m2::PointD(kViewportSide, 0.0));
  int const zoom = GetZoom(start, 3);
  double const zoomLevels = GetZoomLevels(start, zoom);
  double const duration = GetMoveTime(1.0, zoomLevels);
  auto const time = AddEvent<df::SetCenterEvent>(destination, zoom, true, false);

  // The pan eases out: more than a half of the way on the screen in a third of the time.
  auto const & moving = Process(At(time, duration * 0.3));
  double const offset = moving.GtoP(destination).Length(moving.PixelRect().Center());
  TEST_LESS(offset, kViewportSide * 0.5, ());
  double const zoomed = std::log2(start.GetScale() / moving.GetScale());
  TEST(zoomed > 0.0 && zoomed < zoomLevels, (zoomed));
  auto const & settled = Process(At(time, duration + 0.001));
  TEST(!m_animations.IsCameraMoving(), ());
  TEST(settled.GetOrg().EqualDxDy(destination, 1e-9), ());
  TEST_ALMOST_EQUAL_ABS(settled.GetScale(), df::GetScreenScale(zoom), 1e-12, ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, DistantCenterFliesAtTheFlightZoom)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const destination = start.PtoG(start.PixelRect().Center() + m2::PointD(8000.0, 0.0));
  // The map zooms out to show the distance as kFlyViewports lengths of the shorter viewport side and stays at this
  // scale until kFlyZoomStart of the flight.
  double const flightScale = GetFlightScale(start, 8000.0);
  double const duration = GetFlyTime(std::log2(flightScale / start.GetScale()));
  auto const time = AddEvent<df::SetCenterEvent>(destination, df::kDoNotChangeZoom, true, false);

  double previousOffset = 8000.0;
  for (double t = 0.001; t < duration; t += 0.05)
  {
    auto const & screen = Process(At(time, t));
    if (t >= df::kFlyZoomOutTimeSec && t < duration * df::kFlyZoomStart)
      TEST_ALMOST_EQUAL_ABS(screen.GetScale(), flightScale, 1e-12, (t));
    TEST_LESS_OR_EQUAL(screen.GetScale(), flightScale * (1.0 + 1e-12), (t));
    TEST_GREATER_OR_EQUAL(screen.GetScale(), start.GetScale(), (t));
    double const offset = (destination.x - screen.GetOrg().x) / screen.GetScale();
    TEST_LESS(offset, previousOffset, (t));
    previousOffset = offset;
  }

  auto const & settled = Process(At(time, duration + 0.001));
  TEST(settled.GetOrg().EqualDxDy(destination, 1e-9), ());
  TEST_EQUAL(settled.GetScale(), start.GetScale(), ());
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, DistantCenterFliesAndZoomsInTogether)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const destination = start.PtoG(start.PixelRect().Center() + m2::PointD(8000.0, 0.0));
  int const zoom = static_cast<int>(df::GetZoomLevel(start.GetScale())) + 6;
  double const flightScale = GetFlightScale(start, 8000.0);
  double const endScale = df::GetScreenScale(zoom);
  double const duration = GetFlyTime(std::log2(flightScale / endScale));
  auto const time = AddEvent<df::SetCenterEvent>(destination, zoom, true, false);

  // On arrival, the map zooms in while the destination keeps coming closer.
  double previousScale = flightScale;
  double previousOffset = df::kFlyViewports * kViewportSide;
  for (double t = duration * df::kFlyZoomStart + 0.05; t < duration; t += 0.05)
  {
    auto const & screen = Process(At(time, t));
    TEST(m_animations.IsCameraMoving(), (t));
    TEST_LESS(screen.GetScale(), previousScale, (t));
    TEST_GREATER(screen.GetScale(), endScale, (t));
    double const offset = (destination.x - screen.GetOrg().x) / screen.GetScale();
    TEST_LESS(offset, previousOffset, (t));
    previousScale = screen.GetScale();
    previousOffset = offset;
  }

  auto const & settled = Process(At(time, duration + 0.001));
  TEST(settled.GetOrg().EqualDxDy(destination, 1e-9), ());
  TEST_EQUAL(settled.GetScale(), endScale, ());
  TEST(!m_animations.IsCameraMoving(), ());
}

namespace
{
// Checks that a flight to destination at zoom continues after a change before the arrival zoom and lands at the
// place given by the change, at the scale endScale, on the original deadline.
template <typename Change>
void CheckFlightKeepsGoing(CameraAnimationFixture & fixture, Change && change, double scaleFactor)
{
  ScreenBase const start = fixture.m_stream.GetCurrentScreen();
  auto const destination = start.PtoG(start.PixelRect().Center() + m2::PointD(8000.0, 0.0));
  int const zoom = static_cast<int>(df::GetZoomLevel(start.GetScale())) + 6;
  double const flightScale = GetFlightScale(start, 8000.0);
  double const duration = GetFlyTime(std::log2(flightScale / df::GetScreenScale(zoom)));
  double const zoomStart = duration * df::kFlyZoomStart;
  auto const time = fixture.AddEvent<df::SetCenterEvent>(destination, zoom, true, true /* trackVisibleViewport */);
  ScreenBase const before = fixture.Process(CameraAnimationFixture::At(time, zoomStart * 0.5));

  change(destination, df::GetScreenScale(zoom) * scaleFactor);
  auto const & after = fixture.Process(CameraAnimationFixture::At(time, zoomStart * 0.5));
  TEST(after.GetOrg().EqualDxDy(before.GetOrg(), 1e-9), (after.GetOrg(), before.GetOrg()));
  TEST_ALMOST_EQUAL_ABS(after.GetScale(), before.GetScale(), 1e-12, ());

  TEST_ALMOST_EQUAL_ABS(fixture.Process(CameraAnimationFixture::At(time, zoomStart * 0.9)).GetScale(), flightScale,
                        1e-12, ());
  double previousScale = flightScale;
  for (double t = zoomStart + 0.05; t < duration; t += 0.05)
  {
    double const scale = fixture.Process(CameraAnimationFixture::At(time, t)).GetScale();
    TEST_LESS(scale, previousScale, (t));
    previousScale = scale;
  }
  auto const & settled = fixture.Process(CameraAnimationFixture::At(time, duration + 0.001));
  TEST(!fixture.m_animations.IsCameraMoving(), ());
  TEST_ALMOST_EQUAL_ABS(settled.GetScale(), df::GetScreenScale(zoom) * scaleFactor, 1e-12, ());
}
}  // namespace

UNIT_CLASS_TEST(CameraAnimationFixture, PlacePageDuringAFlightKeepsFlying)
{
  m2::RectD const viewport(0.0, 0.0, 800.0, 420.0);
  m2::PointD destination;
  CheckFlightKeepsGoing(*this, [&](m2::PointD const & point, double)
  {
    destination = point;
    AddEvent<df::SetVisibleViewportEvent>(viewport);
  }, 1.0);
  TEST(m_stream.GetCurrentScreen().GtoP(destination).EqualDxDy(viewport.Center(), 1e-6), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, SelectionOutlineDuringAFlightKeepsFlying)
{
  m2::PointD destination;
  CheckFlightKeepsGoing(*this, [&](m2::PointD const & point, double scale)
  {
    destination = point;
    m2::RectD rect(point, point);
    rect.Inflate(400.0 * scale, 300.0 * scale);
    AddEvent<df::SetRectEvent>(rect, false /* rotate */, true /* isAnim */, false /* useVisibleViewport */);
  }, 0.5);
  TEST(m_stream.GetCurrentScreen().GetOrg().EqualDxDy(destination, 1e-9), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, DeepZoomWithAShortMoveFlies)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  // The destination is a little farther than the start scale shows, and the end scale is much smaller.
  double const pixels = (df::kFlyViewports + 1.5) * kViewportSide;
  auto const destination = start.PtoG(start.PixelRect().Center() + m2::PointD(pixels, 0.0));
  int const zoom = static_cast<int>(df::GetZoomLevel(start.GetScale())) + 9;
  double const duration = GetFlyTime(std::log2(GetFlightScale(start, pixels) / df::GetScreenScale(zoom)));
  auto const time = AddEvent<df::SetCenterEvent>(destination, zoom, true, false);
  auto const & flying = Process(At(time, (df::kFlyZoomOutTimeSec + duration * df::kFlyZoomStart) / 2.0));
  TEST_ALMOST_EQUAL_ABS(flying.GetScale(), GetFlightScale(start, pixels), 1e-12, ());
  TEST_GREATER(flying.GetScale(), start.GetScale(), ());
  auto const & settled = Process(At(time, duration + 0.001));
  TEST(settled.GetOrg().EqualDxDy(destination, 1e-9), ());
  TEST_EQUAL(settled.GetScale(), df::GetScreenScale(zoom), ());
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, FollowFliesToADistantPosition)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const anchor = start.PixelRect().Center();
  // A little farther than kFlyViewports, where a linear follow would take less than kMaxAnimationTimeSec.
  double const pixels = (df::kFlyViewports + 2.0) * kViewportSide;
  auto const position = start.PtoG(anchor + m2::PointD(pixels, 0.0));
  int const zoom = GetZoom(start, 1);
  auto const time = AddEvent<df::FollowAndRotateEvent>(position, anchor, 0.3, zoom);

  // After the zoom-out, the map shows the distance as kFlyViewports.
  double const duration = GetFlyTime(std::log2(GetFlightScale(start, pixels) / df::GetScreenScale(zoom)));
  auto const & flying = Process(At(time, (df::kFlyZoomOutTimeSec + duration * df::kFlyZoomStart) / 2.0));
  TEST_ALMOST_EQUAL_ABS(flying.GetScale(), GetFlightScale(start, pixels), 1e-12, ());
  TEST_GREATER(flying.GetScale(), start.GetScale(), ());

  auto const & settled = Process(At(time, duration + 0.001));
  TEST(!m_animations.IsCameraMoving(), ());
  TEST(settled.GtoP(position).EqualDxDy(anchor, 1e-6), (settled.GtoP(position), anchor));
  TEST_EQUAL(settled.GetScale(), df::GetScreenScale(zoom), ());
  TEST_ALMOST_EQUAL_ABS(settled.GetAngle(), -0.3, 1e-10, ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, FlightStartsFromTheDisplayedMap)
{
  // A quarter of the world away at a street zoom.
  Process(AddEvent<df::SetCenterEvent>(m2::PointD::Zero(), 17, false, false));
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const time = AddEvent<df::SetCenterEvent>(m2::PointD(90.0, 0.0), 17, true, false);

  // The first frame still shows the start of the flight.
  auto const & first = Process(At(time, 0.016));
  TEST(m_animations.IsCameraMoving(), ());
  TEST_LESS(first.GtoP(start.GetOrg()).Length(first.PixelRect().Center()), kViewportSide / 2.0, ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, FlightTurnsTheShortestWay)
{
  // The heading 5.5 gives the screen angle -5.5: a quarter turn from the start angle 5.5 by the shortest way.
  Process(AddEvent<df::RotateEvent>(5.5, false));
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const anchor = start.PixelRect().Center();
  auto const position = start.PtoG(anchor + m2::PointD(8000.0, 0.0));
  auto const time = AddEvent<df::FollowAndRotateEvent>(position, anchor, 5.5, df::kDoNotChangeZoom);
  double const turn = ang::GetShortestDistance(5.5, -5.5);
  for (double t = 0.05; t < df::kMinFlyTimeSec; t += 0.05)
  {
    double const turned = Process(At(time, t)).GetAngle() - 5.5;
    TEST(turned > 0.0 && turned < turn, (t, turned, turn));
  }
}

UNIT_CLASS_TEST(CameraAnimationFixture, ZoomOutNeverMovesAwayFromTheDestination)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const destination = start.PtoG(start.PixelRect().Center() + m2::PointD(kViewportSide, 0.0));
  double const distance = start.GetOrg().Length(destination);
  int const zoom = GetZoom(start, -3);
  double const duration = GetMoveTime(1.0, GetZoomLevels(start, zoom));
  auto const time = AddEvent<df::SetCenterEvent>(destination, zoom, true, false);
  for (double t = 0.0; t < duration; t += 0.03)
  {
    auto const & screen = Process(At(time, t));
    TEST_LESS_OR_EQUAL(screen.GetOrg().Length(destination), distance * (1.0 + 1e-9), (t));
  }
  Process(At(time, duration + 0.001));
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, ZoomOutThatShowsTheDistanceMovesWithoutFlying)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  // Twenty lengths of the shorter viewport side are less than three at the end scale.
  auto const destination = start.PtoG(start.PixelRect().Center() + m2::PointD(20.0 * kViewportSide, 0.0));
  double const distance = start.GetOrg().Length(destination);
  int const zoom = GetZoom(start, -3);
  double const duration = GetMoveTime(20.0, GetZoomLevels(start, zoom));
  auto const time = AddEvent<df::SetCenterEvent>(destination, zoom, true, false);
  for (double t = 0.0; t < duration; t += 0.05)
  {
    auto const & screen = Process(At(time, t));
    TEST_LESS_OR_EQUAL(screen.GetScale(), df::GetScreenScale(zoom) * (1.0 + 1e-9), (t));
    TEST_LESS_OR_EQUAL(screen.GetOrg().Length(destination), distance * (1.0 + 1e-9), (t));
  }
  auto const & settled = Process(At(time, duration + 0.001));
  TEST(!m_animations.IsCameraMoving(), ());
  TEST(settled.GetOrg().EqualDxDy(destination, 1e-9), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, DeepZoomTakesTheLongestMoveTime)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  // Six zoom levels would take longer.
  int const zoom = GetZoom(start, 6);
  double const endScale = df::GetScreenScale(zoom);
  double const duration = df::kMaxMoveTimeSec;
  TEST_EQUAL(GetMoveTime(0.0, GetZoomLevels(start, zoom)), duration, ());
  auto const time = AddEvent<df::SetCenterEvent>(start.GetOrg(), zoom, true, false);
  auto const & moving = Process(At(time, duration * 0.5));
  TEST(m_animations.IsCameraMoving(), ());
  // The scale eases out.
  TEST_LESS(moving.GetScale(), (start.GetScale() + endScale) * 0.5, ());
  TEST_GREATER(moving.GetScale(), endScale, ());
  TEST_ALMOST_EQUAL_ABS(Process(At(time, duration + 0.001)).GetScale(), endScale, 1e-12, ());
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, FollowZoomAnimatesWithinTheTimeLimit)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const anchor = start.PixelRect().Center();
  int const zoom = static_cast<int>(df::GetZoomLevel(start.GetScale())) + 6;
  auto const time = AddEvent<df::FollowAndRotateEvent>(start.GetOrg(), anchor, 0.0, zoom);
  auto const & moving = Process(At(time, df::kMaxAnimationTimeSec * 0.5));
  TEST(m_animations.IsCameraMoving(), ());
  TEST_GREATER(moving.GetScale(), df::GetScreenScale(zoom), ());
  TEST_ALMOST_EQUAL_ABS(Process(At(time, df::kMaxAnimationTimeSec + 0.001)).GetScale(), df::GetScreenScale(zoom), 1e-12,
                        ());
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, QuarterTurnTakesAHalfOfTheHalfTurnTime)
{
  double const duration = std::min(df::kHalfTurnTimeSec / 2.0, df::kMaxAnimationTimeSec);
  auto const time = AddEvent<df::RotateEvent>(math::pi2, true);
  TEST_ALMOST_EQUAL_ABS(Process(At(time, duration * 0.5)).GetAngle(), math::pi4, 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(Process(At(time, duration + 0.001)).GetAngle(), math::pi2, 1e-9, ());
  TEST(!m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, RotationKeepsTheVisibleViewportCenter)
{
  // A place page on the right.
  m2::RectD const viewport(0.0, 0.0, 500.0, kViewportSide);
  Process(AddEvent<df::SetVisibleViewportEvent>(viewport));
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const point = start.PtoG(start.P3dtoP(viewport.Center()));

  auto const time = AddEvent<df::RotateEvent>(math::pi, true);
  for (double t = 0.05; t < df::kHalfTurnTimeSec; t += 0.05)
  {
    auto const & screen = Process(At(time, t));
    TEST(screen.GtoP(point).EqualDxDy(viewport.Center(), 1e-6), (t, screen.GtoP(point)));
  }
  TEST_ALMOST_EQUAL_ABS(ang::AngleIn2PI(Process(At(time, df::kHalfTurnTimeSec + 0.001)).GetAngle()), math::pi, 1e-9,
                        ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, HeadingUpdateEndsTheZoomOnTime)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const center = start.PixelRect().Center();
  auto const zoomTime = AddEvent<df::ScaleEvent>(2.0, center, true);
  // The heading update turns for longer than the zoom takes and keeps the zoom.
  AddEvent<df::FollowAndRotateEvent>(start.GetOrg(), center, math::pi2, df::kDoNotChangeZoom);
  TEST_GREATER(df::kHalfTurnTimeSec / 2.0, GetZoomTime(2.0), ());

  // One more heading update in the middle of the zoom.
  Process(At(zoomTime, GetZoomTime(2.0) / 2.0));
  AddEvent<df::FollowAndRotateEvent>(start.GetOrg(), center, math::pi2, df::kDoNotChangeZoom);

  auto const & zoomed = Process(At(zoomTime, GetZoomTime(2.0) + 0.001));
  TEST_ALMOST_EQUAL_ABS(zoomed.GetScale(), start.GetScale() / 2.0, 1e-12, ());
  TEST(m_animations.IsCameraMoving(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, HeadingUpdateTurnsWithTheInheritedZoom)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const center = start.PixelRect().Center();
  // Quick steps zoom in by 4 levels in the time of the last one.
  df::AnimationClock::time_point zoomTime;
  for (int i = 0; i < 4; ++i)
    zoomTime = AddEvent<df::ScaleEvent>(2.0, center, true);
  // A small turn takes the rest of the zoom, not the time of the whole scale ratio.
  double const azimuth = 0.3;
  TEST_LESS(df::kHalfTurnTimeSec * azimuth / math::pi, GetZoomTime(2.0), ());
  auto const time = AddEvent<df::FollowAndRotateEvent>(start.GetOrg(), center, azimuth, df::kDoNotChangeZoom);
  auto const deadline = At(zoomTime, GetZoomTime(2.0));
  TEST_ALMOST_EQUAL_ABS(Process(time + (deadline - time) / 2).GetAngle(), -azimuth / 2.0, 1e-9, ());

  auto const & settled = Process(At(time, GetZoomTime(2.0) + 0.001));
  TEST_ALMOST_EQUAL_ABS(settled.GetScale(), start.GetScale() / 16.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(settled.GetAngle(), -azimuth, 1e-9, ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, RecenterEndsTheZoomOnTime)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const center = start.PixelRect().Center();
  auto const zoomTime = AddEvent<df::ScaleEvent>(2.0, center, true);
  // A recenter without the arrow keeps the zoom and pans for longer than the zoom takes.
  Process(At(zoomTime, GetZoomTime(2.0) / 2.0));
  auto const destination = start.PtoG(center + m2::PointD(3.0 * kViewportSide, 0.0));
  AddEvent<df::SetCenterEvent>(destination, df::kDoNotChangeZoom, true, false);
  TEST_GREATER(GetMoveTime(3.0, 0.0 /* zoomLevels */), GetZoomTime(2.0), ());

  auto const & zoomed = Process(At(zoomTime, GetZoomTime(2.0) + 0.001));
  TEST_ALMOST_EQUAL_ABS(zoomed.GetScale(), start.GetScale() / 2.0, 1e-12, ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, RotateEventUsesTheSameDirectionInBothProjections)
{
  for (bool perspective : {false, true})
  {
    AddEvent<df::SetCenterEvent>(m2::PointD::Zero(), 17, false, false);
    auto const mode = AddEvent<df::SetAutoPerspectiveEvent>(perspective);
    TEST_EQUAL(Process(mode).isPerspective(), perspective, ());

    for (double angle : {0.3, -0.2})
    {
      auto const time = AddEvent<df::RotateEvent>(angle, false);
      TEST_ALMOST_EQUAL_ABS(Process(time).GetAngle(), angle, 1e-9, (perspective));
    }
  }
}

UNIT_CLASS_TEST(CameraAnimationFixture, AutoZoomContinuesAfterTheArrowArrives)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const anchor = start.PixelRect().Center();
  auto const position = start.PtoG(anchor + m2::PointD(30, 35));
  double const endScale = start.GetScale() * 0.8;
  m_animations.HoldArrowPose({start.GetOrg(), 0.0});
  auto const requestedAt =
      AddEvent<df::FollowAndRotateEvent>(position, anchor, 0.4, endScale, df::ArrowPose{position, 0.4});

  // The camera keeps the arrow at the anchor while the position comes to it.
  double const arrival = std::max(df::kShortMoveTimeSec, df::kHalfTurnTimeSec * 0.4 / math::pi);
  auto const & moving = Process(At(requestedAt, arrival / 2.0));
  auto const movingArrow = m_animations.GetArrowPose();
  TEST(movingArrow.has_value(), ());
  TEST(moving.GtoP(movingArrow->m_position).EqualDxDy(anchor, 1e-6), (moving.GtoP(movingArrow->m_position), anchor));
  TEST(!movingArrow->m_position.EqualDxDy(position, 1e-9), ());

  // The position reaches the anchor with the arrow when the short move and the turn end.
  auto const & arrived = Process(At(requestedAt, arrival + 0.001));
  TEST(arrived.GtoP(position).EqualDxDy(anchor, 1e-6), (arrived.GtoP(position), anchor));
  TEST_ALMOST_EQUAL_ABS(arrived.GetAngle(), -0.4, 1e-10, ());
  auto const arrowPose = m_animations.GetArrowPose();
  TEST(arrowPose.has_value(), ());
  TEST(arrowPose->m_position.EqualDxDy(position, 1e-9), (arrowPose->m_position, position));
  TEST(m_animations.IsCameraMoving(), ());
  TEST_GREATER(arrived.GetScale(), endScale, ());

  auto const & settled = Process(At(requestedAt, df::kAutoZoomTimeSecPerScaleRatio * 1.25 + 0.001));
  TEST(!m_animations.IsCameraMoving(), ());
  TEST_ALMOST_EQUAL_ABS(settled.GetScale(), endScale, 1e-10, ());
  TEST(settled.GtoP(position).EqualDxDy(anchor, 1e-6), (settled.GtoP(position), anchor));
}

UNIT_CLASS_TEST(CameraAnimationFixture, ArrowStaysAtTheAnchorThroughATurn)
{
  // A position 100 px ahead after a right turn.
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const anchor = start.PixelRect().Center();
  auto const position = start.PtoG(anchor + m2::PointD(0.0, -100.0));
  m_animations.HoldArrowPose({start.GetOrg(), 0.0});
  auto const time = AddEvent<df::FollowAndRotateEvent>(position, anchor, math::pi2, df::kDoNotChangeZoom,
                                                       df::ArrowPose{position, math::pi2});
  for (double t = 0.02; t < df::kHalfTurnTimeSec / 2.0; t += 0.04)
  {
    auto const & screen = Process(At(time, t));
    auto const arrow = m_animations.GetArrowPose();
    TEST(arrow.has_value(), (t));
    TEST(screen.GtoP(arrow->m_position).EqualDxDy(anchor, 1e-6), (t, screen.GtoP(arrow->m_position)));
    // The arrow turns with the map.
    TEST_ALMOST_EQUAL_ABS(ang::AngleIn2PI(arrow->m_azimuth + screen.GetAngle()), 0.0, 1e-9, (t));
  }
}

UNIT_CLASS_TEST(CameraAnimationFixture, QueuedArrowTargetStartsAtThePreviousEndpoint)
{
  auto const origin = m_stream.GetCurrentScreen().GetOrg();
  df::ArrowPose const previousTarget{origin + m2::PointD(0.2, 0.0), 0.3};
  auto const previousTime = df::AnimationClock::now() - 300ms;
  m_animations.HoldArrowPose({origin, 0.0});
  m_animations.AnimateArrowTo(previousTarget, previousTime, 0.2, 0.2);
  Process(previousTime + 50ms);
  auto const moving = m_animations.GetArrowPose();
  TEST(moving.has_value(), ());
  m_animations.HoldArrowPose(*moving);
  Process(previousTime + 200ms);
  Process(previousTime + 205ms);

  df::ArrowPose const nextTarget{origin + m2::PointD(0.4, 0.0), 0.6};
  auto const time = AddEvent<df::SetCenterEvent>(nextTarget.m_position, df::kDoNotChangeZoom, true, false, nextTarget);
  Process(time);
  auto const start = m_animations.GetArrowPose();
  TEST(start.has_value(), ());
  TEST_EQUAL(start->m_position, previousTarget.m_position, ());
  TEST_EQUAL(start->m_azimuth, previousTarget.m_azimuth, ());
  Process(At(time, df::kShortMoveTimeSec + 0.001));
  auto const settled = m_animations.GetArrowPose();
  TEST(settled.has_value(), ());
  TEST_EQUAL(settled->m_position, nextTarget.m_position, ());
  TEST_EQUAL(settled->m_azimuth, nextTarget.m_azimuth, ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, PositionUpdateKeepsTheArrowAtTheCenter)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  m_animations.HoldArrowPose({start.GetOrg(), 0.0});
  // Two lengths of the shorter viewport side.
  auto const position = start.PtoG(start.PixelRect().Center() + m2::PointD(2.0 * kViewportSide, 0.0));
  auto const time =
      AddEvent<df::SetCenterEvent>(position, df::kDoNotChangeZoom, true, false, df::ArrowPose{position, 0.0});

  auto const & moving = Process(At(time, GetMoveTime(2.0, 0.0 /* zoomLevels */) * 0.35));
  TEST(m_animations.IsCameraMoving(), ());
  auto const arrow = m_animations.GetArrowPose();
  TEST(arrow.has_value(), ());
  TEST(!arrow->m_position.EqualDxDy(position, 1e-9), ());
  TEST(moving.GtoP(arrow->m_position).EqualDxDy(moving.PixelRect().Center(), 1e-6), (moving.GtoP(arrow->m_position)));
}

UNIT_CLASS_TEST(CameraAnimationFixture, LateStepStartsANewMove)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  ScreenBase first = start;
  first.Move(80.0, 0.0);
  ScreenBase second = first;
  second.Move(80.0, 0.0);
  auto const time = df::AnimationClock::now();
  auto const animation = df::GetScreenAnimation(df::MapAnimation::Type::Pan, start, first, time);
  TEST(animation.has_value(), ());

  // A step before the first frame joins the running move.
  auto early = *animation;
  TEST(early.Retarget(second, time), ());
  // In the middle of the move, the rest of it is too short for one more step.
  auto late = *animation;
  auto const middle = At(time, df::kShortMoveTimeSec / 2.0);
  late.Advance(middle);
  TEST(!late.Retarget(second, middle), ());
  // Neither is the rest of the time after a stalled frame.
  auto stalled = *animation;
  TEST(!stalled.Retarget(second, middle), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, LatePositionUpdateKeepsTheZoomOfAFlight)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  ScreenBase end = start;
  end.SetFromParams(start.PtoG(start.PixelRect().Center() + m2::PointD(20.0 * kViewportSide, 0.0)), 0.0,
                    start.GetScale() / 64.0);
  ScreenBase updated = end;
  updated.Move(20.0, 0.0);
  auto const time = df::AnimationClock::now();
  auto const flight = df::GetScreenAnimation(df::MapAnimation::Type::Camera, start, end, time);
  TEST(flight.has_value(), ());

  // Less than kShortMoveTimeSec before the end, the flight is still zooming.
  auto const late = At(time, flight->GetRemainingTime(time) - df::kShortMoveTimeSec / 2.0);
  auto expected = *flight;
  auto retargeted = *flight;
  retargeted.Advance(late);
  TEST(retargeted.Retarget(updated, late), ());
  ScreenBase screen = start;
  expected.Advance(late);
  expected.Apply(screen);
  TEST_GREATER(screen.GetScale(), end.GetScale() * 1.5, ());
  for (double t = 0.0; t < df::kShortMoveTimeSec / 2.0; t += 0.01)
  {
    ScreenBase reference = start;
    expected.Advance(At(late, t));
    expected.Apply(reference);
    retargeted.Advance(At(late, t));
    retargeted.Apply(screen);
    TEST_ALMOST_EQUAL_ABS(screen.GetScale() / reference.GetScale(), 1.0, 1e-6, (t));
  }
  retargeted.ApplyTarget(screen);
  TEST(screen.GtoP(updated.GetOrg()).EqualDxDy(screen.PixelRect().Center(), 1e-6), ());

  // Right before the end, the zoom has almost ended, and the change would be a jump.
  auto const last = At(time, flight->GetRemainingTime(time) - df::kMinRetargetTimeSec / 2.0);
  auto tooLate = *flight;
  tooLate.Advance(last);
  TEST(!tooLate.Retarget(updated, last), ());

  // The rest is too short for a change by a whole viewport side.
  updated.Move(kViewportSide, 0.0);
  auto tooFar = *flight;
  tooFar.Advance(late);
  TEST(!tooFar.Retarget(updated, late), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, FrequentPositionUpdatesKeepTheZoom)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  // A nearby move and a flight, both with a deep zoom-in.
  for (double const viewports : {2.0, 20.0})
  {
    ScreenBase end = start;
    end.SetFromParams(start.PtoG(start.PixelRect().Center() + m2::PointD(viewports * kViewportSide, 0.0)), 0.0,
                      start.GetScale() / 128.0);
    auto const time = df::AnimationClock::now();
    auto reference = df::GetScreenAnimation(df::MapAnimation::Type::Camera, start, end, time);
    TEST(reference.has_value(), (viewports));
    double const duration = reference->GetRemainingTime(time);

    // Android requests the location every 100 ms in the follow mode. The last update comes 50 ms before the end.
    auto animation = *reference;
    ScreenBase target = end;
    ScreenBase screen = start;
    double shift = 10.0;
    for (double t = duration - 0.05 - 0.1 * std::floor((duration - 0.05) / 0.1); t < duration; t += 0.1)
    {
      auto const now = At(time, t);
      animation.Advance(now);
      ScreenBase before = start;
      animation.Apply(before);

      target.Move(shift, 0.0);
      shift = -shift;
      TEST(animation.Retarget(target, now), (viewports, t));

      // The map doesn't jump, and the zoom goes on as without the updates.
      animation.Apply(screen);
      TEST(screen.GtoP(before.GetOrg()).EqualDxDy(screen.PixelRect().Center(), 1e-3), (viewports, t));
      ScreenBase expected = start;
      reference->Advance(now);
      reference->Apply(expected);
      TEST_ALMOST_EQUAL_ABS(screen.GetScale() / expected.GetScale(), 1.0, 1e-6, (viewports, t));
    }
    animation.ApplyTarget(screen);
    TEST(screen.GetOrg().EqualDxDy(target.GetOrg(), 1e-9), (viewports));
    TEST_ALMOST_EQUAL_ABS(screen.GetScale() / target.GetScale(), 1.0, 1e-12, (viewports));
  }
}

UNIT_CLASS_TEST(CameraAnimationFixture, LatePositionUpdateLandsWithTheArrow)
{
  ScreenBase const start = m_stream.GetCurrentScreen();
  auto const center = start.PixelRect().Center();
  ScreenBase end = start;
  end.SetFromParams(start.PtoG(center + m2::PointD(20.0 * kViewportSide, 0.0)), 0.0, start.GetScale() / 64.0);
  auto const position = end.PtoG(center + m2::PointD(40.0, 0.0));
  m_animations.HoldArrowPose({end.GetOrg(), 0.0});

  // The position update comes 50 ms before the end of the flight.
  auto const time =
      AddEvent<df::SetCenterEvent>(position, df::kDoNotChangeZoom, true, false, df::ArrowPose{position, 0.0});
  double const duration =
      df::GetScreenAnimation(df::MapAnimation::Type::Camera, start, end, time)->GetRemainingTime(time);
  auto flight = df::GetScreenAnimation(df::MapAnimation::Type::Camera, start, end, At(time, 0.05 - duration));
  flight->Advance(time);
  m_animations.StartMapAnimation(std::move(*flight));

  auto const & landed = Process(At(time, 0.051));
  TEST_ALMOST_EQUAL_ABS(landed.GetScale() / end.GetScale(), 1.0, 1e-9, ());
  auto const arrow = m_animations.GetArrowPose();
  TEST(arrow.has_value(), ());
  TEST(landed.GtoP(arrow->m_position).EqualDxDy(center, 1e-3), (landed.GtoP(arrow->m_position)));
}

UNIT_CLASS_TEST(CameraAnimationFixture, FlingNeedsAMovingFinger)
{
  df::KineticScroller scroller;
  ScreenBase screen = m_stream.GetCurrentScreen();
  auto const start = df::AnimationClock::now();
  scroller.Init(screen, start);
  // A fast drag, then the finger stays still before the release. The average speed is still above the fling one.
  screen.SetOrg(screen.GetOrg() + m2::PointD(300.0 * screen.GetScale(), 0));
  scroller.Update(screen, start + 20ms);
  TEST_GREATER(300.0 / 0.32, df::kInstantVelocityThreshold, ());
  TEST(!scroller.CreateKineticAnimation(screen, start + 320ms).has_value(), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, FlingGlidesWithADecayingSpeed)
{
  df::KineticScroller scroller;
  ScreenBase screen = m_stream.GetCurrentScreen();
  auto const start = df::AnimationClock::now();
  scroller.Init(screen, start);
  double const scale = screen.GetScale();
  screen.SetOrg(screen.GetOrg() + m2::PointD(10.0 * scale, 0));
  auto const release = start + 20ms;
  scroller.Update(screen, release);
  auto fling = scroller.CreateKineticAnimation(screen, release);
  TEST(fling.has_value(), ());

  // The release speed of 500 px/s carries the map kKineticAcceleration of it, and the speed decays exponentially.
  double const fullDistance = 500.0 * df::kKineticAcceleration;
  ScreenBase sample = screen;
  fling->Advance(release + 1ms);
  fling->Apply(sample);
  double const initialSpeed = sample.GetOrg().Length(screen.GetOrg()) / scale / 0.001;
  double const expectedSpeed =
      fullDistance * df::kKineticFadeoff / df::kKineticDuration / (1.0 - std::exp(-df::kKineticFadeoff));
  TEST_ALMOST_EQUAL_ABS(initialSpeed, expectedSpeed, expectedSpeed * 0.01, ());

  fling->Advance(At(release, df::kKineticDuration - 0.001));
  TEST(!fling->IsFinished(), ());
  fling->Advance(At(release, df::kKineticDuration + 0.001));
  TEST(fling->IsFinished(), ());
  fling->Apply(sample);
  double const distance = sample.GetOrg().Length(screen.GetOrg()) / scale;
  TEST_ALMOST_EQUAL_ABS(distance, fullDistance, 1e-6, ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, FlingStopsAtThePole)
{
  // The top of the screen is 75 px from the north pole.
  auto const & world = df::GetWorldRect();
  ScreenBase screen = m_stream.GetCurrentScreen();
  double const scale = screen.GetScale();
  screen.SetOrg({0.0, world.maxY() - (screen.PixelRect().SizeY() / 2.0 + 75.0) * scale});
  double const room = world.maxY() - screen.ClipRect().maxY();
  TEST_GREATER(room, 0.0, ());

  // A fast diagonal swipe to the north-east.
  df::KineticScroller scroller;
  auto const start = df::AnimationClock::now();
  scroller.Init(screen, start);
  ScreenBase released = screen;
  released.SetOrg(screen.GetOrg() + m2::PointD(30.0, 30.0) * scale);
  auto const release = start + 10ms;
  scroller.Update(released, release);
  auto fling = scroller.CreateKineticAnimation(released, release);
  TEST(fling.has_value(), ());

  fling->Advance(At(release, df::kKineticDuration + 0.001));
  ScreenBase settled = released;
  fling->Apply(settled);
  TEST_LESS_OR_EQUAL(settled.ClipRect().maxY(), world.maxY(), ());
  TEST_GREATER(settled.GetOrg().y, released.GetOrg().y, ());
  // The horizontal travel isn't cut by the pole.
  TEST_GREATER(settled.GetOrg().x - released.GetOrg().x, 2.0 * (settled.GetOrg().y - released.GetOrg().y), ());
}

UNIT_CLASS_TEST(CameraAnimationFixture, FreshSwipeImmediatelyAfterPinchCanFling)
{
  auto const pinch = [&](df::TouchEvent::ETouchType type, float secondX)
  {
    auto event = make_unique_dp<df::TouchEvent>();
    event->SetTouchType(type);
    event->SetFirstTouch({m2::PointF(200, 300), 1});
    event->SetSecondTouch({m2::PointF(secondX, 300), 2});
    if (type != df::TouchEvent::TOUCH_MOVE)
      event->SetFirstMaskedPointer(1);  // Only the second finger is added or lifted.
    m_stream.AddEvent(std::move(event));
  };

  for (bool const freshSwipe : {false, true})
  {
    double const initialScale = m_stream.GetCurrentScreen().GetScale();
    Finger(df::TouchEvent::TOUCH_DOWN, 200, 300);
    pinch(df::TouchEvent::TOUCH_DOWN, 500);
    pinch(df::TouchEvent::TOUCH_MOVE, 540);
    pinch(df::TouchEvent::TOUCH_MOVE, 600);
    pinch(df::TouchEvent::TOUCH_UP, 600);
    ScreenBase const zoomed = Process(df::AnimationClock::now());
    TEST_LESS(zoomed.GetScale(), initialScale, ());

    // The finger left from the pinch doesn't fling, a new one does.
    if (freshSwipe)
    {
      Finger(df::TouchEvent::TOUCH_UP, 200, 300);
      Finger(df::TouchEvent::TOUCH_DOWN, 200, 300);
    }
    for (float x : {240.f, 280.f, 360.f, 440.f})
      Finger(df::TouchEvent::TOUCH_MOVE, x, 300);
    Finger(df::TouchEvent::TOUCH_UP, 440, 300);
    auto const & dragged = Process(df::AnimationClock::now());
    TEST(dragged.GetOrg() != zoomed.GetOrg(), (freshSwipe));
    TEST_EQUAL(m_animations.HasMapAnimation(df::MapAnimation::Type::Fling), freshSwipe, ());
    m_animations.CancelMapAnimation();
  }
}

namespace
{
/// Checks that the corners of the global rect are drawn inside the pixel rect.
void TestRectIsVisible(ScreenBase const & screen, m2::RectD const & rect, m2::RectD const & pixelRect)
{
  double constexpr kEps = 1.0;
  m2::RectD inflated = pixelRect;
  inflated.Inflate(kEps, kEps);
  for (auto const & corner : {rect.LeftBottom(), rect.LeftTop(), rect.RightTop(), rect.RightBottom()})
  {
    m2::PointD const pt = screen.PtoP3d(screen.GtoP(corner));
    TEST(inflated.IsPointInside(pt), (pt, "outside", pixelRect));
  }
}

/// Checks that the rect is not drawn much smaller than it could be: a corner is close to an edge of the pixel rect.
void TestRectFills(ScreenBase const & screen, m2::RectD const & rect, m2::RectD const & pixelRect)
{
  double ratio = 0.0;
  for (auto const & corner : {rect.LeftBottom(), rect.LeftTop(), rect.RightTop(), rect.RightBottom()})
  {
    m2::PointD const offset = screen.PtoP3d(screen.GtoP(corner)) - pixelRect.Center();
    ratio =
        std::max({ratio, std::fabs(offset.x) * 2.0 / pixelRect.SizeX(), std::fabs(offset.y) * 2.0 / pixelRect.SizeY()});
  }
  TEST_GREATER(ratio, 0.99, ());
}

void TestPointIsAt(ScreenBase const & screen, m2::PointD const & g, m2::PointD const & expected)
{
  double constexpr kEps = 1.0;
  m2::PointD const pt = screen.PtoP3d(screen.GtoP(g));
  TEST(pt.EqualDxDy(expected, kEps), (pt, "expected", expected));
}

m2::RectD RectFromLatLon(double minLat, double minLon, double maxLat, double maxLon)
{
  return m2::RectD(mercator::FromLatLon(minLat, minLon), mercator::FromLatLon(maxLat, maxLon));
}
}  // namespace

// Shows rects in the visible viewport of the host as the renderer does, frame by frame.
class ShowRectFixture : public CameraAnimationFixture
{
public:
  ScreenBase const & GetScreen() const { return m_stream.GetCurrentScreen(); }

  void ProcessNow() { Process(df::AnimationClock::now()); }

  void SetRect(m2::RectD const & rect)
  {
    AddEvent<df::SetRectEvent>(rect, false /* rotate */, false /* isAnim */, false /* useVisibleViewport */);
  }

  void SetAnyRect(m2::AnyRectD const & rect)
  {
    AddEvent<df::SetAnyRectEvent>(rect, false /* isAnim */, false /* fitInViewport */, false /* useVisibleViewport */);
  }

  void ShowRect(m2::RectD const & rect, bool isAnim)
  {
    double constexpr kFrameSec = 1.0 / 60.0;
    auto const time = AddEvent<df::SetRectEvent>(rect, false /* rotate */, isAnim, true /* useVisibleViewport */);
    Process(time);
    TEST_EQUAL(m_animations.IsCameraMoving(), isAnim, ());
    for (double elapsed = kFrameSec; m_animations.HasAnimations(); elapsed += kFrameSec)
    {
      TEST_LESS(elapsed, df::kMaxFlyTimeSec + 1.0, ());
      Process(At(time, elapsed));
    }
  }
};

UNIT_CLASS_TEST(ShowRectFixture, ShowRect_FarAnimatedMoveEndsNorthUp)
{
  // A flight must also turn the map to the target angle, or the rect ends rotated with its corners outside the visible
  // viewport.
  m2::RectD const kVisibleViewport(0.0, 0.0, 1080.0, 1400.0);
  m2::RectD const italy = RectFromLatLon(36.6, 6.6, 47.1, 18.5);
  m2::PointD const sanFrancisco = mercator::FromLatLon(37.7749, -122.4194);

  AddEvent<df::ResizeEvent>(1080, 2160);
  AddEvent<df::SetVisibleViewportEvent>(kVisibleViewport);
  SetAnyRect(m2::AnyRectD(sanFrancisco, ang::AngleD(math::pi / 4), m2::RectD(-0.05, -0.1, 0.05, 0.1)));
  ProcessNow();
  TEST(AlmostEqualAbs(GetScreen().GetAngle(), math::pi / 4, 1e-6), (GetScreen().GetAngle()));

  ShowRect(italy, true /* isAnim */);

  TEST(AlmostEqualAbs(GetScreen().GetAngle(), 0.0, 1e-6), (GetScreen().GetAngle()));
  TestRectIsVisible(GetScreen(), italy, kVisibleViewport);
  TestRectFills(GetScreen(), italy, kVisibleViewport);
  TestPointIsAt(GetScreen(), italy.Center(), kVisibleViewport.Center());
}

UNIT_CLASS_TEST(ShowRectFixture, ShowRect_PointIsCenteredAtMaxZoom)
{
  // A point gets the closest zoom allowed, centered in the visible viewport. The zoom must be limited before the point
  // is centered, or limiting it later moves the point away from the center, and it must come from the point itself, not
  // from a rect widened to that zoom, which a narrow visible viewport can't fit.
  struct Case
  {
    uint32_t m_tileSize;
    m2::RectD m_view;
    m2::RectD m_visibleViewport;
  };
  Case const cases[] = {
      {512, m2::RectD(0.0, 0.0, 1000.0, 1400.0), m2::RectD(0.0, 0.0, 1000.0, 1000.0)},
      {1024, m2::RectD(0.0, 0.0, 1080.0, 2160.0), m2::RectD(810.0, 0.0, 1080.0, 2160.0)},
  };
  SCOPE_GUARD(restoreParams, []() { df::VisualParams::Init(1.0 /* visualScale */, 1024 /* tileSize */); });
  m2::PointD const colosseum = mercator::FromLatLon(41.8902, 12.4922);
  m2::RectD const rect(colosseum, colosseum);

  for (auto const & c : cases)
  {
    df::VisualParams::Init(1.0 /* visualScale */, c.m_tileSize);
    for (bool isAnim : {false, true})
    {
      AddEvent<df::ResizeEvent>(static_cast<uint32_t>(c.m_view.SizeX()), static_cast<uint32_t>(c.m_view.SizeY()));
      AddEvent<df::SetVisibleViewportEvent>(c.m_visibleViewport);
      SetRect(RectFromLatLon(41.0, 12.0, 42.0, 13.0));
      ProcessNow();

      ShowRect(rect, isAnim);

      TEST_EQUAL(df::GetDrawTileScale(GetScreen()), scales::GetUpperStyleScale(), ());
      TestPointIsAt(GetScreen(), colosseum, c.m_visibleViewport.Center());
    }
  }
}

UNIT_CLASS_TEST(ShowRectFixture, ShowRect_FitsInPerspective)
{
  // In perspective the near part of the map is drawn larger and the far part smaller than in the map plane, so the
  // rect fitted in the map plane can be drawn outside the visible viewport, or much smaller than it.
  struct Case
  {
    m2::RectD m_visibleViewport;
    m2::RectD m_rect;
    // A scale at which the rect is known to fit, 0 if none.
    double m_fitScale = 0.0;
  };
  Case const cases[] = {
      // Drawn below the visible viewport.
      {m2::RectD(0.0, 1360.0, 1080.0, 2160.0), RectFromLatLon(41.8864777627, 12.4872, 41.8939220204, 12.4972)},
      // A narrow visible viewport.
      {m2::RectD(0.0, 0.0, 270.0, 2160.0), RectFromLatLon(41.8827553086, 12.4912, 41.8976438239, 12.4932)},
      // Drawn smaller than the whole view.
      {m2::RectD(0.0, 0.0, 1080.0, 2160.0), RectFromLatLon(41.8890833516, 12.4907, 41.8913166289, 12.4937)},
      // A shallow visible viewport, where the scales that fit form two intervals: the closest one must be found.
      {m2::RectD(0.0, 0.0, 1080.0, 560.0), RectFromLatLon(41.88674, 12.4897, 41.89366, 12.4947)},
      // The same, where the closest interval is narrower than 1/70 of a zoom level, and the plane fit fills the height.
      {m2::RectD(0.0, 0.0, 1080.0, 560.0), RectFromLatLon(41.8863075, 12.4897, 41.8940925, 12.4947), 7.33893e-6},
  };

  for (auto const & c : cases)
  {
    for (bool isAnim : {false, true})
    {
      AddEvent<df::ResizeEvent>(1080, 2160);
      AddEvent<df::SetVisibleViewportEvent>(c.m_visibleViewport);
      SetRect(RectFromLatLon(41.885, 12.488, 41.892, 12.495));
      AddEvent<df::SetAutoPerspectiveEvent>(true);
      ProcessNow();
      TEST(GetScreen().isPerspective(), ());

      ShowRect(c.m_rect, isAnim);

      TEST(GetScreen().isPerspective(), ("The test needs a target in perspective"));
      TestRectIsVisible(GetScreen(), c.m_rect, c.m_visibleViewport);
      TestRectFills(GetScreen(), c.m_rect, c.m_visibleViewport);
      if (c.m_fitScale > 0.0)
        TEST_LESS_OR_EQUAL(GetScreen().GetScale(), c.m_fitScale, ());
    }
  }
}

UNIT_CLASS_TEST(ShowRectFixture, ShowRect_FitsFlatBeyondTheZoomsInPerspective)
{
  // A large rect fits where the automatic perspective is off. Its plane fit can put a corner a rounding error outside
  // the viewport, which must not make the search fail.
  m2::RectD const kVisibleViewport(0.0, 0.0, 1080.0, 1400.0);
  m2::RectD const italy = RectFromLatLon(36.6, 6.6, 47.1, 18.5);

  for (bool isAnim : {false, true})
  {
    AddEvent<df::ResizeEvent>(1080, 2160);
    AddEvent<df::SetVisibleViewportEvent>(kVisibleViewport);
    SetRect(RectFromLatLon(41.885, 12.488, 41.892, 12.495));
    AddEvent<df::SetAutoPerspectiveEvent>(true);
    ProcessNow();

    ShowRect(italy, isAnim);

    TEST(!GetScreen().isPerspective(), ());
    TestRectIsVisible(GetScreen(), italy, kVisibleViewport);
    TestRectFills(GetScreen(), italy, kVisibleViewport);
    TestPointIsAt(GetScreen(), italy.Center(), kVisibleViewport.Center());
  }
}

UNIT_CLASS_TEST(ShowRectFixture, ShowRect_FitsInTheDrawnPartOfTheVisibleViewport)
{
  // Only the top 60 px of the visible viewport are inside the view.
  m2::RectD const kVisibleViewport(0.0, 2100.0, 1080.0, 3100.0);
  m2::RectD const kDrawnViewport(0.0, 2100.0, 1080.0, 2160.0);
  m2::RectD const rect = RectFromLatLon(41.889, 12.490, 41.892, 12.494);

  for (bool isPerspective : {false, true})
  {
    for (bool isAnim : {false, true})
    {
      AddEvent<df::ResizeEvent>(1080, 2160);
      AddEvent<df::SetVisibleViewportEvent>(kVisibleViewport);
      SetRect(RectFromLatLon(41.885, 12.488, 41.892, 12.495));
      AddEvent<df::SetAutoPerspectiveEvent>(isPerspective);
      ProcessNow();

      ShowRect(rect, isAnim);

      TestRectIsVisible(GetScreen(), rect, kDrawnViewport);
      TestRectFills(GetScreen(), rect, kDrawnViewport);
    }
  }
}

UNIT_CLASS_TEST(ShowRectFixture, ShowRect_StaysInsideTheWorldNearThePole)
{
  // Centering a rect near the pole in a low visible viewport would move the view beyond the pole, and stopping it there
  // would leave the rect under what covers the rest of the view: the map zooms in until the rect's center can stay at
  // the center of the visible viewport.
  m2::RectD const kVisibleViewport(0.0, 1728.0, 1080.0, 1944.0);
  m2::RectD const rect = RectFromLatLon(84.99, 12.49, 85.01, 12.51);

  for (bool isAnim : {false, true})
  {
    AddEvent<df::ResizeEvent>(1080, 2160);
    AddEvent<df::SetVisibleViewportEvent>(kVisibleViewport);
    SetRect(RectFromLatLon(-41.0, 100.0, -40.0, 101.0));
    ProcessNow();

    ShowRect(rect, isAnim);

    ScreenBase const & screen = GetScreen();
    TEST(df::CheckBorders(screen), (screen.ClipRect()));
    m2::PointD const center(mercator::NearestWrapX(rect.Center().x, screen.GetOrg().x), rect.Center().y);
    TestPointIsAt(screen, center, kVisibleViewport.Center());
  }
}

UNIT_CLASS_TEST(ShowRectFixture, ShowRect_RotationKeepsTheScale)
{
  // Turning a map that fills the world to north up hits the world's borders in the frames in between. The animation
  // must still end at the requested scale, or the rect is cut off.
  m2::RectD const kViewport(0.0, 0.0, 1080.0, 2160.0);
  m2::RectD const rect = RectFromLatLon(-40.0, -86.4, 40.0, 86.4);

  AddEvent<df::ResizeEvent>(1080, 2160);
  AddEvent<df::SetVisibleViewportEvent>(kViewport);
  SetAnyRect(m2::AnyRectD(m2::PointD::Zero(), ang::AngleD(math::pi / 2), m2::RectD(-86.4, -172.8, 86.4, 172.8)));
  ProcessNow();

  ShowRect(rect, true /* isAnim */);

  TEST(AlmostEqualAbs(GetScreen().GetAngle(), 0.0, 1e-6), (GetScreen().GetAngle()));
  TestRectIsVisible(GetScreen(), rect, kViewport);
  TestRectFills(GetScreen(), rect, kViewport);
}

UNIT_TEST(MoveDurationGrowsWithTheDistance)
{
  m2::RectD const viewport(0.0, 0.0, 800.0, kViewportSide);
  TEST_EQUAL(df::GetMoveDuration(0.0, viewport, 1.0 /* scale */), 0.0, ());
  double previous = df::kShortMoveTimeSec;
  for (double pixels = 1.0; pixels < 5.0 * kViewportSide; pixels += 10.0)
  {
    double const duration = df::GetMoveDuration(pixels, viewport, 1.0 /* scale */);
    TEST_GREATER_OR_EQUAL(duration, previous, (pixels));
    previous = duration;
  }
  TEST_ALMOST_EQUAL_ABS(df::GetMoveDuration(5.0 * kViewportSide, viewport, 1.0 /* scale */),
                        std::max(df::kShortMoveTimeSec, 5.0 / df::kMoveViewportsPerSec), 1e-12, ());
}

UNIT_TEST(OverlayFadeReachesEndpointAfterStalledFrame)
{
  df::ShowHideAnimation fade(false, df::kOverlayFadeTimeSec);
  fade.AnimateVisibility(true);
  df::InterpolationHolder::Instance().Advance(
      CameraAnimationFixture::At(df::AnimationClock::now(), df::kOverlayFadeTimeSec + 0.05));
  TEST_EQUAL(fade.GetVisibility(), 1.0, ());
  fade.AnimateVisibility(false);
  fade.AnimateVisibility(true);
  TEST(fade.IsFinished(), ());
  TEST_EQUAL(fade.GetVisibility(), 1.0, ());
}

#ifdef DEBUG

namespace
{
class UserEventStreamTest : df::UserEventStream::Listener
{
public:
  explicit UserEventStreamTest(bool filtrateTouches) : m_filtrate(filtrateTouches)
  {
    m_stream.SetTestBridge(std::bind(&UserEventStreamTest::TestBridge, this, _1));
  }

  void OnTap(m2::PointD const & pt, bool isLong) override {}
  void OnForceTap(m2::PointD const & pt) override {}
  void OnDoubleTap(m2::PointD const & pt) override {}
  void OnTwoFingersTap() override {}
  bool OnSingleTouchFiltrate(m2::PointD const & pt, df::TouchEvent::ETouchType type) override { return m_filtrate; }
  void OnDragStarted() override {}
  void OnDragEnded(m2::PointD const & /* distance */) override {}
  void OnRotated() override {}
  void OnScrolled(m2::PointD const & distance) override {}

  void OnScaleStarted() override {}
  void CorrectScalePoint(m2::PointD & pt) const override {}
  void CorrectScalePoint(m2::PointD & pt1, m2::PointD & pt2) const override {}
  void CorrectGlobalScalePoint(m2::PointD & pt) const override {}
  void OnScaleEnded() override {}
  void OnTouchMapAction(df::TouchEvent::ETouchType touchType, bool isMapTouch) override {}
  void OnScaleRequested() override {}
  bool OnNewVisibleViewport(m2::RectD const & oldViewport, m2::RectD const & newViewport, bool needOffset,
                            m2::PointD & gOffset) override
  {
    return false;
  }

  void AddUserEvent(df::TouchEvent const & event) { m_stream.AddEvent(make_unique_dp<df::TouchEvent>(event)); }

  void SetRect(m2::RectD const & r)
  {
    m_stream.AddEvent(
        make_unique_dp<df::SetRectEvent>(r, false /* rotate */, false /* isAnim */, false /* useVisibleViewport */));
  }

  void AddResizeEvent(uint32_t w, uint32_t h) { m_stream.AddEvent(make_unique_dp<df::ResizeEvent>(w, h)); }

  void AddSetVisibleViewport(m2::RectD const & rect)
  {
    m_stream.AddEvent(make_unique_dp<df::SetVisibleViewportEvent>(rect));
  }

  void AddSetCenter(m2::PointD const & center, int zoom, bool trackVisibleViewport)
  {
    m_stream.AddEvent(make_unique_dp<df::SetCenterEvent>(center, zoom, false /* isAnim */, trackVisibleViewport));
  }

  ScreenBase const & GetScreen() const { return m_stream.GetCurrentScreen(); }

  void AddExpectation(char const * action) { m_expectation.push_back(action); }

  void RunTest()
  {
    bool dummy1, dummy2, dummy3;
    m_stream.ProcessEvents(dummy1, dummy2, dummy3, df::AnimationClock::now());
    TEST_EQUAL(m_expectation.empty(), true, ());
  }

private:
  void TestBridge(char const * action)
  {
    TEST(!m_expectation.empty(), ());
    char const * a = m_expectation.front();
    TEST_EQUAL(strcmp(action, a), 0, ());
    m_expectation.pop_front();
  }

private:
  df::AnimationSystem m_animations;
  df::UserEventStream m_stream{m_animations};
  std::list<char const *> m_expectation;
  bool m_filtrate;
};

int touchTimeStamp = 1;

df::TouchEvent MakeTouchEvent(m2::PointD const & pt1, m2::PointD const & pt2, df::TouchEvent::ETouchType type)
{
  df::TouchEvent e;
  df::Touch t1;
  t1.m_location = pt1;
  t1.m_id = 1;
  e.SetFirstTouch(t1);

  df::Touch t2;
  t2.m_location = pt2;
  t2.m_id = 2;
  e.SetSecondTouch(t2);

  e.SetTouchType(type);
  e.SetFirstMaskedPointer(0);
  e.SetSecondMaskedPointer(1);
  e.SetTimeStamp(touchTimeStamp++);

  return e;
}

df::TouchEvent MakeTouchEvent(m2::PointD const & pt, df::TouchEvent::ETouchType type)
{
  df::TouchEvent e;

  df::Touch t1;
  t1.m_location = pt;
  t1.m_id = 1;
  e.SetFirstTouch(t1);

  e.SetTouchType(type);
  e.SetFirstMaskedPointer(0);
  e.SetTimeStamp(touchTimeStamp++);

  return e;
}
}  // namespace

UNIT_CLASS_TEST(VisualParamsFixture, SimpleTap)
{
  UserEventStreamTest test(false);
  test.AddExpectation(df::UserEventStream::TRY_FILTER);
  test.AddExpectation(df::UserEventStream::BEGIN_TAP_DETECTOR);
  test.AddExpectation(df::UserEventStream::SHORT_TAP_DETECTED);

  test.AddUserEvent(MakeTouchEvent(m2::PointD::Zero(), df::TouchEvent::TOUCH_DOWN));
  test.AddUserEvent(MakeTouchEvent(m2::PointD::Zero(), df::TouchEvent::TOUCH_UP));

  test.RunTest();
}

UNIT_CLASS_TEST(VisualParamsFixture, SimpleLongTap)
{
  UserEventStreamTest test(false);
  test.AddExpectation(df::UserEventStream::TRY_FILTER);
  test.AddExpectation(df::UserEventStream::BEGIN_TAP_DETECTOR);
  test.AddUserEvent(MakeTouchEvent(m2::PointD::Zero(), df::TouchEvent::TOUCH_DOWN));
  test.RunTest();

  threads::Sleep(1100);
  test.AddExpectation(df::UserEventStream::LONG_TAP_DETECTED);
  test.RunTest();

  test.AddUserEvent(MakeTouchEvent(m2::PointD::Zero(), df::TouchEvent::TOUCH_UP));
  test.RunTest();
}

UNIT_CLASS_TEST(VisualParamsFixture, SimpleDrag)
{
  size_t const moveEventCount = 5;
  UserEventStreamTest test(false);
  test.AddExpectation(df::UserEventStream::TRY_FILTER);
  test.AddExpectation(df::UserEventStream::BEGIN_TAP_DETECTOR);
  test.AddExpectation(df::UserEventStream::CANCEL_TAP_DETECTOR);
  test.AddExpectation(df::UserEventStream::BEGIN_DRAG);
  for (size_t i = 0; i < moveEventCount - 2; ++i)
    test.AddExpectation(df::UserEventStream::DRAG);
  test.AddExpectation(df::UserEventStream::END_DRAG);

  m2::PointD pointer = m2::PointD::Zero();
  test.AddUserEvent(MakeTouchEvent(pointer, df::TouchEvent::TOUCH_DOWN));
  for (size_t i = 0; i < 5; ++i)
  {
    pointer += m2::PointD(100.0, 0.0);
    test.AddUserEvent(MakeTouchEvent(pointer, df::TouchEvent::TOUCH_MOVE));
  }
  test.AddUserEvent(MakeTouchEvent(pointer, df::TouchEvent::TOUCH_UP));
  test.RunTest();
}

UNIT_CLASS_TEST(VisualParamsFixture, SimpleScale)
{
  size_t const moveEventCount = 5;
  UserEventStreamTest test(false);
  test.SetRect(m2::RectD(-250.0, -250.0, 250.0, 250.0));

  test.AddExpectation(df::UserEventStream::TWO_FINGERS_TAP);
  test.AddExpectation(df::UserEventStream::BEGIN_SCALE);
  for (size_t i = 0; i < moveEventCount - 1; ++i)
    test.AddExpectation(df::UserEventStream::SCALE);
  test.AddExpectation(df::UserEventStream::END_SCALE);

  m2::PointD pointer1 = m2::PointD::Zero() + m2::PointD(10.0, 10.0);
  m2::PointD pointer2 = m2::PointD::Zero() - m2::PointD(10.0, 10.0);
  test.AddUserEvent(MakeTouchEvent(pointer1, pointer2, df::TouchEvent::TOUCH_DOWN));
  for (size_t i = 0; i < moveEventCount; ++i)
  {
    pointer1 += m2::PointD(20.0, 0.0);
    pointer2 -= m2::PointD(20.0, 0.0);
    test.AddUserEvent(MakeTouchEvent(pointer1, pointer2, df::TouchEvent::TOUCH_MOVE));
  }
  test.AddUserEvent(MakeTouchEvent(pointer1, pointer2, df::TouchEvent::TOUCH_UP));
  test.RunTest();
}

UNIT_CLASS_TEST(VisualParamsFixture, DragThresholdFollowsVisualScale)
{
  SCOPE_GUARD(restoreScale, []() { df::VisualParams::Instance().SetVisualScale(1.0); });
  for (auto const & scales : {std::pair{1.0, 2.0}, std::pair{2.0, 1.0}})
  {
    df::VisualParams::Instance().SetVisualScale(scales.first);
    UserEventStreamTest test(false);
    test.AddExpectation(df::UserEventStream::TRY_FILTER);
    test.AddExpectation(df::UserEventStream::BEGIN_TAP_DETECTOR);
    test.AddUserEvent(MakeTouchEvent(m2::PointD::Zero(), df::TouchEvent::TOUCH_DOWN));
    test.RunTest();

    df::VisualParams::Instance().SetVisualScale(scales.second);
    double const threshold = 10.0 * scales.second;
    test.AddUserEvent(MakeTouchEvent(m2::PointD(threshold - 1, 0), df::TouchEvent::TOUCH_MOVE));
    test.AddUserEvent(MakeTouchEvent(m2::PointD(threshold, 0), df::TouchEvent::TOUCH_MOVE));
    test.RunTest();

    test.AddExpectation(df::UserEventStream::CANCEL_TAP_DETECTOR);
    test.AddUserEvent(MakeTouchEvent(m2::PointD(threshold + 1, 0), df::TouchEvent::TOUCH_MOVE));
    test.RunTest();
    test.AddExpectation(df::UserEventStream::BEGIN_DRAG);
    test.AddUserEvent(MakeTouchEvent(m2::PointD(threshold + 2, 0), df::TouchEvent::TOUCH_MOVE));
    test.AddExpectation(df::UserEventStream::END_DRAG);
    test.AddUserEvent(MakeTouchEvent(m2::PointD(threshold + 2, 0), df::TouchEvent::TOUCH_UP));
    test.RunTest();
  }
}

UNIT_CLASS_TEST(VisualParamsFixture, TwoFingerThresholdFollowsVisualScale)
{
  SCOPE_GUARD(restoreScale, []() { df::VisualParams::Instance().SetVisualScale(1.0); });
  for (auto const & scales : {std::pair{1.0, 2.0}, std::pair{2.0, 1.0}})
  {
    df::VisualParams::Instance().SetVisualScale(scales.first);
    UserEventStreamTest test(false);
    test.SetRect(m2::RectD(-250.0, -250.0, 250.0, 250.0));
    test.AddExpectation(df::UserEventStream::TWO_FINGERS_TAP);
    m2::PointD const second(100, 0);
    test.AddUserEvent(MakeTouchEvent(m2::PointD::Zero(), second, df::TouchEvent::TOUCH_DOWN));
    test.RunTest();

    df::VisualParams::Instance().SetVisualScale(scales.second);
    double const threshold = 10.0 * scales.second;
    test.AddUserEvent(MakeTouchEvent(m2::PointD(threshold - 1, 0), second, df::TouchEvent::TOUCH_MOVE));
    test.AddUserEvent(MakeTouchEvent(m2::PointD(threshold, 0), second, df::TouchEvent::TOUCH_MOVE));
    test.RunTest();
    test.AddExpectation(df::UserEventStream::BEGIN_SCALE);
    test.AddUserEvent(MakeTouchEvent(m2::PointD(threshold + 1, 0), second, df::TouchEvent::TOUCH_MOVE));
    test.AddExpectation(df::UserEventStream::END_SCALE);
    test.AddUserEvent(MakeTouchEvent(m2::PointD(threshold + 1, 0), second, df::TouchEvent::TOUCH_UP));
    test.RunTest();
  }
}

UNIT_CLASS_TEST(VisualParamsFixture, SetCenter_AlignsToVisibleViewportCenter)
{
  // With an asymmetric visible viewport (e.g. host UI panel covering bottom 30%),
  // SetCenter must place the geographic target at the visible-viewport center
  // regardless of trackVisibleViewport. The flag only controls whether the engine
  // continues to follow the viewport when it changes later.
  uint32_t const kW = 1000, kH = 1000;
  m2::RectD const kVisibleViewport(0.0, 0.0, static_cast<double>(kW), 700.0);
  m2::PointD const kTarget(0.0, 0.0);
  double const kEps = 1.0;
  m2::PointD const viewportCenter = kVisibleViewport.Center();

  for (bool trackVisibleViewport : {false, true})
  {
    UserEventStreamTest test(false);
    test.AddResizeEvent(kW, kH);
    test.AddSetVisibleViewport(kVisibleViewport);
    test.SetRect(m2::RectD(-100.0, -100.0, 100.0, 100.0));
    test.RunTest();

    test.AddSetCenter(kTarget, df::kDoNotChangeZoom, trackVisibleViewport);
    test.RunTest();

    m2::PointD const pixelPos = test.GetScreen().GtoP(kTarget);
    TEST(std::fabs(pixelPos.x - viewportCenter.x) < kEps,
         (pixelPos.x, "expected", viewportCenter.x, "trackVisibleViewport", trackVisibleViewport));
    TEST(std::fabs(pixelPos.y - viewportCenter.y) < kEps,
         (pixelPos.y, "expected", viewportCenter.y, "trackVisibleViewport", trackVisibleViewport));
  }
}

#endif
}  // namespace user_event_stream_test
