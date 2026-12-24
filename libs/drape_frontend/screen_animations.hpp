#pragma once

#include "drape_frontend/animation/animation.hpp"

#include "geometry/screenbase.hpp"

#include <optional>

namespace df
{
class MapAnimation : public Animation
{
public:
  enum class Type
  {
    Camera,
    Pan,
    Zoom,
    Fling
  };

  struct Pose
  {
    m2::PointD m_position;
    double m_scale;
    double m_angle;
  };

  // A Follow changes the position, the scale (or the zoom level) and the angle linearly, each during its own duration.
  // The other paths take m_moveDuration.
  struct Stage
  {
    enum class Path
    {
      // The end position moves to the screen center along a line on the screen while the map zooms to the end scale.
      Move,
      // The screen center slows down exponentially along a line.
      Fling,
      // The position under m_pixel moves from the start position to the end one, together with the arrow (see
      // m_arrowShift), while the map scales and rotates around it.
      Follow,
      // The map zooms out to m_flightScale while the destination starts to move as in Move, then zooms to the end scale
      // on arrival, see kFlyViewports.
      Fly
    };

    double GetDuration() const
    {
      return std::max({m_moveDuration, m_scaleDuration, m_rotateDuration, m_arrowDuration});
    }

    Path m_path = Path::Move;
    Pose m_start;
    Pose m_end;
    m2::PointD m_pixel{};
    double m_flightScale = 0.0;
    double m_moveDuration = 0.0;
    double m_scaleDuration = 0.0;
    double m_rotateDuration = 0.0;
    // A Follow changes the zoom level linearly instead of the scale.
    bool m_linearZoomLevel = false;
    // A Follow moves the position with the scale instead of the time.
    bool m_moveWithScale = false;
    // The part of the way that the arrow moves in a Follow, evenly on the map during m_arrowDuration. The rest of the
    // offset shrinks on the screen during m_moveDuration.
    m2::PointD m_arrowShift{};
    double m_arrowDuration = 0.0;
  };

  // A syncArrow animation carries the arrow at m_pixel of a Follow.
  MapAnimation(Type type, Stage const & stage, AnimationClock::time_point requestedAt, bool syncArrow = false);

  Type GetType() const { return m_type; }
  bool IsLinearZoomLevel() const { return m_stage.m_linearZoomLevel; }
  void Apply(ScreenBase & screen) const;
  void ApplyTarget(ScreenBase & screen) const;
  void SyncArrow(double & moveDuration, double & rotateDuration, AnimationClock::time_point now) const;
  double GetEndScale() const { return m_stage.m_end.m_scale; }
  // Whether a Zoom still changes the scale in the last frame. A follow that inherited it may turn the map for longer.
  bool IsZooming() const { return m_type == Type::Zoom && GetElapsed() < m_stage.m_scaleDuration; }
  double GetRemainingScaleTime(AnimationClock::time_point now) const;
  // The scale of a Zoom at the time now, or in the last frame if it is later.
  double GetZoomScale(AnimationClock::time_point now) const;
  // Moves the end of a move or a flight to a nearby endScreen that the rest of it reaches in time after the request at
  // now. The animation keeps its timing and the current screen.
  bool Retarget(ScreenBase const & endScreen, AnimationClock::time_point now);

private:
  static void Apply(Stage const & stage, double elapsed, ScreenBase & screen);

  Type m_type;
  Stage m_stage;
  bool m_syncArrow;
};

double GetMoveDuration(double globalDistance, m2::RectD const & viewportRect, double scale);
double GetMoveDuration(m2::PointD const & startPosition, m2::PointD const & endPosition, ScreenBase const & screen);
double GetScaleDuration(double startScale, double endScale, bool isAutoZoom);
double GetRotateDuration(double startAngle, double endAngle);

// Moves the camera to a screen within kFlyViewports, or flies to a more distant one.
std::optional<MapAnimation> GetScreenAnimation(MapAnimation::Type type, ScreenBase const & startScreen,
                                               ScreenBase const & endScreen, AnimationClock::time_point requestedAt);
// A nearby follow brings userPos to endPixelPos. It ends the scale not later than the inherited animation, if any, and
// continues an inherited zoom with its time and its curve. arrowShift is the rest of the way of a moving arrow to
// userPos. Distant targets use a Camera flight with its own timing.
std::optional<MapAnimation> GetFollowAnimation(ScreenBase const & startScreen, ScreenBase const & endScreen,
                                               m2::PointD const & userPos, m2::PointD const & endPixelPos,
                                               bool isAutoZoom, AnimationClock::time_point requestedAt,
                                               MapAnimation const * inherited, m2::PointD const & arrowShift);
// Scales the map from startScale to endScreen around anchor at pxScaleCenter. An unfinished recenter goes on with the
// arrow that moves to anchor by arrowShift for arrowMoveDuration. The position under pxScaleCenter moves with the scale
// when the world bounds shift endScreen.
MapAnimation GetScaleAnimation(ScreenBase const & startScreen, double startScale, ScreenBase const & endScreen,
                               m2::PointD const & anchor, m2::PointD const & pxScaleCenter, double duration,
                               m2::PointD const & arrowShift, double arrowMoveDuration,
                               AnimationClock::time_point requestedAt);
}  // namespace df
