#include "routing/routing_session.hpp"

#include "platform/distance.hpp"
#include "platform/location.hpp"
#include "platform/measurement_utils.hpp"
#include "platform/platform.hpp"

#include "geometry/angles.hpp"
#include "geometry/mercator.hpp"

#include "base/checked_cast.hpp"

#include <algorithm>
#include <utility>

namespace
{
int constexpr kOnRouteMissedCount = 10;

double constexpr kShowLanesMinDistInMeters = 500.0;

// @TODO The distance may depend on the current speed.
double constexpr kShowPedestrianTurnInMeters = 20.0;

double constexpr kRunawayDistanceSensitivityMeters = 0.01;

double constexpr kCompletionPercentAccuracy = 5;
}  // namespace

namespace routing
{
using namespace location;
using namespace traffic;

void FormatDistance(double dist, std::string & value, std::string & suffix)
{
  platform::Distance d = platform::Distance::CreateFormatted(dist);
  value = d.GetDistanceString();
  suffix = d.GetUnitsString();
}

RoutingSession::RoutingSession()
  : m_router(nullptr)
  , m_route(nullptr)
  , m_lastResult(nullptr)
  , m_state(SessionState::NoValidRoute)
  , m_isFollowing(false)
  , m_speedCameraManager(m_turnNotificationsMgr)
  , m_routingSettings(GetRoutingSettings(VehicleType::Car))
  , m_passedDistanceOnRouteMeters(0.0)
  , m_lastCompletionPercent(0.0)
{
  // To call |m_changeSessionStateCallback| on |m_state| initialization.
  SetState(SessionState::NoValidRoute);
  m_speedCameraManager.SetRoute(m_route);
}

void RoutingSession::Init(PointCheckCallback const & pointCheckCallback)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK(!m_router, ());
  m_router = std::make_unique<AsyncRouter>(pointCheckCallback);
}

void RoutingSession::BuildRoute(Checkpoints const & checkpoints, uint32_t timeoutSec)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK(m_router, ());
  m_checkpoints = checkpoints;
  m_router->ClearState();

  m_isFollowing = false;
  m_retryDistanceM = 0;
  m_recalculationAnnouncementPending = false;
  ResetTrackGuidance();

  RebuildRoute(checkpoints.GetStart(), m_buildReadyCallback, m_needMoreMapsCallback, m_removeRouteCallback, timeoutSec,
               SessionState::RouteBuilding, false /* adjust */);
}

void RoutingSession::OnRebuildFailed()
{
  // GPS can rejoin or finish the retained route before the worker reports failure.
  if (m_state != SessionState::RouteRebuilding)
    return;

  // Persistent failures such as a missing map should not start a full route search on every fix.
  double constexpr kMaxRetryDistanceM = 2000;
  m_retryDistanceM = std::clamp(2 * m_retryDistanceM, m_routingSettings.m_matchingThresholdM, kMaxRetryDistanceM);
  SetState(SessionState::RouteRebuildFailed);
}

void RoutingSession::RebuildRouteFromLocation(m2::PointD const & startPoint, double accuracyM)
{
  RebuildRoute(startPoint, m_rebuildReadyCallback, [this](uint64_t, auto const &) { OnRebuildFailed(); },
               [this](RouterResultCode) { OnRebuildFailed(); }, RouterDelegate::kNoTimeout,
               SessionState::RouteRebuilding, true /* adjustToPrevRoute */, accuracyM);
}

void RoutingSession::RebuildRoute(m2::PointD const & startPoint, ReadyCallback const & readyCallback,
                                  NeedMoreMapsCallback const & needMoreMapsCallback,
                                  RemoveRouteCallback const & removeRouteCallback, uint32_t timeoutSec,
                                  SessionState routeRebuildingState, bool adjustToPrevRoute, double accuracyM)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK(m_router, ());
  // Rebuilds replace adjustment caches, so the retained result must expose only the followed
  // variant until a new result supplies usable alternatives.
  if (m_lastResult && m_lastResult->m_routes.size() > 1)
  {
    if (m_lastResult->m_activeIdx != 0)
      m_lastResult->m_routes.front() = std::move(m_lastResult->GetActive());
    m_lastResult->m_routes.resize(1);
    m_lastResult->m_activeIdx = 0;
  }
  m_rebuildStart = startPoint;
  m_rebuildStartAccuracyM = accuracyM;
  if (m_isFollowing && m_state == SessionState::RouteNeedRebuild && m_retryDistanceM == 0 && !IsTrackRoute())
    m_recalculationAnnouncementPending = true;
  SetState(routeRebuildingState);
  auto const & direction =
      m_routingSettings.m_useDirectionForRouteBuilding ? m_positionAccumulator.GetDirection() : m2::PointD::Zero();

  Checkpoints checkpoints(m_checkpoints);
  checkpoints.SetPointFrom(startPoint, accuracyM);
  // Traffic updates reuse the preview options. Rerouting during navigation uses current settings.
  auto const options = m_isFollowing ? std::nullopt : m_routePlanningOptions;
  // RoutingManager::InsertRoute draws alternatives only outside navigation, don't pay for them.
  m_router->CalculateRoute(checkpoints, direction, adjustToPrevRoute, !m_isFollowing /* needAlternatives */,
                           [this, readyCallback](std::shared_ptr<RoutesResult> const & result, RouterResultCode code)
  {
    AssignRoute(result, code);
    readyCallback(result ? *result : RoutesResult{}, code);
  }, needMoreMapsCallback, removeRouteCallback, m_progressCallback, timeoutSec, options);
}

m2::PointD RoutingSession::GetEndPoint() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_checkpoints.GetFinish();
}

void RoutingSession::RemoveRoute()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  m_lastDistance = 0.0;
  m_moveAwayCounter = 0;
  m_retryDistanceM = 0;
  m_turnNotificationsMgr.Reset();

  m_route.reset();
  m_lastResult.reset();
  m_speedCameraManager.Reset();
  m_speedCameraManager.SetRoute(m_route);
}

void RoutingSession::RebuildRouteOnTrafficUpdate()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (!m_router->IsTrafficSensitive())
    return;

  m2::PointD startPoint;

  {
    startPoint = m_lastGoodPosition;

    switch (m_state)
    {
    case SessionState::NoValidRoute:
    case SessionState::RouteRebuildFailed:
    case SessionState::RouteFinished: return;

    case SessionState::RouteBuilding:
    case SessionState::RouteNotStarted:
    case SessionState::RouteNoFollowing: startPoint = m_checkpoints.GetPointFrom(); break;
    case SessionState::RouteRebuilding: startPoint = m_rebuildStart; break;

    case SessionState::OnRoute:
    case SessionState::RouteNeedRebuild: break;
    }

    // Cancel current route building.
    m_router->ClearState();
  }

  if (m_isFollowing && !IsTrackRoute())
  {
    // ClearState discarded the old suffix. Use the navigation start match and retry policy for this fresh build.
    RebuildRouteFromLocation(startPoint, m_state == SessionState::RouteRebuilding ? m_rebuildStartAccuracyM : 0.0);
    return;
  }
  RebuildRoute(startPoint, m_rebuildReadyCallback, nullptr /* needMoreMapsCallback */,
               nullptr /* removeRouteCallback */, RouterDelegate::kNoTimeout, SessionState::RouteRebuilding,
               false /* adjustToPrevRoute */);
}

bool RoutingSession::IsActive() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return (m_state != SessionState::NoValidRoute);
}

bool RoutingSession::IsNavigable() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return (m_state == SessionState::RouteNotStarted || m_state == SessionState::OnRoute ||
          m_state == SessionState::RouteFinished || IsOffTrack());
}

bool RoutingSession::IsBuilt() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return (IsNavigable() || m_state == SessionState::RouteNeedRebuild);
}

bool RoutingSession::IsBuilding() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return (m_state == SessionState::RouteBuilding || m_state == SessionState::RouteRebuilding);
}

bool RoutingSession::IsBuildingOnly() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_state == SessionState::RouteBuilding;
}

bool RoutingSession::IsRebuildingOnly() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_state == SessionState::RouteRebuilding;
}

bool RoutingSession::IsFinished() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_state == SessionState::RouteFinished;
}

bool RoutingSession::IsNoFollowing() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_state == SessionState::RouteNoFollowing;
}

bool RoutingSession::IsOnRoute() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return (m_state == SessionState::OnRoute);
}

bool RoutingSession::IsFollowing() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_isFollowing;
}

void RoutingSession::Reset()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(m_router != nullptr, ());

  RemoveRoute();
  SetState(SessionState::NoValidRoute);
  m_router->ClearState();
  m_routePlanningOptions.reset();

  m_passedDistanceOnRouteMeters = 0.0;
  m_isFollowing = false;
  m_lastCompletionPercent = 0;

  // reset announcement counters
  m_retryDistanceM = 0;
  m_recalculationAnnouncementPending = false;
  ResetTrackGuidance();
}

bool RoutingSession::IsTrackRoute() const
{
  return m_route && m_route->IsTrack();
}

bool RoutingSession::IsOffTrack() const
{
  return m_state == SessionState::RouteNeedRebuild && IsTrackRoute();
}

void RoutingSession::ResetTrackGuidance()
{
  m_reachedFollowedTrack = false;
  m_pendingTrackNotification = TrackNotification::None;
}

void RoutingSession::SetState(SessionState state)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (m_changeSessionStateCallback && m_state != state)
    m_changeSessionStateCallback(m_state, state);

  m_state = state;
}

SessionState RoutingSession::OnLocationPositionChanged(GpsInfo const & info)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT_NOT_EQUAL(m_state, SessionState::NoValidRoute, ());

  if (m_state == SessionState::RouteFinished || m_state == SessionState::RouteBuilding ||
      m_state == SessionState::RouteNoFollowing || m_state == SessionState::NoValidRoute)
  {
    return m_state;
  }

  // Note. The route may not be valid here. It happens in case when while the first route
  // build is cancelled because of traffic jam were downloaded. After that route rebuilding
  // happens. While the rebuilding may be called OnLocationPositionChanged(...)
  if (!IsRouteValid())
    return m_state;

  // Preview and uncertain fixes must not establish source progress, visits or arrivals.
  if (IsTrackRoute() && (!m_isFollowing || info.m_horizontalAccuracy > m_routingSettings.m_matchingThresholdM))
    return m_state;

  m_turnNotificationsMgr.SetSpeedMetersPerSecond(info.m_speed);

  auto const formerIter = m_route->GetCurrentIteratorTurn();
  if (m_route->MoveIterator(info))
  {
    m_moveAwayCounter = 0;
    m_retryDistanceM = 0;
    m_lastDistance = 0.0;

    if (IsTrackRoute() && m_route->GetCurrentDistanceFromBeginMeters() >= *m_route->GetTrackStartDistanceMeters())
    {
      m_reachedFollowedTrack = true;
      m_pendingTrackNotification = TrackNotification::None;
    }

    PassCheckpoints();

    if (m_checkpoints.IsFinished())
    {
      m_passedDistanceOnRouteMeters += m_route->GetTotalDistanceMeters();
      SetState(SessionState::RouteFinished);
    }
    else
    {
      SetState(SessionState::OnRoute);
      m_speedCameraManager.OnLocationPositionChanged(info);
    }

    if (m_userCurrentPositionValid)
      m_lastGoodPosition = m_userCurrentPosition;

    auto const curIter = m_route->GetCurrentIteratorTurn();
    // If we are moving to the next segment after passing the turn
    // it means the turn is changed. So the |m_onNewTurn| should be called.
    if (IsNormalTurn(formerIter) && formerIter.m_index < curIter.m_index && m_onNewTurn)
      m_onNewTurn();

    return m_state;
  }

  if (m_state == SessionState::RouteRebuildFailed)
  {
    auto const point = mercator::FromLatLon(info.m_latitude, info.m_longitude);
    if (mercator::DistanceOnEarth(m_rebuildStart, point) > std::max(m_retryDistanceM, info.m_horizontalAccuracy))
      SetState(SessionState::RouteNeedRebuild);
    return m_state;
  }

  if (m_state != SessionState::RouteNeedRebuild && m_state != SessionState::RouteRebuilding)
  {
    // Distance from the last known projection on route
    // (check if we are moving far from the last known projection).
    auto const & lastGoodPoint = m_route->GetCurrentIter().m_pt;
    double const dist =
        mercator::DistanceOnEarth(lastGoodPoint, mercator::FromLatLon(info.m_latitude, info.m_longitude));
    if (AlmostEqualAbs(dist, m_lastDistance, kRunawayDistanceSensitivityMeters))
      return m_state;

    if (!info.HasSpeed() || info.m_speed < m_routingSettings.m_minSpeedForRouteRebuildMpS)
      m_moveAwayCounter += 1;
    else
      m_moveAwayCounter += 2;

    m_lastDistance = dist;

    if (m_moveAwayCounter > kOnRouteMissedCount)
    {
      // A frozen track retains its prefix; adding it here would count that distance twice.
      if (!IsTrackRoute())
        m_passedDistanceOnRouteMeters += m_route->GetCurrentDistanceFromBeginMeters();
      if (m_reachedFollowedTrack)
      {
        if (m_isFollowing && m_turnNotificationsMgr.IsEnabled())
          m_pendingTrackNotification = TrackNotification::Departure;
        m_reachedFollowedTrack = false;
      }
      SetState(SessionState::RouteNeedRebuild);
    }
  }

  return m_state;
}

void GetRoadShieldsInfo(RouteSegment::RoadNameInfo const & road, FollowingInfo::RoadShieldInfo & info)
{
  std::string const & mwmName = road.m_mwmId.GetMwmName();
  info.m_targetRoadShields = ftypes::GetRoadShields(mwmName, road.HasExitInfo() ? road.m_destination_ref : road.m_ref);
  info.m_targetRoadShieldsPosition = {0, 0};
  info.m_junctionInfo = ftypes::GetRoadShields(mwmName, road.m_junction_ref);
  info.m_junctionInfoPosition = {0, 0};
}

std::string GetRoadShieldsText(ftypes::RoadShieldsSetT const & roadShields, bool const withBraces = true)
{
  std::string text;
  for (size_t i = 0; i < roadShields.size(); ++i)
  {
    text += (withBraces ? "[" : "") + roadShields[i].m_name + (withBraces ? "]" : "");
    if (i < roadShields.size() - 1)
      text += " ";
  }
  return text;
}

// For next street returns "[ref] name" .
// For highway exits (or main roads with exit info) returns "[junction:ref]: [target:ref] > target".
// If no |target| - it will be replaced by |name| of next street.
// If no |target:ref| - it will be replaced by |ref| of next road.
// So if link has no info at all, "[ref] name" of next will be returned (as for next street).
void GetFullRoadName(RouteSegment::RoadNameInfo const & road, FollowingInfo::RoadShieldInfo & roadShields,
                     std::string & name)
{
  GetRoadShieldsInfo(road, roadShields);

  name.clear();
  if (road.HasExitInfo())
  {
    if (!roadShields.m_junctionInfo.empty())
    {
      name += GetRoadShieldsText(roadShields.m_junctionInfo, /* withBraces */ false);
      roadShields.m_junctionInfoPosition = {0, base::asserted_cast<uint16_t>(strings::Utf8Length(name))};
    }

    if (!roadShields.m_targetRoadShields.empty())
    {
      std::string const & shieldsText = GetRoadShieldsText(roadShields.m_targetRoadShields);
      if (!name.empty())
        name += " : ";
      roadShields.m_targetRoadShieldsPosition.first = base::asserted_cast<uint16_t>(strings::Utf8Length(name));
      name += shieldsText;
      roadShields.m_targetRoadShieldsPosition.second = base::asserted_cast<uint16_t>(strings::Utf8Length(name));
    }

    if (!road.m_destination.empty())
      name += std::string(name.empty() ? "" : " ") + "> " + road.m_destination;
    else if (!road.m_name.empty())
      name += (roadShields.m_targetRoadShields.empty() ? std::string(name.empty() ? "" : " ") : " : ") + road.m_name;
  }
  else
  {
    if (!roadShields.m_targetRoadShields.empty())
    {
      name = GetRoadShieldsText(roadShields.m_targetRoadShields);
      roadShields.m_targetRoadShieldsPosition = {0, base::asserted_cast<uint16_t>(strings::Utf8Length(name))};
    }
    if (!road.m_name.empty())
      name += (name.empty() ? "" : " ") + road.m_name;
  }
}

void RoutingSession::GetRouteFollowingInfo(FollowingInfo & info) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  if (!IsRouteValid())
  {
    // nothing should be displayed on the screen about turns if these lines are executed
    info = FollowingInfo();
    return;
  }

  if (!IsNavigable())
  {
    info = FollowingInfo();
    info.m_distToTarget = platform::Distance::CreateFormatted(m_route->GetTotalDistanceMeters());
    info.m_time = static_cast<int>(m_route->GetCurrentTimeToEndSec());
    return;
  }

  bool const offTrack = IsOffTrack();
  // Clear guidance from the frozen iterator while retaining off-track metrics.
  if (offTrack)
    info = FollowingInfo();

  info.m_distToTarget = platform::Distance::CreateFormatted(m_route->GetCurrentDistanceToEndMeters());
  info.m_time = static_cast<int>(m_route->GetCurrentTimeToEndSec());
  info.m_completionPercent = GetCompletionPercent();
  if (offTrack)
    return;

  double distanceToTurnMeters = 0.;
  turns::TurnItem turn;
  m_route->GetNearestTurn(distanceToTurnMeters, turn);
  info.m_distToTurn = platform::Distance::CreateFormatted(distanceToTurnMeters);
  info.m_turn = turn.m_turn;

  SpeedInUnits const speedLimit = m_route->GetCurrentSpeedLimit();
  if (speedLimit.IsNumeric())
    info.m_speedLimitMps = measurement_utils::KmphToMps(speedLimit.GetSpeedKmPH());
  else if (speedLimit.GetSpeed() == kNoneMaxSpeed)
    info.m_speedLimitMps = 0;
  else
    info.m_speedLimitMps = -1.0;

  // The turn after the next one.
  if (m_routingSettings.m_showTurnAfterNext)
    info.m_nextTurn = m_turnNotificationsMgr.GetSecondTurnNotification();
  else
    info.m_nextTurn = routing::turns::CarDirection::None;

  info.m_exitNum = turn.m_exitNum;

  RouteSegment::RoadNameInfo currentRoadNameInfo;
  m_route->GetCurrentStreetName(currentRoadNameInfo);
  GetFullRoadName(currentRoadNameInfo, info.m_currentStreetShields, info.m_currentStreetName);

  RouteSegment::RoadNameInfo nextRoadNameInfo;
  m_route->GetNextTurnStreetName(nextRoadNameInfo);
  GetFullRoadName(nextRoadNameInfo, info.m_nextStreetShields, info.m_nextStreetName);

  RouteSegment::RoadNameInfo nextNextRoadNameInfo;
  m_route->GetNextNextTurnStreetName(nextNextRoadNameInfo);
  GetFullRoadName(nextNextRoadNameInfo, info.m_nextNextStreetShields, info.m_nextNextStreetName);

  // Lane information
  info.m_lanes.clear();
  if (distanceToTurnMeters < kShowLanesMinDistInMeters || m_route->GetCurrentTimeToNearestTurnSec() < 60.0)
    info.m_lanes = turn.m_lanes;

  // Pedestrian info.
  info.m_pedestrianTurn =
      (distanceToTurnMeters < kShowPedestrianTurnInMeters) ? turn.m_pedestrianTurn : turns::PedestrianDirection::None;
}

double RoutingSession::GetCompletionPercent() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (!IsRouteValid())
    return 0;

  double const denominator = m_passedDistanceOnRouteMeters + m_route->GetTotalDistanceMeters();
  if (denominator == 0.0)
    return 0;

  double const percent =
      100.0 * (m_passedDistanceOnRouteMeters + m_route->GetCurrentDistanceFromBeginMeters()) / denominator;
  if (percent - m_lastCompletionPercent > kCompletionPercentAccuracy)
    m_lastCompletionPercent = percent;
  return percent;
}

void RoutingSession::PassCheckpoints()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  while (!m_checkpoints.IsFinished() && m_route->IsSubroutePassed(m_checkpoints.GetPassedIdx()))
  {
    m_route->PassNextSubroute();
    // Keep the active RouteBase in m_lastResult in sync so a later RouteCall (e.g. drape engine
    // reinit) doesn't re-render already-passed subroutes via InsertSingleRoute's
    // route.GetCurrentSubrouteIdx() loop start.
    if (m_lastResult)
    {
      CHECK(m_lastResult->IsValid(), ());
      m_lastResult->GetActive().SetCurrentSubrouteIdx(m_route->GetCurrentSubrouteIdx());
    }

    m_checkpoints.PassNextPoint();
    LOG(LINFO, ("Pass checkpoint, ", m_checkpoints));
    if (m_checkpointCallback)
      m_checkpointCallback(m_checkpoints.GetPassedIdx());
  }
}

std::string RoutingSession::GenerateTrackApproachNotification()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (m_pendingTrackNotification != TrackNotification::Approach)
    return {};
  m_pendingTrackNotification = TrackNotification::None;
  ASSERT(m_isFollowing && IsTrackRoute() && m_turnNotificationsMgr.IsEnabled(), ());
  auto text = m_turnNotificationsMgr.GenerateTrackApproachText();
  ASSERT(!text.empty(), ());
  return text;
}

void RoutingSession::GenerateNotifications(std::vector<std::string> & notifications, bool announceStreets)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  notifications.clear();

  auto const trackNotification = std::exchange(m_pendingTrackNotification, TrackNotification::None);
  if (trackNotification != TrackNotification::None)
  {
    ASSERT(m_isFollowing && IsTrackRoute() && m_turnNotificationsMgr.IsEnabled(), ());
    auto text = trackNotification == TrackNotification::Approach ? m_turnNotificationsMgr.GenerateTrackApproachText()
                                                                 : m_turnNotificationsMgr.GenerateOffTrackText();
    ASSERT(!text.empty(), ());
    notifications.emplace_back(std::move(text));
    return;
  }
  // Geometric rebuilds keep following the track rather than calculating a new road route.
  if (!IsTrackRoute() && std::exchange(m_recalculationAnnouncementPending, false))
  {
    notifications.emplace_back(m_turnNotificationsMgr.GenerateRecalculatingText());
    return;
  }

  // Off-track metrics remain available, but turn guidance waits for a rejoin.
  if (!m_routingSettings.m_soundDirection || !IsRouteValid() || !IsNavigable() || IsOffTrack())
    return;

  // Generate turns notifications.
  std::vector<turns::TurnItemDist> turns;
  if (m_route->GetNextTurns(turns))
  {
    RouteSegment::RoadNameInfo nextStreetInfo;

    // only populate nextStreetInfo if TtsStreetNames is enabled
    if (announceStreets)
      m_route->GetNextTurnStreetName(nextStreetInfo);

    m_turnNotificationsMgr.GenerateTurnNotifications(turns, notifications, nextStreetInfo);
  }

  m_speedCameraManager.GenerateNotifications(notifications);

  // Log turn notifications TTS
  for (auto const & n : notifications)
    LOG(LDEBUG, ("TTS:", n));
}

void RoutingSession::AssignRoute(std::shared_ptr<RoutesResult> const & result, RouterResultCode e)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  if (e != RouterResultCode::NoError || !result || !result->IsValid())
  {
    // Route building was not success. If the former route is valid let's continue moving along it.
    // If not, let's set corresponding state.
    if (!IsRouteValid())
      SetState(SessionState::NoValidRoute);
    else if (m_isFollowing && m_state == SessionState::RouteRebuilding && !IsTrackRoute())
      OnRebuildFailed();
    else if (!IsFinished())
      SetState(SessionState::OnRoute);
    return;
  }

  // Promote the active alternative (RouteBase) to a followed Route.
  auto route = std::make_shared<Route>(result->GetActive());
  // A rebuild can finish after a rejoin; an off-track rebuild needs a fresh approach.
  if (m_isFollowing && m_reachedFollowedTrack && IsTrackRoute() && route->IsTrack())
    route->CopyTrackMatchingState(*m_route);

  RemoveRoute();
  SetState(SessionState::RouteNotStarted);
  m_lastCompletionPercent = 0;

  m_checkpoints.SetPointFrom(route->GetPoly().Front());
  route->SetRoutingSettings(m_routingSettings);
  m_route = route;
  // Navigation may have matched a rejoin on the retained route during calculation.
  m_reachedFollowedTrack = m_reachedFollowedTrack && IsTrackRoute();

  m_lastResult = result;

  m_speedCameraManager.Reset();
  m_speedCameraManager.SetRoute(m_route);
}

bool RoutingSession::SwapActiveAlternative(size_t idx)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (!m_lastResult || idx >= m_lastResult->m_routes.size() || idx == m_lastResult->m_activeIdx)
    return false;

  // Validate the cache generation before changing the GUI-owned selection.
  if (!m_router || !m_router->SwapAltRouteToActive(m_lastResult->m_routesId))
    return false;

  m_lastResult->m_activeIdx = idx;
  // Promote the newly-active RouteBase to a followed Route, preserving the session's routing settings.
  auto route = std::make_shared<Route>(m_lastResult->GetActive());
  route->SetRoutingSettings(m_routingSettings);
  m_route = route;

  // Reset all per-route state tied to the previous active's geometry so the new alternative
  // starts with a clean follow/match/notify pipeline. Mirrors RemoveRoute() + AssignRoute()
  // for the bits that matter when m_lastResult itself is reused.
  m_lastDistance = 0.0;
  m_moveAwayCounter = 0;
  m_retryDistanceM = 0;
  m_lastCompletionPercent = 0;
  m_passedDistanceOnRouteMeters = 0.0;
  m_turnNotificationsMgr.Reset();
  ResetTrackGuidance();
  m_checkpoints.SetPointFrom(m_route->GetPoly().Front());

  m_speedCameraManager.Reset();
  m_speedCameraManager.SetRoute(m_route);
  return true;
}

void RoutingSession::AssignRouteForTesting(Route && route, RouterResultCode e)
{
  auto result = std::make_shared<RoutesResult>();
  if (route.IsValid())
    result->m_routes.emplace_back(std::move(static_cast<RouteBase &>(route)));
  AssignRoute(result, e);
}

void RoutingSession::SetRouter(std::unique_ptr<IRouter> && router, std::unique_ptr<AbsentRegionsFinder> && finder)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(m_router != nullptr, ());
  Reset();
  m_router->SetRouter(std::move(router), std::move(finder));
}

void RoutingSession::MatchLocationToRoadGraph(location::GpsInfo & location)
{
  auto const locationMerc = mercator::FromLatLon(location.m_latitude, location.m_longitude);
  double const radius = m_routingSettings.m_matchingThresholdM;

  m2::PointD const direction = m_positionAccumulator.GetDirection();

  static auto constexpr kEps = 1e-5;
  if (AlmostEqualAbs(direction, m2::PointD::Zero(), kEps))
    return;

  EdgeProj proj;
  if (!m_router->FindClosestProjectionToRoad(locationMerc, direction, radius, proj))
  {
    m_projectedToRoadGraph = false;
    return;
  }

  // First matching to the same road. We pull coordinates and angle on the following matchings.
  if (!m_projectedToRoadGraph)
  {
    m_projectedToRoadGraph = true;
    m_proj = proj;
    return;
  }

  if (m_proj.m_edge.GetFeatureId() == proj.m_edge.GetFeatureId())
  {
    if (m_routingSettings.m_matchRoute)
    {
      if (!AlmostEqualAbs(m_proj.m_point, proj.m_point, kEps))
        location.m_bearing = location::AngleToBearing(math::RadToDeg(ang::AngleTo(m_proj.m_point, proj.m_point)));
    }

    location.m_latitude = mercator::YToLat(proj.m_point.y);
    location.m_longitude = mercator::XToLon(proj.m_point.x);
  }
  else
  {
    m_projectedToRoadGraph = false;
  }

  m_proj = proj;
}

bool RoutingSession::MatchLocationToRoute(location::GpsInfo & location, location::RouteMatchingInfo & routeMatchingInfo)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (!IsOnRoute())
    return true;

  ASSERT(m_route, ());

  bool const matchedToRoute = m_route->MatchLocationToRoute(location, routeMatchingInfo);
  if (matchedToRoute)
    m_projectedToRoadGraph = false;

  return matchedToRoute;
}

traffic::SpeedGroup RoutingSession::MatchTraffic(location::RouteMatchingInfo const & routeMatchingInfo) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (!routeMatchingInfo.IsMatched() || !m_route)
    return SpeedGroup::Unknown;

  size_t const index = routeMatchingInfo.GetIndexInRoute();

  return m_route->GetTraffic(index);
}

bool RoutingSession::DisableFollowMode()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  LOG(LINFO, ("Routing disables a following mode. SessionState: ", m_state));
  if (m_state == SessionState::RouteNotStarted || m_state == SessionState::OnRoute)
  {
    SetState(SessionState::RouteNoFollowing);
    m_isFollowing = false;
    ResetTrackGuidance();
    return true;
  }
  return false;
}

bool RoutingSession::EnableFollowMode()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  LOG(LINFO, ("Routing enables a following mode. SessionState: ", m_state));
  if (m_state == SessionState::RouteNotStarted || m_state == SessionState::OnRoute)
  {
    if (!m_isFollowing && IsTrackRoute() && !m_reachedFollowedTrack)
    {
      // Starting within the entry corridor confirms reach without waiting for another GPS fix.
      double const distanceToTrack =
          *m_route->GetTrackStartDistanceMeters() - m_route->GetCurrentDistanceFromBeginMeters();
      if (distanceToTrack <= m_routingSettings.m_matchingThresholdM)
        m_reachedFollowedTrack = true;
      else if (m_turnNotificationsMgr.IsEnabled())
        m_pendingTrackNotification = TrackNotification::Approach;
    }
    SetState(SessionState::OnRoute);
    m_isFollowing = true;
  }
  return m_isFollowing;
}

void RoutingSession::SetRoutingSettings(RoutingSettings const & routingSettings)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_routingSettings = routingSettings;
}

void RoutingSession::SetRoutingCallbacks(ReadyCallback const & buildReadyCallback,
                                         ReadyCallback const & rebuildReadyCallback,
                                         NeedMoreMapsCallback const & needMoreMapsCallback,
                                         RemoveRouteCallback const & removeRouteCallback)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_buildReadyCallback = buildReadyCallback;
  m_rebuildReadyCallback = rebuildReadyCallback;
  m_needMoreMapsCallback = needMoreMapsCallback;
  m_removeRouteCallback = removeRouteCallback;
}

void RoutingSession::SetSpeedCamShowCallback(SpeedCameraShowCallback && callback)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_speedCameraManager.SetSpeedCamShowCallback(std::move(callback));
}

void RoutingSession::SetSpeedCamClearCallback(SpeedCameraClearCallback && callback)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_speedCameraManager.SetSpeedCamClearCallback(std::move(callback));
}

void RoutingSession::SetProgressCallback(ProgressCallback const & progressCallback)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_progressCallback = progressCallback;
}

void RoutingSession::SetCheckpointCallback(CheckpointCallback const & checkpointCallback)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_checkpointCallback = checkpointCallback;
}

void RoutingSession::SetChangeSessionStateCallback(ChangeSessionStateCallback const & changeSessionStateCallback)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_changeSessionStateCallback = changeSessionStateCallback;
}

void RoutingSession::SetOnNewTurnCallback(OnNewTurn const & onNewTurn)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_onNewTurn = onNewTurn;
}

void RoutingSession::SetUserCurrentPosition(m2::PointD const & position)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  m_userCurrentPosition = position;
  m_userCurrentPositionValid = true;
}

void RoutingSession::PushPositionAccumulator(m2::PointD const & position)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  m_positionAccumulator.PushNextPoint(position);
}
void RoutingSession::ClearPositionAccumulator()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());

  m_positionAccumulator.Clear();
}

void RoutingSession::EnableTurnNotifications(bool enable)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_turnNotificationsMgr.Enable(enable);
  if (!enable)
    m_pendingTrackNotification = TrackNotification::None;
}

bool RoutingSession::AreTurnNotificationsEnabled() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_turnNotificationsMgr.IsEnabled();
}

void RoutingSession::SetTurnNotificationsUnits(measurement_utils::Units const units)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_turnNotificationsMgr.SetLengthUnits(units);
}

void RoutingSession::SetTurnNotificationsLocale(std::string const & locale)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  LOG(LINFO, ("The language for turn notifications is", locale));
  m_turnNotificationsMgr.SetLocale(locale);
}

std::string RoutingSession::GetTurnNotificationsLocale() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_turnNotificationsMgr.GetLocale();
}

void RoutingSession::RouteCall(RouteCallback const & callback) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  // May be nullptr after RoutingManager::SetDrapeEngine (restoring OGL context?).
  if (m_lastResult)
    callback(*m_lastResult);
}

void RoutingSession::EmitCloseRoutingEvent() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(m_route && m_route->IsValid(), ());
}

Route const * RoutingSession::GetRoute() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_route.get();
}

bool RoutingSession::IsRouteId(uint64_t routeId) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_lastResult && m_lastResult->m_routesId == routeId;
}

bool RoutingSession::IsRouteValid() const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  return m_route && m_route->IsValid();
}

bool RoutingSession::GetRouteJunctionPoints(RouteJunctions & routeJunctionPoints) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (!IsRouteValid())
    return false;

  routeJunctionPoints.reserve(m_route->GetRouteSegments().size() + 1);
  m_route->ForEachPoint([&](geometry::PointWithAltitude const & point) { routeJunctionPoints.push_back(point); });

  return true;
}

void RoutingSession::OnTrafficInfoClear()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  Clear();
  RebuildRouteOnTrafficUpdate();
}

void RoutingSession::OnTrafficInfoAdded(TrafficInfo && info)
{
  TrafficInfo::Coloring const & fullColoring = info.GetColoring();
  auto coloring = std::make_shared<TrafficInfo::Coloring>();
  for (auto const & kv : fullColoring)
  {
    ASSERT_NOT_EQUAL(kv.second, SpeedGroup::Unknown, ());
    coloring->insert(kv);
  }

  // Note. |coloring| should not be used after this call on gui thread.
  auto const mwmId = info.GetMwmId();
  GetPlatform().RunTask(Platform::Thread::Gui, [this, mwmId, coloring]()
  {
    Set(mwmId, coloring);
    RebuildRouteOnTrafficUpdate();
  });
}

void RoutingSession::OnTrafficInfoRemoved(MwmSet::MwmId const & mwmId)
{
  GetPlatform().RunTask(Platform::Thread::Gui, [this, mwmId]()
  {
    CHECK_THREAD_CHECKER(m_threadChecker, ());
    Remove(mwmId);
    RebuildRouteOnTrafficUpdate();
  });
}

void RoutingSession::CopyTraffic(traffic::AllMwmTrafficInfo & trafficColoring) const
{
  TrafficCache::CopyTraffic(trafficColoring);
}

void RoutingSession::SetLocaleWithJsonForTesting(std::string const & json, std::string const & locale)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_turnNotificationsMgr.SetLocaleWithJsonForTesting(json, locale);
}

std::string DebugPrint(SessionState state)
{
  switch (state)
  {
  case SessionState::NoValidRoute: return "NoValidRoute";
  case SessionState::RouteBuilding: return "RouteBuilding";
  case SessionState::RouteNotStarted: return "RouteNotStarted";
  case SessionState::OnRoute: return "OnRoute";
  case SessionState::RouteNeedRebuild: return "RouteNeedRebuild";
  case SessionState::RouteFinished: return "RouteFinished";
  case SessionState::RouteNoFollowing: return "RouteNoFollowing";
  case SessionState::RouteRebuilding: return "RouteRebuilding";
  case SessionState::RouteRebuildFailed: return "RouteRebuildFailed";
  }
  UNREACHABLE();
}
}  // namespace routing
