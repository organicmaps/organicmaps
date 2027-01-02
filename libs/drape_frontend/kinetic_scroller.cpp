#include "kinetic_scroller.hpp"
#include "drape_frontend/animation/interpolations.hpp"
#include "drape_frontend/screen_operations.hpp"
#include "visual_params.hpp"

#include "base/logging.hpp"
#include "base/math.hpp"

#include <algorithm>
#include <cmath>

namespace df
{
namespace
{
double CalculateKineticMaxSpeed(ScreenBase const & screen)
{
  return InterpolateDouble(kKineticMaxSpeedStart, kKineticMaxSpeedEnd, GetNormalizedZoomLevel(screen.GetScale()));
}

// Both touch and host flings supply a unit Mercator direction and a speed in map-plane pixels per second.
std::optional<MapAnimation> CreateAnimation(ScreenBase const & modelView, m2::PointD const & direction, double speed,
                                            AnimationClock::time_point now)
{
  double const vs = VisualParams::Instance().GetVisualScale();
  if (speed < kInstantVelocityThreshold * vs || direction.IsAlmostZero())
    return {};

  ASSERT(std::abs(direction.SquaredLength() - 1.0) < 1e-6, (direction));
  double const velocity = std::min(speed, CalculateKineticMaxSpeed(modelView) * vs);

  // The visible map stops at a pole and keeps its horizontal travel.
  m2::PointD travel = direction * (kKineticAcceleration * velocity * modelView.GetScale());
  auto const & clip = modelView.ClipRect();
  auto const & world = GetWorldRect();
  travel.y = std::clamp(travel.y, std::min(0.0, world.minY() - clip.minY()), std::max(0.0, world.maxY() - clip.maxY()));
  if (travel.IsAlmostZero())
    return {};

  auto const center = modelView.GetOrg();
  MapAnimation::Stage stage;
  stage.m_path = MapAnimation::Stage::Path::Fling;
  stage.m_start = {center, modelView.GetScale(), modelView.GetAngle()};
  stage.m_end = {center + travel, modelView.GetScale(), modelView.GetAngle()};
  stage.m_moveDuration = kKineticDuration;
  return MapAnimation(MapAnimation::Type::Fling, stage, now);
}
}  // namespace

void KineticScroller::Init(ScreenBase const & modelView, AnimationClock::time_point now)
{
  ASSERT(!m_isActive, ());
  m_isActive = true;

  m_points.clear();
  m_points.emplace_back(modelView.GetOrg(), now);
}

void KineticScroller::Update(ScreenBase const & modelView, AnimationClock::time_point now)
{
  ASSERT(m_isActive, ());

  if (m_points.size() > 1)
  {
    auto it = std::find_if(m_points.begin(), m_points.end(), [&now](auto const & e)
    { return GetDurationSeconds(now, e.second) <= kKineticTimeWindowSec; });

    // Keep last point always.
    if (it == m_points.end())
      --it;
    m_points.erase(m_points.begin(), it);
  }

  m_points.emplace_back(modelView.GetOrg(), now);
}

bool KineticScroller::IsActive() const
{
  return m_isActive;
}

// Calculate direction in mercator space, and velocity in pixel space.
// We need the same reaction on different zoom levels, and should calculate velocity on pixel space.
std::pair<m2::PointD, double> KineticScroller::GetDirectionAndVelocity(ScreenBase const & modelView,
                                                                       AnimationClock::time_point now) const
{
  ASSERT(m_isActive, ());
  ASSERT(!m_points.empty(), ());

  // A finger that stopped before the release doesn't fling: the points come only with its moves.
  if (GetDurationSeconds(now, m_points.back().second) > kKineticTimeWindowSec)
    return {{}, 0};

  m2::PointD const delta = modelView.GetOrg() - m_points.front().first;
  double const length = delta.Length();
  if (length == 0.0)
    return {{}, 0};

  double const elapsedSec = std::max(kMinDragTimeSec, GetDurationSeconds(now, m_points.front().second));
  return {delta / length, length / modelView.GetScale() / elapsedSec};
}

void KineticScroller::Cancel()
{
  m_isActive = false;
}

std::optional<MapAnimation> KineticScroller::CreateKineticAnimation(ScreenBase const & modelView,
                                                                    AnimationClock::time_point now)
{
  auto const [direction, speed] = GetDirectionAndVelocity(modelView, now);
  Cancel();
  return CreateAnimation(modelView, direction, speed, now);
}

std::optional<MapAnimation> KineticScroller::CreateFlingAnimation(ScreenBase const & modelView, double velocityX,
                                                                  double velocityY, AnimationClock::time_point now)
{
  m2::PointD const viewportVelocity(velocityX, velocityY);
  double const speed = viewportVelocity.Length();
  if (!math::is_finite(speed))
  {
    LOG(LWARNING, ("Ignoring non-finite fling speed for viewport velocity", viewportVelocity));
    return {};
  }
  if (speed == 0.0)
    return {};

  auto planeVelocity = viewportVelocity;
  if (modelView.isPerspective())
  {
    // The host gives no touch position. Deproject a one-pixel step at the center of the rendering surface
    // to get the local direction and scale in map-plane pixels.
    auto const anchor = modelView.PixelRectIn3d().Center();
    planeVelocity = (modelView.P3dtoP(anchor + viewportVelocity / speed) - modelView.P3dtoP(anchor)) * speed;
  }

  // The map's center moves opposite to the finger.
  auto const center = modelView.GetOrg();
  auto const direction = (modelView.PtoG(modelView.GtoP(center) - planeVelocity) - center).Normalize();
  return CreateAnimation(modelView, direction, planeVelocity.Length(), now);
}
}  // namespace df
