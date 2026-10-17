#include "routing_manager.hpp"

#include "map/road_warning_spans.hpp"
#include "map/routing_mark.hpp"
#include "map/track.hpp"

#include "routing/absent_regions_finder.hpp"
#include "routing/checkpoint_predictor.hpp"
#include "routing/index_router.hpp"
#include "routing/route.hpp"
#include "routing/routing_callbacks.hpp"
#include "routing/routing_options.hpp"
#include "routing/ruler_router.hpp"
#include "routing/speed_camera.hpp"
#include "routing/track_router.hpp"

#include "storage/country_info_getter.hpp"
#include "storage/routing_helpers.hpp"

#include "indexer/classificator.hpp"
#include "indexer/data_source.hpp"
#include "indexer/ftypes_matcher.hpp"

#include "drape_frontend/drape_engine.hpp"
#include "drape_frontend/visual_params.hpp"

#include "routing_common/num_mwm_id.hpp"

#include "platform/country_file.hpp"
#include "platform/distance.hpp"
#include "platform/duration.hpp"
#include "platform/platform.hpp"
#include "platform/safe_callback.hpp"

#include "geometry/algorithm.hpp"
#include "geometry/mercator.hpp"
#include "geometry/parametrized_segment.hpp"

#include "coding/file_writer.hpp"

#include "base/logging.hpp"
#include "base/scope_guard.hpp"
#include "base/small_map.hpp"
#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <glaze/json.hpp>

#include <algorithm>
#include <bitset>
#include <map>
#include <utility>

using namespace routing;

namespace route_points_json
{
struct RoutePointJson
{
  int type = 0;
  std::string title;
  std::string subtitle;
  std::string approvedCallback;
  double x = 0.0;
  double y = 0.0;
  bool replaceWithMyPosition = false;
};

RoutePointJson ToRoutePointJson(RouteMarkData const & data)
{
  return {.type = static_cast<int>(data.m_pointType),
          .title = data.m_title,
          .subtitle = data.m_subTitle,
          .approvedCallback = data.m_callback,
          .x = data.m_position.x,
          .y = data.m_position.y,
          .replaceWithMyPosition = data.m_replaceWithMyPositionAfterRestart};
}

RouteMarkData ToRouteMarkData(RoutePointJson const & point)
{
  RouteMarkData data;
  data.m_pointType = static_cast<RouteMarkType>(point.type);
  data.m_title = point.title;
  data.m_subTitle = point.subtitle;
  data.m_callback = point.approvedCallback;
  data.m_position = {point.x, point.y};
  data.m_replaceWithMyPositionAfterRestart = point.replaceWithMyPosition;
  return data;
}
}  // namespace route_points_json

namespace
{
std::string_view constexpr kRouterTypeKey = "router";

double constexpr kRouteScaleMultiplier = 1.5;

std::string const kRoutePointsFile = "route_points.dat";

uint32_t constexpr kInvalidTransactionId = 0;

void FillTurnsDistancesForRendering(std::vector<RouteSegment> const & segments, double baseDistance,
                                    std::vector<double> & turns)
{
  using namespace routing::turns;
  turns.clear();
  turns.reserve(segments.size());
  for (auto const & s : segments)
  {
    auto const & t = s.GetTurn();
    CHECK_NOT_EQUAL(t.m_turn, CarDirection::Count, ());
    // We do not render some of the turn directions.
    if (t.m_turn == CarDirection::None || t.m_turn == CarDirection::StartAtEndOfStreet ||
        t.m_turn == CarDirection::StayOnRoundAbout || t.m_turn == CarDirection::ReachedYourDestination)
    {
      continue;
    }
    turns.push_back(s.GetDistFromBeginningMerc() - baseDistance);
  }
}

void FillTrafficForRendering(std::vector<RouteSegment> const & segments, std::vector<traffic::SpeedGroup> & traffic)
{
  traffic.clear();
  traffic.reserve(segments.size());
  for (auto const & s : segments)
    traffic.push_back(s.GetTraffic());
}

// Preview tracking can mark a stop passed before the user moves it to a new leg.
void SetPreviewPosition(RouteMarkPoint & point, size_t index, size_t count)
{
  if (index == 0)
    point.SetRoutePointFullType(RouteMarkType::Start, 0);
  else if (index + 1 == count)
    point.SetRoutePointFullType(RouteMarkType::Finish, 0);
  else
    point.SetRoutePointFullType(RouteMarkType::Intermediate, index - 1);

  point.SetPassed(false);
  point.SetIsVisible(!point.IsMyPosition());
}

RouteMarkData GetLastPassedPoint(BookmarkManager * bmManager, std::vector<RouteMarkData> const & points)
{
  ASSERT_GREATER_OR_EQUAL(points.size(), 2, ());
  ASSERT(points[0].m_pointType == RouteMarkType::Start, ());
  RouteMarkData data = points[0];

  for (int i = static_cast<int>(points.size()) - 1; i >= 0; i--)
  {
    if (points[i].m_isPassed)
    {
      data = points[i];
      break;
    }
  }

  // Last passed point will be considered as start point.
  data.m_pointType = RouteMarkType::Start;
  data.m_intermediateIndex = 0;
  data.m_callback.clear();
  if (data.m_isMyPosition)
  {
    data.m_position = bmManager->MyPositionMark().GetPivot();
    data.m_isMyPosition = false;
    data.m_replaceWithMyPositionAfterRestart = true;
  }

  return data;
}

std::string SerializeRoutePoints(std::vector<RouteMarkData> const & points)
{
  ASSERT_GREATER_OR_EQUAL(points.size(), 2, ());
  std::vector<route_points_json::RoutePointJson> pointsJson;
  pointsJson.reserve(points.size());
  for (auto const & p : points)
    pointsJson.push_back(route_points_json::ToRoutePointJson(p));

  std::string buffer;
  if (auto const error = glz::write_json(pointsJson, buffer); error)
    MYTHROW(RootException, (glz::format_error(error)));
  return buffer;
}

std::vector<RouteMarkData> DeserializeRoutePoints(std::string const & data)
{
  std::vector<route_points_json::RoutePointJson> pointsJson;
  glz::opts constexpr opts{.error_on_unknown_keys = false, .error_on_missing_keys = false};
  if (auto const error = glz::read<opts>(pointsJson, data); error || pointsJson.empty())
    return {};

  std::vector<RouteMarkData> result;
  result.reserve(pointsJson.size());
  for (auto const & pointJson : pointsJson)
  {
    auto point = route_points_json::ToRouteMarkData(pointJson);
    if (point.m_position.EqualDxDy(m2::PointD::Zero(), mercator::kPointEqualityEps))
      continue;

    result.push_back(std::move(point));
  }

  if (result.size() < 2)
    return {};

  return result;
}

class TrackRouteMark : public RouteMarkPoint
{
public:
  explicit TrackRouteMark(m2::PointD const & point) : RouteMarkPoint(point, TRACK_ROUTE) {}
};

// The router type a track is followed (and its route rendered) as.
RouterType GetFollowTrackRouterType(RouterType routerType)
{
  switch (routerType)
  {
  case RouterType::Vehicle:
  case RouterType::Bicycle:
  case RouterType::Pedestrian: return routerType;
  case RouterType::Transit:
  case RouterType::Ruler: return RouterType::Pedestrian;
  case RouterType::Count: break;
  }
  UNREACHABLE();
}

// Maps a barrier point-feature classificator type (stored in routing::Route::GetWarnings) to a UI
// warning mark type. Mirrors ftypes::IsWayChecker; this is the single place to extend when adding
// a new barrier warning kind.
class BarrierWarningChecker : public ftypes::BaseChecker
{
public:
  BarrierWarningChecker()
  {
    Classificator const & c = classif();
    std::pair<char const *, RoadWarningMarkType> const types[] = {
        {"gate", RoadWarningMarkType::Gate},
        {"lift_gate", RoadWarningMarkType::LiftGate},
    };

    m_marks.Reserve(std::size(types));
    for (auto const & e : types)
    {
      uint32_t const type = c.GetTypeByPath({"barrier", e.first});
      m_types.push_back(type);
      m_marks.Insert(type, e.second);
    }
    m_marks.FinishBuilding();
  }

  DECLARE_CHECKER_INSTANCE(BarrierWarningChecker);

  /// @returns RoadWarningMarkType::Count if |type| is not a known barrier warning.
  RoadWarningMarkType GetWarningType(uint32_t type) const
  {
    if (auto const * res = m_marks.Find(ftype::Trunc(type, 2)))
      return *res;
    return RoadWarningMarkType::Count;
  }

private:
  base::SmallMap<uint32_t, RoadWarningMarkType> m_marks;
};

drape_ptr<df::Subroute> CreateDrapeSubroute(std::vector<RouteSegment> const & segments, m2::PointD const & startPt,
                                            double baseDistance, double baseDepth, routing::RouterType routerType,
                                            bool isGeometric, double approachMerc)
{
  auto subroute = make_unique_dp<df::Subroute>();
  subroute->m_baseDistance = baseDistance;
  subroute->m_baseDepthIndex = baseDepth;

  auto constexpr kBias = 1.0;

  if (routerType == RouterType::Transit)
  {
    subroute->m_headFakeDistance = -kBias;
    subroute->m_tailFakeDistance = kBias;
    subroute->m_polyline.Add(startPt);
    return subroute;
  }

  std::vector<m2::PointD> points;
  points.reserve(segments.size() + 1);
  points.push_back(startPt);
  for (auto const & s : segments)
    points.push_back(s.GetJunction().GetPoint());

  if (points.size() < 2)
  {
    LOG(LWARNING, ("Invalid subroute. Points number =", points.size()));
    return nullptr;
  }

  // Geometry-only routes use real-segment styling; ordinary connectors keep their fake-edge style.
  if (isGeometric)
  {
    // Only the straight approach uses the off-road connector color.
    subroute->m_headFakeDistance = approachMerc > 0.0 ? approachMerc : -kBias;
    subroute->m_tailFakeDistance = segments.back().GetDistFromBeginningMerc() - baseDistance + kBias;
    subroute->m_polyline = m2::PolylineD(std::move(points));
    return subroute;
  }

  // We support visualization of fake edges only in the head and in the tail of subroute.
  auto constexpr kInvalidId = std::numeric_limits<size_t>::max();
  auto firstReal = kInvalidId;
  auto lastReal = kInvalidId;
  for (size_t i = 0; i < segments.size(); ++i)
  {
    if (!segments[i].GetSegment().IsRealSegment())
      continue;

    if (firstReal == kInvalidId)
      firstReal = i;
    lastReal = i;
  }

  if (firstReal == kInvalidId)
  {
    // All segments are fake.
    subroute->m_headFakeDistance = 0.0;
    subroute->m_tailFakeDistance = 0.0;
  }
  else
  {
    auto constexpr kEps = 1e-5;

    // To prevent visual artefacts, in the case when all head segments are real
    // m_headFakeDistance must be less than 0.0.
    auto const headLen = (firstReal > 0) ? segments[firstReal - 1].GetDistFromBeginningMerc() - baseDistance : 0.0;
    if (AlmostEqualAbs(headLen, 0.0, kEps))
      subroute->m_headFakeDistance = -kBias;
    else
      subroute->m_headFakeDistance = headLen;

    // To prevent visual artefacts, in the case when all tail segments are real
    // m_tailFakeDistance must be greater than the length of the subroute.
    auto const subrouteLen = segments.back().GetDistFromBeginningMerc() - baseDistance;
    auto const tailLen = segments[lastReal].GetDistFromBeginningMerc() - baseDistance;
    if (AlmostEqualAbs(tailLen, subrouteLen, kEps))
      subroute->m_tailFakeDistance = subrouteLen + kBias;
    else
      subroute->m_tailFakeDistance = tailLen;
  }

  subroute->m_polyline = m2::PolylineD(std::move(points));
  return subroute;
}
}  // namespace

std::string DebugPrint(FollowTrackResult result)
{
  switch (result)
  {
  case FollowTrackResult::Ok: return "Ok";
  case FollowTrackResult::NoTrack: return "NoTrack";
  case FollowTrackResult::Busy: return "Busy";
  case FollowTrackResult::InvalidSelection: return "InvalidSelection";
  case FollowTrackResult::NoRemainingGeometry: return "NoRemainingGeometry";
  }
  UNREACHABLE();
}

RoutingManager::RoutingManager(Callbacks && callbacks, Delegate & delegate)
  : m_callbacks(std::move(callbacks))
  , m_delegate(delegate)
  , m_extrapolator([this](location::GpsInfo const & gpsInfo) { this->OnExtrapolatedLocationUpdate(gpsInfo); })
{
  m_routingSession.Init(
#ifdef SHOW_ROUTE_DEBUG_MARKS
      [this](m2::PointD const & pt)
  {
    if (m_bmManager == nullptr)
      return;
    auto editSession = m_bmManager->GetEditSession();
    editSession.SetIsVisible(UserMark::Type::DEBUG_MARK, true);
    editSession.CreateUserMark<DebugMarkPoint>(pt);
  }
#else
      nullptr
#endif
  );

  m_routingSession.SetRoutingCallbacks([this](RoutesResult const & result, RouterResultCode code)
  { OnBuildRouteReady(result, code); }, [this](RoutesResult const & result, RouterResultCode code)
  { OnRebuildRouteReady(result, code); }, [this](uint64_t routeId, storage::CountriesSet const & absentCountries)
  { OnNeedMoreMaps(routeId, absentCountries); }, [this](RouterResultCode code) { OnRemoveRoute(code); });

  m_routingSession.SetChangeSessionStateCallback([this](SessionState, SessionState state)
  {
    if (state == SessionState::RouteBuilding || state == SessionState::RouteRebuilding)
      ClearAlternativeRoutes();
  });

  m_routingSession.SetCheckpointCallback([this](size_t passedCheckpointIdx)
  {
    CHECK_GREATER(passedCheckpointIdx, 0, ());
    if (IsFollowingTrack())
    {
      HideTrackRouteMark(passedCheckpointIdx);
      return;
    }
    size_t const pointsCount = GetRoutePointsCount();
    // Raw point edits leave the followed session active until the caller rebuilds.
    // A removed checkpoint must not mark or save the edited itinerary.
    if (passedCheckpointIdx >= pointsCount)
      return;
    if (passedCheckpointIdx + 1 == pointsCount)
      OnRoutePointPassed(RouteMarkType::Finish, 0);
    else
      OnRoutePointPassed(RouteMarkType::Intermediate, passedCheckpointIdx - 1);
  });

  m_routingSession.SetSpeedCamShowCallback([this](m2::PointD const & point, double cameraSpeedKmPH)
  {
    GetPlatform().RunTask(Platform::Thread::Gui, [this, point, cameraSpeedKmPH]()
    {
      if (m_routeSpeedCamShowCallback)
        m_routeSpeedCamShowCallback(point, cameraSpeedKmPH);

      auto editSession = m_bmManager->GetEditSession();
      auto mark = editSession.CreateUserMark<SpeedCameraMark>(point);

      mark->SetIndex(0);
      if (cameraSpeedKmPH == SpeedCameraOnRoute::kNoSpeedInfo)
        return;

      double speed = cameraSpeedKmPH;
      if (measurement_utils::GetMeasurementUnits() == measurement_utils::Units::Imperial)
        speed = measurement_utils::KmphToMiph(cameraSpeedKmPH);

      mark->SetTitle(strings::to_string(static_cast<int>(speed + 0.5)));
    });
  });

  m_routingSession.SetSpeedCamClearCallback([this]()
  {
    GetPlatform().RunTask(Platform::Thread::Gui, [this]()
    {
      m_bmManager->GetEditSession().ClearGroup(UserMark::Type::SPEED_CAM);
      if (m_routeSpeedCamsClearCallback)
        m_routeSpeedCamsClearCallback();
    });
  });
}

void RoutingManager::SetBookmarkManager(BookmarkManager * bmManager)
{
  m_bmManager = bmManager;
}

void RoutingManager::SetTransitManager(TransitReadManager * transitManager)
{
  m_transitReadManager = transitManager;
}

void RoutingManager::OnBuildRouteReady(RoutesResult const & result, RouterResultCode code)
{
  // @TODO(bykoianko) Remove |code| from callback signature.
  CHECK_EQUAL(code, RouterResultCode::NoError, ());
  bool const fitToViewport = std::exchange(m_fitRouteToViewport, false);
  HidePreviewSegments();

  auto const hasWarnings = InsertRoute(result);

  bool const followsTrack = IsFollowingTrack();
  bool keepViewport = false;
  if (followsTrack)
    keepViewport = std::exchange(m_followSession->m_keepViewport, false);
  if (!keepViewport)
    m_drapeEngine.SafeCall(&df::DrapeEngine::StopLocationFollow);

  // Validate route (in case of bicycle routing it can be invalid).
  ASSERT(result.IsValid(), ());
  auto const & active = result.GetActive();

  // Show the whole track or imported itinerary. Manual road-stop edits keep their local view.
  if (active.IsValid() && !keepViewport &&
      (followsTrack ||
       (m_currentRouterType != routing::RouterType::Ruler && (fitToViewport || active.GetSubrouteCount() < 2))))
  {
    m2::RectD routeRect = active.GetLimitRect();
    routeRect.Scale(kRouteScaleMultiplier);
    m_drapeEngine.SafeCall(&df::DrapeEngine::SetModelViewRect, routeRect, true /* applyRotation */, -1 /* zoom */,
                           true /* isAnim */, true /* useVisibleViewport */);
  }

  if (followsTrack && std::exchange(m_followSession->m_startWhenReady, false))
  {
    FollowRoute();
    // A fresh fix can require another approach build before the requested Start is ready.
    if (IsRouteBuilding())
      return;
  }
  CallRouteBuilded(hasWarnings ? RouterResultCode::HasWarnings : code, storage::CountriesSet());
}

void RoutingManager::OnRebuildRouteReady(RoutesResult const & result, RouterResultCode code)
{
  HidePreviewSegments();

  if (code != RouterResultCode::NoError)
    return;

  auto const hasWarnings = InsertRoute(result);
  CallRouteBuilded(hasWarnings ? RouterResultCode::HasWarnings : code, storage::CountriesSet());
}

void RoutingManager::OnNeedMoreMaps(uint64_t routeId, storage::CountriesSet const & absentCountries)
{
  // No need to inform user about maps needed for the route if the method is called
  // when RoutingSession contains a new route.
  if (m_routingSession.IsRouteValid() && !m_routingSession.IsRouteId(routeId))
    return;

  HidePreviewSegments();
  CallRouteBuilded(RouterResultCode::NeedMoreMaps, absentCountries);
}

void RoutingManager::OnRemoveRoute(routing::RouterResultCode code)
{
  if (m_followSession)
    m_followSession->m_startWhenReady = false;
  m_fitRouteToViewport = false;
  HidePreviewSegments();
  RemoveRoute(true /* deactivateFollowing */);
  CallRouteBuilded(code, storage::CountriesSet());
}

void RoutingManager::OnRoutePointPassed(RouteMarkType type, size_t intermediateIndex)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(m_bmManager != nullptr, ());
  RoutePointsLayout routePoints(*m_bmManager);
  std::string callback;
  if (auto const * point = routePoints.GetRoutePoint(type, intermediateIndex); point != nullptr && !point->IsPassed())
  {
    // Preview tracking can pass checkpoints too, but must not launch another app.
    if (m_routingSession.IsFollowing())
      callback = point->GetMarkData().m_callback;
  }
  routePoints.PassRoutePoint(type, intermediateIndex);

  if (type == RouteMarkType::Finish)
    RemoveRoute(false /* deactivateFollowing */);

  SaveRoutePoints();
  if (!callback.empty())
    m_reachedRoutePointCallbacks.push_back(std::move(callback));
}

void RoutingManager::OnLocationUpdate(location::GpsInfo const & info)
{
  m_extrapolator.OnLocationUpdate(info);
}

void RoutingManager::OnLocationLost()
{
  m_extrapolator.Reset();
  m_gpsInfoCache.reset();
  FinishPositionWait(RouterResultCode::NoCurrentPosition);
}

std::optional<m2::PointD> RoutingManager::GetLatestGpsPosition() const
{
  auto const fix = m_extrapolator.GetLastGpsInfo();
  if (!fix.IsValid())
    return std::nullopt;
  return mercator::FromLatLon(fix.GetLatLon());
}

RouterType RoutingManager::GetBestRouter(m2::PointD const & startPoint, m2::PointD const & finalPoint) const
{
  // todo Implement something more sophisticated here (or delete the method).
  return GetLastUsedRouter();
}

RouterType RoutingManager::GetLastUsedRouter() const
{
  std::string routerTypeStr;
  settings::TryGet(kRouterTypeKey, routerTypeStr);
  return FromString(routerTypeStr);
}

void RoutingManager::Init(std::shared_ptr<routing::NumMwmIds> ptr)
{
  m_numMwmIDs = std::move(ptr);
  m_numMwmTree = MakeNumMwmTree(*m_numMwmIDs, m_callbacks.m_countryInfoGetter());

  SetRouterImpl(GetLastUsedRouter());
}

void RoutingManager::SetRouterImpl(RouterType type)
{
  // Ruler has no road profile and uses Transit session settings.
  VehicleType const vehicleType = RoutingOptions::GetVehicleType(type).value_or(VehicleType::Transit);

  bool const loadAltitudes = vehicleType != VehicleType::Car;

  std::unique_ptr<IRouter> router;
  std::unique_ptr<AbsentRegionsFinder> absentFinder;

  if (type == RouterType::Ruler)
    router = std::make_unique<RulerRouter>();
  else
  {
    auto & dataSource = m_callbacks.m_dataSourceGetter();

    auto const countryFileGetter = [this](m2::PointD const & p)
    { return m_callbacks.m_countryInfoGetter().GetRegionCountryId(p); };

    auto const localFileChecker = [this, &dataSource](std::string const & countryFile)
    {
      MwmSet::MwmId mwmId = dataSource.GetMwmIdByCountryFile(platform::CountryFile(countryFile));
      if (!mwmId.IsAlive())
      {
        /// @todo Temporary hack, works only for splitted regions.
        /// Should delegate "old" (outdated) countries check to the Framework.
        platform::CountryFile parent(m_callbacks.m_countryParentNameGetterFn(countryFile));
        if (!parent.IsEmpty())
          mwmId = dataSource.GetMwmIdByCountryFile(parent);
      }

      return mwmId.IsAlive();
    };

    auto const getMwmRectByName = [this](std::string const & countryId)
    { return m_callbacks.m_countryInfoGetter().GetLimitRectForLeaf(countryId); };

    router = std::make_unique<IndexRouter>(vehicleType, loadAltitudes, m_callbacks.m_countryParentNameGetterFn,
                                           countryFileGetter, getMwmRectByName, m_numMwmIDs, m_numMwmTree,
                                           m_routingSession, dataSource);
    absentFinder = std::make_unique<AbsentRegionsFinder>(countryFileGetter, localFileChecker, m_numMwmIDs, dataSource);
  }

  m_routingSession.SetRoutingSettings(GetRoutingSettings(vehicleType));
  m_routingSession.SetRouter(std::move(router), std::move(absentFinder));
  m_currentRouterType = type;
}

void RoutingManager::RemoveRoute(bool deactivateFollowing)
{
  GetPlatform().RunTask(Platform::Thread::Gui, [this, deactivateFollowing]()
  {
    {
      auto es = m_bmManager->GetEditSession();
      es.ClearGroup(UserMark::Type::TRANSIT);
      es.ClearGroup(UserMark::Type::SPEED_CAM);
      es.ClearGroup(UserMark::Type::ROAD_WARNING);
      es.ClearGroup(UserMark::Type::ROUTE_ALT);
    }
    if (deactivateFollowing)
      SetPointsFollowingMode(false /* enabled */);
  });

  if (deactivateFollowing)
  {
    m_transitReadManager->BlockTransitSchemeMode(false /* isBlocked */);
    // Remove all subroutes.
    m_drapeEngine.SafeCall(&df::DrapeEngine::RemoveSubroute, dp::DrapeID(), true /* deactivateFollowing */);
  }
  else
  {
    df::DrapeEngineLockGuard lock(m_drapeEngine);
    if (lock)
    {
      std::lock_guard<std::mutex> lockSubroutes(m_drapeSubroutesMutex);
      for (auto const & subrouteId : m_drapeSubroutes)
        lock.Get()->RemoveSubroute(subrouteId, false /* deactivateFollowing */);
    }
  }

  {
    std::lock_guard<std::mutex> lock(m_drapeSubroutesMutex);
    m_drapeSubroutes.clear();
    m_transitRouteInfo = TransitRouteInfo();
  }
}

void RoutingManager::ClearAlternativeRoutes()
{
  // Synchronously clear ETA balloons. RemoveRoute uses RunTask(Gui) which only fires after
  // the current GUI flow returns, leaving stale marks briefly visible; we call the same path
  // directly since RoutingManager is GUI-thread-only.
  m_bmManager->GetEditSession().ClearGroup(UserMark::Type::ROUTE_ALT);

  m_drapeEngine.SafeCall(&df::DrapeEngine::RemoveAlternativeSubroutes);
}

void RoutingManager::CollectRoadPointWarnings(RouteBase const & route, RoadWarningsCollection & roadWarnings)
{
  // The heavy barrier lookup already ran on the routing thread (IndexRouter::RedressRoute);
  // here we just translate the stored barrier types into UI mark types and filter by router type.
  auto const & checker = BarrierWarningChecker::Instance();
  for (auto const & warning : route.GetWarnings())
  {
    auto const markType = checker.GetWarningType(warning.m_type);
    if (markType == RoadWarningMarkType::Count || !IsWarningShownFor(markType, m_currentRouterType))
      continue;

    // Check for duplicates (from alt routes).
    RoadInfo const toInsert{warning.m_point, warning.m_featureId};
    auto & resVec = roadWarnings[markType];
    if (!base::IsExistIf(resVec, [&toInsert](RoadInfo const & ri)
    {
      return ri.m_featureId == toInsert.m_featureId &&
             ri.m_startPoint.EqualDxDy(toInsert.m_startPoint, kMwmPointAccuracy);
    }))
      resVec.push_back(toInsert);
  }
}

void RoutingManager::CreateRoadWarningMarks(RoadWarningsCollection && roadWarnings)
{
  if (roadWarnings.empty())
    return;

  GetPlatform().RunTask(Platform::Thread::Gui, [this, roadWarnings = std::move(roadWarnings)]()
  {
    auto es = m_bmManager->GetEditSession();
    for (auto const & typeInfo : roadWarnings)
    {
      auto const type = typeInfo.first;
      for (size_t i = 0; i < typeInfo.second.size(); ++i)
      {
        auto const & routeInfo = typeInfo.second[i];
        auto mark = es.CreateUserMark<RoadWarningMark>(routeInfo.m_startPoint);
        mark->SetIndex(static_cast<uint32_t>(i));
        mark->SetRoadWarningType(type);
        mark->SetFeatureId(routeInfo.m_featureId);
        // Point warnings (gate/lift_gate) sit on a single vertex and carry no span length.
        if (routeInfo.m_distance > 0.0)
          mark->SetDistance(platform::Distance::CreateFormatted(routeInfo.m_distance).ToString());
      }
    }
  });
}

namespace
{
// Multiplier applied to the alpha channel of subroute colors for alternative (non-active) routes.
float constexpr kAlternativeRouteAlphaMul = 0.5f;

}  // namespace

void RoutingManager::CreateRouteAltMarks(routing::RoutesResult const & result)
{
  if (result.m_routes.empty())
    return;

  // Snapshot the data we need so the Gui-thread task doesn't depend on |result|'s lifetime.
  struct AltMarkInfo
  {
    m2::PointD m_pt;
    std::string m_eta;
    size_t m_idx;
    bool m_isActive;
  };
  std::vector<AltMarkInfo> infos;
  infos.reserve(result.m_routes.size());

  for (size_t i = 0; i < result.m_routes.size(); ++i)
  {
    auto const & r = result.m_routes[i];
    if (!r.IsValid())
      continue;

    // Alts carry a divergence midpoint (set by IndexRouter::CalculateRoute) so the balloon lands
    // where the alt actually differs from the active route. Active route has no diff — fall back
    // to the geometric midpoint of the whole route.
    auto const & diffMid = r.GetDiffMidpoint();
    m2::PointD const pivot = diffMid ? *diffMid : r.GetMidpoint();
    infos.push_back({pivot, platform::Duration(r.GetTotalTimeSec()).GetRoutingString(), i, i == result.m_activeIdx});
  }

  GetPlatform().RunTask(Platform::Thread::Gui, [this, routesId = result.m_routesId, infos = std::move(infos)]()
  {
    // A rebuild or navigation can hide choices before this queued task runs.
    bool hasAlternatives = false;
    m_routingSession.RouteCall([&](RoutesResult const & current)
    { hasAlternatives = current.m_routesId == routesId && current.m_routes.size() > 1; });
    if (!hasAlternatives || m_routingSession.IsFollowing())
      return;

    // Place each balloon up or down based on the midpoint's latitude relative to the others:
    // the northern midpoint (larger mercator y) gets the up balloon, the southern one goes down.
    // +y in drape vertex-normal space is downward, so (0, -N) lifts the body above the pivot.
    float constexpr kAltMarkOffsetPx = 50.0f;
    double avgY = 0.0;
    for (auto const & info : infos)
      avgY += info.m_pt.y;
    avgY /= static_cast<double>(infos.size());

    auto es = m_bmManager->GetEditSession();
    for (auto const & info : infos)
    {
      auto mark = es.CreateUserMark<RouteAltMark>(info.m_pt);
      mark->SetEta(info.m_eta);
      mark->SetRouteIdx(info.m_idx);
      mark->SetIsActive(info.m_isActive);
      float const sign = (info.m_pt.y >= avgY) ? -1.0f : 1.0f;
      mark->SetPixelOffset({0.0f, sign * kAltMarkOffsetPx});
    }
  });
}

MwmSet::MwmId RoutingManager::GetMwmId(routing::NumMwmId numMwmId) const
{
  return m_callbacks.m_dataSourceGetter().GetMwmIdByCountryFile(m_numMwmIDs->GetFile(numMwmId));
}

RouterType RoutingManager::GetRenderRouterType() const
{
  return m_followSession ? m_followSession->m_info.m_profile : m_currentRouterType;
}

bool RoutingManager::InsertRoute(RoutesResult const & result)
{
  if (!m_drapeEngine || result.m_routes.empty())
    return false;

  // TODO: Now we always update whole route, so we need to remove previous one.
  RemoveRoute(false /* deactivateFollowing */);

  RoadWarningsCollection roadWarnings;

  bool const isTransitRoute = (GetRenderRouterType() == RouterType::Transit);
  auto const makeTransitRouteDisplay = [this]()
  {
    // clang-format off
    return std::make_shared<TransitRouteDisplay>(*m_transitReadManager,
          [this](routing::NumMwmId numMwmId) { return GetMwmId(numMwmId); },
          m_callbacks.m_stringsBundleGetter, m_bmManager, m_transitSymbolSizes);
    // clang-format on
  };

  std::shared_ptr<TransitRouteDisplay> transitRouteDisplay;
  if (isTransitRoute)
    transitRouteDisplay = makeTransitRouteDisplay();

  // In follow (navigation) mode only the active route is drawn — alternatives and ETA balloons
  // would clutter the moving map and the ETA is shown in the navigation UI instead.
  bool const isFollowing = m_routingSession.IsFollowing();
  if (!isFollowing)
  {
    for (size_t i = 0; i < result.m_routes.size(); ++i)
    {
      if (i == result.m_activeIdx)
        continue;
      // A TransitRouteDisplay accumulates steps/distance across all subroutes fed to it, so an
      // alternative route must use its own throwaway display: it draws just its (muted) polyline,
      // without corrupting the active route's distance/steps or duplicating its stop marks (the
      // alt's display is never asked for route info or marks).
      auto const altDisplay = isTransitRoute ? makeTransitRouteDisplay() : transitRouteDisplay;
      InsertSingleRoute(result.m_routes[i], false /* isActive */, 0.0 /* depthOffset */, altDisplay, roadWarnings);
    }
  }
  // Lift the active route by 10 so it stays above alternative subroutes even when polylines overlap.
  // The offset must exceed the per-route subroute count (count is typically 1, so 10 is plenty).
  InsertSingleRoute(result.GetActive(), true /* isActive */, 10.0 /* depthOffset */, transitRouteDisplay, roadWarnings);

  if (!isFollowing && GetRenderRouterType() != RouterType::Ruler && result.m_routes.size() >= 2)
    CreateRouteAltMarks(result);

  {
    std::lock_guard<std::mutex> lock(m_drapeSubroutesMutex);
    m_transitRouteInfo = isTransitRoute ? transitRouteDisplay->GetRouteInfo() : TransitRouteInfo();
  }

  if (isTransitRoute)
  {
    GetPlatform().RunTask(Platform::Thread::Gui, [transitRouteDisplay = std::move(transitRouteDisplay)]()
    { transitRouteDisplay->CreateTransitMarks(); });
  }

  // HasWarnings signals avoidable warnings for driving. All profiles still render their warning marks.
  bool const hasDrivingOptionsWarning =
      m_currentRouterType == RouterType::Vehicle &&
      base::AnyOf(roadWarnings, [](auto const & w) { return IsAvoidableRoadWarning(w.first); });

  if (!roadWarnings.empty())
    CreateRoadWarningMarks(std::move(roadWarnings));

  return hasDrivingOptionsWarning;
}

void RoutingManager::InsertSingleRoute(RouteBase const & route, bool isActive, double depthOffset,
                                       std::shared_ptr<TransitRouteDisplay> const & transitRouteDisplay,
                                       RoadWarningsCollection & roadWarnings)
{
  if (!route.IsValid())
    return;

  float const alphaMul = isActive ? 1.0f : kAlternativeRouteAlphaMul;
  auto const renderRouterType = GetRenderRouterType();
  bool const isGeometric = renderRouterType == RouterType::Ruler || route.IsTrack();

  std::vector<RouteSegment> segments;
  auto const subroutesCount = route.GetSubrouteCount();
  for (size_t subrouteIndex = route.GetCurrentSubrouteIdx(); subrouteIndex < subroutesCount; ++subrouteIndex)
  {
    route.GetSubrouteInfo(subrouteIndex, segments);

    auto const & attrs = route.GetSubrouteAttrs(subrouteIndex);
    auto const startPt = attrs.GetStart().GetPoint();
    auto const begin = attrs.GetBeginSegmentIdx();
    double const approachMerc = begin == 0 && route.IsTrack() ? segments.front().GetDistFromBeginningMerc() : 0.0;
    auto subroute = CreateDrapeSubroute(segments, startPt, route.GetSegmentStartDistanceMerc(begin),
                                        static_cast<double>(subroutesCount - subrouteIndex - 1) + depthOffset,
                                        renderRouterType, isGeometric, approachMerc);
    if (!subroute)
      continue;
    subroute->m_alphaMul = alphaMul;
    switch (renderRouterType)
    {
    case RouterType::Vehicle:
    {
      subroute->m_routeType = df::RouteType::Car;
      subroute->AddStyle(df::SubrouteStyle(df::kRouteColor, df::kRouteOutlineColor));
      // Skip traffic colors on alternatives — keep them visually muted and easy to distinguish.
      if (isActive)
      {
        FillTrafficForRendering(segments, subroute->m_traffic);
        FillTurnsDistancesForRendering(segments, subroute->m_baseDistance, subroute->m_turns);
      }
      break;
    }
    case RouterType::Transit:
    {
      subroute->m_routeType = df::RouteType::Transit;
      if (!transitRouteDisplay->ProcessSubroute(segments, *subroute.get()))
        continue;
      break;
    }
    case RouterType::Pedestrian:
    {
      subroute->m_routeType = df::RouteType::Pedestrian;
      subroute->AddStyle(df::SubrouteStyle(df::kRoutePedestrian, df::RoutePattern(4.0, 2.0)));
      break;
    }
    case RouterType::Bicycle:
    {
      subroute->m_routeType = df::RouteType::Bicycle;
      subroute->AddStyle(df::SubrouteStyle(df::kRouteBicycle, df::RoutePattern(8.0, 2.0)));
      if (isActive)
        FillTurnsDistancesForRendering(segments, subroute->m_baseDistance, subroute->m_turns);
      break;
    }
    case RouterType::Ruler:
    {
      subroute->m_routeType = df::RouteType::Ruler;
      subroute->AddStyle(df::SubrouteStyle(df::kRouteRuler, df::RoutePattern(16.0, 2.0)));
      break;
    }
    default: CHECK(false, ("Unknown router type"));
    }

    ForEachRoadWarningSpan(
        route.GetRouteSegments(), attrs, renderRouterType,
        [&](RoadWarningMarkType type, Segment const & segment, m2::PointD const & startPoint, double distanceMeters)
    {
      FeatureID const featureId(GetMwmId(segment.GetMwmId()), segment.GetFeatureId());
      roadWarnings[type].push_back({startPoint, featureId, distanceMeters});
    });

    auto const subrouteId =
        m_drapeEngine.SafeCallWithResult(&df::DrapeEngine::AddSubroute, df::SubrouteConstPtr(subroute.release()));

    std::lock_guard<std::mutex> lock(m_drapeSubroutesMutex);
    m_drapeSubroutes.push_back(subrouteId);
  }

  // Point warnings (barrier nodes) are precomputed on the routing thread (IndexRouter::RedressRoute)
  // and stored in the route; read them once (route-global, not per-subroute).
  CollectRoadPointWarnings(route, roadWarnings);
}

void RoutingManager::FollowRoute()
{
  if (IsFollowingTrack())
  {
    auto const position = GetLatestGpsPosition();
    if (!position)
      return;
    if (IsRouteBuilding())
    {
      m_followSession->m_startWhenReady = true;
      return;
    }
    if (!IsRouteBuilt())
      return;
    if (!IsRoutingFollowing())
    {
      auto const & route = *m_routingSession.GetRoute();
      auto const & start = route.GetPoly().Front();
      auto const vehicleType = RoutingOptions::GetVehicleType(m_followSession->m_info.m_profile).value();
      auto const threshold = GetRoutingSettings(vehicleType).m_matchingThresholdM;
      auto const entry = m_followSession->m_data->m_points.front().GetPoint();
      bool const previewIsNear = *route.GetTrackStartDistanceMeters() <= threshold;
      bool const startIsNear = mercator::DistanceOnEarth(*position, entry) <= threshold;
      if (previewIsNear != startIsNear || mercator::DistanceOnEarth(start, *position) > threshold)
      {
        m_followSession->m_keepViewport = true;
        m_followSession->m_startWhenReady = true;
        BuildFollowedTrackPreview(m_followSession->GetCheckpoints(), position);
        return;
      }
    }
  }
  if (!m_routingSession.EnableFollowMode())
    return;

  m_transitReadManager->BlockTransitSchemeMode(true /* isBlocked */);

  auto const renderRouterType = GetRenderRouterType();
  // Switching on the extrapolator only for following mode in car and bicycle navigation.
  m_extrapolator.Enable(renderRouterType == RouterType::Vehicle || renderRouterType == RouterType::Bicycle);
  m_delegate.OnRouteFollow(renderRouterType);

  m_bmManager->GetEditSession().ClearGroup(UserMark::Type::ROAD_WARNING);
  if (!IsFollowingTrack())
    HideRoutePoint(RouteMarkType::Start);
  else if (m_routingSession.HasReachedFollowedTrack())
    HideTrackRouteMark(0);
  SetPointsFollowingMode(true /* enabled */);

  ClearAlternativeRoutes();

  CancelRecommendation(Recommendation::RebuildAfterPointsLoading);
}

bool RoutingManager::SwapActiveAlternative(size_t idx)
{
  if (!m_routingSession.SwapActiveAlternative(idx))
    return false;

  // Re-render drape with the new active variant and notify platform UI (elevation profile,
  // route info, etc.) via the same RouteBuilded callback path used by the initial build, so
  // any cached route data on the Android/iOS side is refreshed for the new active route.
  bool hasWarnings = false;
  m_routingSession.RouteCall([this, &hasWarnings](routing::RoutesResult const & result)
  { hasWarnings = InsertRoute(result); });
  CallRouteBuilded(hasWarnings ? RouterResultCode::HasWarnings : RouterResultCode::NoError, storage::CountriesSet());
  return true;
}

bool RoutingManager::TryTapOnAlternativeRoute(m2::PointD const & mercator, double mercatorPerPixel)
{
  // Alts aren't drawn during navigation and the active route shouldn't be tap-swappable.
  if (!IsRoutingActive() || m_routingSession.IsFollowing() || !m_routingSession.IsRouteValid())
    return false;

  // Pixel-radius for the tap area. Matches the visual half-width the routes are drawn with;
  // closer than this and we treat the tap as hitting that polyline.
  double constexpr kTapPixels = 16.0;
  double const tapMerc = kTapPixels * df::VisualParams::Instance().GetVisualScale() * mercatorPerPixel;
  double const tapMercSq = tapMerc * tapMerc;
  m2::RectD const tapRect(mercator, tapMerc, tapMerc);

  int targetIdx = -1;
  double bestSq = tapMercSq;
  m_routingSession.RouteCall([&](routing::RoutesResult const & result)
  {
    for (size_t i = 0; i < result.m_routes.size(); ++i)
    {
      if (i == result.m_activeIdx)
        continue;

      std::optional<m2::PointD> prev;
      result.m_routes[i].ForEachPoint([&](geometry::PointWithAltitude const & p)
      {
        if (prev)
        {
          auto const & p2 = p.GetPoint();
          if (m2::RectD(*prev, p2).IsIntersect(tapRect))
          {
            m2::ParametrizedSegment<m2::PointD> seg(*prev, p2);
            double const distSq = seg.SquaredDistanceToPoint(mercator);
            if (distSq < bestSq)
            {
              bestSq = distSq;
              targetIdx = i;
            }
          }
        }
        prev = p.GetPoint();
      });
    }
  });

  return targetIdx >= 0 ? SwapActiveAlternative(targetIdx) : false;
}

void RoutingManager::ResetRoutingSession()
{
  // Track following and Ruler are geometric and independent of downloaded map data.
  if (IsFollowingTrack() || m_currentRouterType == RouterType::Ruler)
    return;

  // The reset cancels a pending build with its callbacks: clear the preview, even a failed one, and tell the planner.
  bool const isPreview = IsRoutingActive() && !IsRoutingFollowing();
  m_routingSession.Reset();
  if (isPreview)
    OnRemoveRoute(RouterResultCode::Cancelled);
}

void RoutingManager::AdvanceRouteRevision()
{
  // A position acquired for an earlier plan must never start an edited route.
  m_pendingApiRoute.reset();
  ++m_routeRevision;
}

void RoutingManager::CloseRouting(bool removeRoutePoints)
{
  AdvanceRouteRevision();
  m_fitRouteToViewport = false;
  // An automatically completed route may still owe its final callback on the next foreground transition.
  if (!m_routingSession.IsFinished())
    m_pendingRoutePointCallback.clear();
  m_extrapolator.Enable(false);
  // Hide preview.
  HidePreviewSegments();

  if (m_routingSession.IsBuilt())
    m_routingSession.EmitCloseRoutingEvent();
  m_routingSession.Reset();
  RemoveRoute(true /* deactivateFollowing */);

  if (!m_trackRouteMarks.empty())
  {
    auto edit = m_bmManager->GetEditSession();
    edit.ClearGroup(UserMark::TRACK_ROUTE);
    m_trackRouteMarks.clear();
  }

  if (removeRoutePoints)
  {
    m_routePointsTransactions.clear();
    ClearRoutePoints();
  }

  // Restore the regular router unless InstallFollowedTrack() or SetRouter() is replacing it.
  if (IsFollowingTrack())
  {
    m_followSession.reset();
    SetRouterImpl(m_currentRouterType);
  }
}

FollowTrackResult RoutingManager::BuildFollowedTrack(std::shared_ptr<Track const> source, TrackSourcePosition entry,
                                                     double entryDistanceM, bool reverse, RouterType profile,
                                                     bool keepViewport)
{
  TrackSourcePosition destination;
  auto prepared = BuildTrackFollowingData(source->GetData(), entry, reverse, &destination);
  if (!prepared)
    return FollowTrackResult::NoRemainingGeometry;

  FollowedTrackInfo info;
  info.m_id = source->GetId();
  info.m_name = source->GetName();
  info.m_entryDistanceM = entryDistanceM;
  info.m_reversed = reverse;
  info.m_endsAtGap =
      reverse ? destination.m_line != 0 : destination.m_line + 1 < source->GetData().m_geometry.m_lines.size();
  auto const reverseEntry = GetReverseTrackEntry(*source, entry, destination);
  info.m_canReverse = reverseEntry.has_value();
  info.m_profile = profile;

  InstallFollowedTrack({std::move(info), std::move(source), entry, destination.m_line, reverseEntry,
                        std::make_shared<routing::TrackFollowingData const>(std::move(*prepared))},
                       keepViewport);
  return FollowTrackResult::Ok;
}

void RoutingManager::InstallFollowedTrack(FollowSession session, bool keepViewport)
{
#ifdef DEBUG
  // Map selection allows 1 cm of rounding before the source position is normalized to a vertex.
  double const sourceDistanceM = session.m_entry.GetDistanceMeters(*session.m_source);
  ASSERT(AlmostEqualAbs(sourceDistanceM, session.m_info.m_entryDistanceM, 0.011),
         (sourceDistanceM, session.m_info.m_entryDistanceM));
#endif
  auto const vehicleType = RoutingOptions::GetVehicleType(session.m_info.m_profile).value();
  auto router = std::make_unique<TrackRouter>(vehicleType, session.m_data);

  // Publish removal of the old marks and creation of the new ones in one renderer update.
  auto edit = m_bmManager->GetEditSession();
  m_followSession.reset();
  CloseRouting(true /* removeRoutePoints */);
  m_pendingRoutePointCallback.clear();
  DeleteSavedRoutePoints();
  m_routingSession.SetRoutingSettings(GetRoutingSettings(vehicleType));
  m_routingSession.SetRouter(std::move(router), nullptr);
  session.m_keepViewport = keepViewport;
  session.m_startWhenReady = false;
  m_followSession = std::move(session);
  auto checkpoints = m_followSession->GetCheckpoints();
  m_trackRouteMarks.reserve(checkpoints.size());
  for (size_t i = 0; i < checkpoints.size(); ++i)
  {
    auto * mark = edit.CreateUserMark<TrackRouteMark>(checkpoints[i]);
    if (i + 1 == checkpoints.size())
      mark->SetRoutePointType(RouteMarkType::Finish);
    else if (i > 0)
      mark->SetRoutePointFullType(RouteMarkType::Intermediate, i - 1);
    m_trackRouteMarks.push_back(mark->GetId());
  }
  BuildFollowedTrackPreview(std::move(checkpoints), GetLatestGpsPosition());
}

void RoutingManager::HideTrackRouteMark(size_t checkpointIndex)
{
  ASSERT_LESS(checkpointIndex, m_trackRouteMarks.size(), ());
  auto edit = m_bmManager->GetEditSession();
  edit.GetMarkForEdit<TrackRouteMark>(m_trackRouteMarks[checkpointIndex])->SetIsVisible(false);
}

std::vector<m2::PointD> RoutingManager::FollowSession::GetCheckpoints() const
{
  std::vector<m2::PointD> checkpoints;
  checkpoints.reserve(m_data->m_stopPointIndexes.size() + 2);
  checkpoints.push_back(m_data->m_points.front().GetPoint());
  for (auto const index : m_data->m_stopPointIndexes)
    checkpoints.push_back(m_data->m_points[index].GetPoint());
  checkpoints.push_back(m_data->m_points.back().GetPoint());
  return checkpoints;
}

void RoutingManager::BuildFollowedTrackPreview(std::vector<m2::PointD> checkpoints,
                                               std::optional<m2::PointD> const & position)
{
  m_routingSession.ClearPositionAccumulator();
  if (position)
  {
    checkpoints.front() = *position;
    m_routingSession.SetUserCurrentPosition(*position);
  }
  m_routingSession.BuildRoute(Checkpoints(std::move(checkpoints)), RouterDelegate::kNoTimeout);
}

FollowTrackResult RoutingManager::CheckFollowedTrackEditable(bool allowFollowing) const
{
  CHECK(m_followSession, ("A captured track session is required"));
  // A requested Start must complete against its captured profile and entry.
  if (m_followSession->m_startWhenReady || (!allowFollowing && IsRoutingFollowing()))
    return FollowTrackResult::Busy;
  return FollowTrackResult::Ok;
}

FollowTrackResult RoutingManager::ResetFollowedTrackToPlanning()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (auto const result = CheckFollowedTrackEditable(true /* allowFollowing */); result != FollowTrackResult::Ok)
    return result;
  InstallFollowedTrack(*m_followSession);
  return FollowTrackResult::Ok;
}

FollowTrackResult RoutingManager::UpdateFollowedTrackEntryAt(double distanceM)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (auto const result = CheckFollowedTrackEditable(); result != FollowTrackResult::Ok)
    return result;

  auto const & session = *m_followSession;
  distanceM = std::clamp(distanceM, 0.0, session.m_source->GetLengthMeters());
  auto const entry = distanceM == session.m_info.m_entryDistanceM ? session.m_entry
                                                                  : ResolveTrackEntryAt(*session.m_source, distanceM);
  return UpdateFollowedTrackEntry(entry, distanceM);
}

bool RoutingManager::TryTapOnFollowedTrack(m2::RectD const & touchRect)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  // Navigation and a pending Start keep their entry, so the tap opens the place page as usual.
  if (!m_followSession || CheckFollowedTrackEditable() != FollowTrackResult::Ok)
    return false;

  auto const & session = *m_followSession;
  auto const & source = *session.m_source;
  Track::TrackSelectionInfo selection;
  selection.SetDistanceFilter(touchRect);
  source.UpdateSelectionInfo(touchRect.Center(), selection);
  if (!selection.IsValid())
    return false;

  // Unlike a chart distance, the tapped point identifies its side of a gap.
  auto const entry = ResolveTrackEntry(source, selection.m_trackPoint, selection.m_distFromBegM);
  // The selection comes from the same source, so only a bug can leave it unresolved.
  CHECK(entry, (selection.m_trackPoint, selection.m_distFromBegM));
  // A repeat tap keeps the current preview. Both sides of a gap share the distance, so the position is compared too.
  if (*entry == session.m_entry && selection.m_distFromBegM == session.m_info.m_entryDistanceM)
    return true;
  if (UpdateFollowedTrackEntry(*entry, selection.m_distFromBegM) != FollowTrackResult::Ok)
    return false;
  if (m_trackEntryTapCallback)
    m_trackEntryTapCallback();
  return true;
}

FollowTrackResult RoutingManager::UpdateFollowedTrackEntry(TrackSourcePosition const & entry, double entryDistanceM)
{
  auto const & session = *m_followSession;
  if (entry == session.m_entry)
  {
    auto updated = session;
    updated.m_info.m_entryDistanceM = entryDistanceM;
    InstallFollowedTrack(std::move(updated), true /* keepViewport */);
    return FollowTrackResult::Ok;
  }
  bool reverse = session.m_info.m_reversed;
  if (!HasRemainingTrackGeometry(session.m_source->GetData().m_geometry, entry, reverse))
    reverse = !reverse;
  return BuildFollowedTrack(session.m_source, entry, entryDistanceM, reverse, session.m_info.m_profile,
                            true /* keepViewport */);
}

FollowTrackResult RoutingManager::ReverseFollowedTrack()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (auto const result = CheckFollowedTrackEditable(); result != FollowTrackResult::Ok)
    return result;
  if (!IsRouteBuilt())
    return FollowTrackResult::Busy;

  auto const & session = *m_followSession;
  if (!session.m_reverseEntry)
    return FollowTrackResult::NoRemainingGeometry;

  auto const & entry = *session.m_reverseEntry;
  double const distance =
      entry == session.m_entry ? session.m_info.m_entryDistanceM : entry.GetDistanceMeters(*session.m_source);
  return BuildFollowedTrack(session.m_source, entry, distance, !session.m_info.m_reversed, session.m_info.m_profile);
}

FollowTrackResult RoutingManager::SetFollowTrackProfile(RouterType type)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK(type == RouterType::Vehicle || type == RouterType::Bicycle || type == RouterType::Pedestrian, (type));
  if (auto const result = CheckFollowedTrackEditable(); result != FollowTrackResult::Ok)
    return result;
  auto session = *m_followSession;
  session.m_info.m_profile = type;
  InstallFollowedTrack(std::move(session));
  m_lastTrackProfile = type;
  return FollowTrackResult::Ok;
}

FollowTrackResult RoutingManager::NavigateTrack(kml::TrackId trackId)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK(m_numMwmIDs, ("Initialize routing before navigating a track", trackId));
  if (IsRoutingFollowing() || IsStartingFollowedTrack())
    return FollowTrackResult::Busy;
  auto const * track = m_bmManager->GetTrack(trackId);
  if (!track)
    return FollowTrackResult::NoTrack;
  auto const selection = m_bmManager->GetTrackSelectionInfo(trackId);
  if (!selection.IsValid())
    return FollowTrackResult::InvalidSelection;
  auto const entry = ResolveTrackEntry(*track, selection.m_trackPoint, selection.m_distFromBegM);
  if (!entry)
    return FollowTrackResult::InvalidSelection;

  auto const & source = track->GetData();
  bool const reverse = !HasRemainingTrackGeometry(source.m_geometry, *entry);

  auto const fallback = m_lastTrackProfile.value_or(m_currentRouterType);
  auto const profile = GetFollowTrackRouterType(FromString(source.m_routerType, fallback));
  return BuildFollowedTrack(std::make_shared<Track const>(kml::TrackData(source)), *entry, selection.m_distFromBegM,
                            reverse, profile);
}

void RoutingManager::SetLastUsedRouter(RouterType type)
{
  settings::Set(kRouterTypeKey, ToString(type));
}

void RoutingManager::HideRoutePoint(RouteMarkType type, size_t intermediateIndex)
{
  RoutePointsLayout routePoints(*m_bmManager);
  RouteMarkPoint * mark = routePoints.GetRoutePointForEdit(type, intermediateIndex);
  if (mark != nullptr)
    mark->SetIsVisible(false);
}

bool RoutingManager::IsMyPosition(RouteMarkType type, size_t intermediateIndex)
{
  RoutePointsLayout routePoints(*m_bmManager);
  RouteMarkPoint const * mark = routePoints.GetRoutePoint(type, intermediateIndex);
  return mark != nullptr && mark->IsMyPosition();
}

std::vector<RouteMarkData> RoutingManager::GetRoutePoints() const
{
  std::vector<RouteMarkData> result;
  RoutePointsLayout routePoints(*m_bmManager);
  auto const points = routePoints.GetRoutePoints();
  result.reserve(points.size());
  for (auto const * point : points)
  {
    auto & snapshot = result.emplace_back(point->GetMarkData());
    snapshot.m_id = point->GetId();
  }
  return result;
}

void RoutingManager::SetRoutePointCallback(RoutePointCallback && callback)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  m_routePointCallback = std::move(callback);
  FlushRoutePointCallback();
}

void RoutingManager::FlushRoutePointCallback()
{
  if (!m_routePointCallback || m_pendingRoutePointCallback.empty())
    return;

  // Platform code may detach its listener during delivery.
  auto const callback = m_routePointCallback;
  auto const pending = std::exchange(m_pendingRoutePointCallback, {});
  callback(pending);
}

size_t RoutingManager::GetRoutePointsCount() const
{
  RoutePointsLayout routePoints(*m_bmManager);
  return routePoints.GetRoutePointsCount();
}

bool RoutingManager::CouldAddIntermediatePoint() const
{
  if (!IsRoutingActive() || IsFollowingTrack())
    return false;

  return m_bmManager->GetUserMarkIds(UserMark::Type::ROUTING).size() < RoutePointsLayout::kMaxRoutePointsCount;
}

bool RoutingManager::AddRoutePoint(RouteMarkData && markData, bool optimize)
{
  CHECK(!IsFollowingTrack(), ("Leave track following before editing route points"));
  ASSERT(m_bmManager != nullptr, ());
  RoutePointsLayout routePoints(*m_bmManager);
  bool const isIntermediate = markData.m_pointType == RouteMarkType::Intermediate;

  if (!isIntermediate)
    routePoints.RemoveRoutePoint(markData.m_pointType);

  if (markData.m_isMyPosition)
  {
    if (auto const * staleMyPosition = routePoints.GetMyPositionPoint())
      routePoints.RemoveRoutePoint(staleMyPosition->GetRoutePointType(), staleMyPosition->GetIntermediateIndex());
  }

  bool const hasStart = routePoints.GetRoutePoint(RouteMarkType::Start) != nullptr;
  bool const hasFinish = routePoints.GetRoutePoint(RouteMarkType::Finish) != nullptr;
  if (isIntermediate)
    markData.m_intermediateIndex = routePoints.GetRoutePointsCount() - hasStart - hasFinish;

  markData.m_isVisible = !markData.m_isMyPosition;
  auto const * addedPoint = routePoints.AddRoutePoint(std::move(markData));
  if (addedPoint == nullptr)
    return false;

  AdvanceRouteRevision();
  // Ruler points describe the user's measurement, not a route to optimize.
  if (isIntermediate && optimize && hasStart && hasFinish && m_currentRouterType != RouterType::Ruler)
    ReorderIntermediatePoints(routePoints, addedPoint);
  return true;
}

void RoutingManager::ReplaceRoutePoint(RouteMarkType type, size_t intermediateIndex, RouteMarkData && markData)
{
  CHECK(!IsFollowingTrack(), ("Leave track following before editing route points"));
  ASSERT(m_bmManager != nullptr, ());
  RoutePointsLayout routePoints(*m_bmManager);
  auto * target = routePoints.GetRoutePointForEdit(type, intermediateIndex);
  if (target == nullptr)
  {
    markData.m_pointType = type;
    AddRoutePoint(std::move(markData), false /* optimize */);
    return;
  }

  if (markData.m_isMyPosition)
  {
    if (auto const * staleMyPosition = routePoints.GetMyPositionPoint();
        staleMyPosition != nullptr && staleMyPosition != target)
    {
      routePoints.RemoveRoutePoint(staleMyPosition->GetRoutePointType(), staleMyPosition->GetIntermediateIndex());
    }
  }

  AdvanceRouteRevision();
  // Removing another My Position mark may have changed the target's type or index.
  markData.m_pointType = target->GetRoutePointType();
  markData.m_intermediateIndex = target->GetIntermediateIndex();
  markData.m_isVisible = !markData.m_isMyPosition;
  target->SetMarkData(std::move(markData));
}

bool RoutingManager::ReplaceRoutePoint(kml::MarkId id, RouteMarkData && markData)
{
  CHECK(!IsFollowingTrack(), ("Leave track following before editing route points"));
  if (!m_bmManager->GetUserMarkIds(UserMark::Type::ROUTING).contains(id))
    return false;

  auto editSession = m_bmManager->GetEditSession();
  auto * target = editSession.GetMarkForEdit<RouteMarkPoint>(id);
  if (markData.m_isMyPosition)
  {
    RoutePointsLayout routePoints(*m_bmManager);
    if (auto const * staleMyPosition = routePoints.GetMyPositionPoint();
        staleMyPosition != nullptr && staleMyPosition != target)
    {
      routePoints.RemoveRoutePoint(staleMyPosition->GetRoutePointType(), staleMyPosition->GetIntermediateIndex());
    }
  }

  AdvanceRouteRevision();
  // Removing another My Position mark may have changed the target's type or index.
  markData.m_pointType = target->GetRoutePointType();
  markData.m_intermediateIndex = target->GetIntermediateIndex();
  markData.m_isVisible = !markData.m_isMyPosition;
  target->SetMarkData(std::move(markData));
  return true;
}

bool RoutingManager::OptimizeRoutePoints()
{
  ASSERT(m_bmManager != nullptr, ());
  if (IsRoutingFollowing() || m_currentRouterType == RouterType::Ruler ||
      m_bmManager->GetUserMarkIds(UserMark::Type::ROUTING).size() < 3)
    return false;
  RoutePointsLayout layout(*m_bmManager);
  if (layout.GetRoutePoint(RouteMarkType::Start) == nullptr || layout.GetRoutePoint(RouteMarkType::Finish) == nullptr)
    return false;
  return ReorderIntermediatePoints(layout, nullptr /* added */);
}

void RoutingManager::ReplaceRoutePoints(RouterType type, std::vector<RouteMarkData> points, bool optimize)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK_GREATER_OR_EQUAL(points.size(), 2, ());
  CHECK_LESS_OR_EQUAL(points.size(), RoutePointsLayout::kMaxRoutePointsCount, ());
  // Include clearing so mark observers receive the complete replacement in one update.
  auto editSession = m_bmManager->GetEditSession();
  CloseRouting(true /* remove route points */);
  m_pendingRoutePointCallback.clear();
  SetRouter(type);
  DeleteSavedRoutePoints();

  auto const & myPosition = m_bmManager->MyPositionMark();
  RoutePointsLayout layout(*m_bmManager);
  for (size_t i = 0; i < points.size(); ++i)
  {
    auto & point = points[i];
    point.m_pointType = i == 0                 ? RouteMarkType::Start
                      : i + 1 == points.size() ? RouteMarkType::Finish
                                               : RouteMarkType::Intermediate;
    point.m_intermediateIndex = point.m_pointType == RouteMarkType::Intermediate ? i - 1 : 0;
    point.m_isVisible = !point.m_isMyPosition && !point.m_isPassed;
    if (point.m_isMyPosition)
    {
      if (point.m_title.empty())
        point.m_title = m_callbacks.m_stringsBundleGetter().GetString("core_my_position");
      if (myPosition.HasPosition())
        point.m_position = myPosition.GetPivot();
    }
    VERIFY(layout.AddRoutePoint(std::move(point)), ());
  }
  // An unresolved My Position has a placeholder pivot that cannot define an optimized itinerary.
  if (optimize && points.size() > 2 && m_currentRouterType != RouterType::Ruler &&
      (myPosition.HasPosition() || layout.GetMyPositionPoint() == nullptr))
    ReorderIntermediatePoints(layout, nullptr /* added */);
}

bool RoutingManager::ContinueRouteToPoint(RouteMarkData && markData)
{
  ASSERT(m_bmManager != nullptr, ());
  ASSERT(markData.m_pointType == RouteMarkType::Finish, ("New route point should have type RouteMarkType::Finish"));
  RoutePointsLayout routePoints(*m_bmManager);

  if (routePoints.GetRoutePointsCount() >= RoutePointsLayout::kMaxRoutePointsCount)
  {
    LOG(LWARNING, ("Cannot continue route: route points limit reached."));
    return false;
  }

  RouteMarkPoint * finishMarkData = routePoints.GetRoutePointForEdit(RouteMarkType::Finish);
  if (finishMarkData == nullptr)
  {
    LOG(LWARNING, ("Cannot continue route: finish point is missing."));
    return false;
  }
  AdvanceRouteRevision();
  finishMarkData->SetRoutePointType(RouteMarkType::Intermediate);
  finishMarkData->SetIntermediateIndex(routePoints.GetRoutePointsCount() - 2);

  if (markData.m_isMyPosition)
  {
    RouteMarkPoint const * mark = routePoints.GetMyPositionPoint();
    if (mark)
      routePoints.RemoveRoutePoint(mark->GetRoutePointType(), mark->GetIntermediateIndex());
  }

  markData.m_intermediateIndex = routePoints.GetRoutePointsCount() - 1;
  markData.m_isVisible = !markData.m_isMyPosition;
  routePoints.AddRoutePoint(std::move(markData));
  return true;
}

void RoutingManager::RemoveRoutePoint(RouteMarkType type, size_t intermediateIndex)
{
  ASSERT(m_bmManager != nullptr, ());
  RoutePointsLayout routePoints(*m_bmManager);
  if (routePoints.RemoveRoutePoint(type, intermediateIndex))
    AdvanceRouteRevision();
}

void RoutingManager::RemoveRoutePoints()
{
  AdvanceRouteRevision();
  m_pendingRoutePointCallback.clear();
  ClearRoutePoints();
}

void RoutingManager::ClearRoutePoints()
{
  CancelRecommendation(Recommendation::RebuildAfterPointsLoading);
  ASSERT(m_bmManager != nullptr, ());
  RoutePointsLayout routePoints(*m_bmManager);
  routePoints.RemoveRoutePoints();
}

void RoutingManager::RemoveIntermediateRoutePoints()
{
  AdvanceRouteRevision();
  ASSERT(m_bmManager != nullptr, ());
  RoutePointsLayout routePoints(*m_bmManager);
  routePoints.RemoveIntermediateRoutePoints();
}

void RoutingManager::RemovePassedRoutePoints()
{
  ASSERT(m_bmManager != nullptr, ());
  RoutePointsLayout routePoints(*m_bmManager);
  if (!routePoints.RemovePassedRoutePoints())
    return;

  // If the passed Start was removed, add a new one at the current position.
  if (routePoints.GetRoutePoint(RouteMarkType::Start) == nullptr)
  {
    RouteMarkData startPt;
    startPt.m_pointType = RouteMarkType::Start;
    startPt.m_isMyPosition = true;
    startPt.m_isVisible = false;
    startPt.m_position = m_bmManager->MyPositionMark().GetPivot();
    routePoints.AddRoutePoint(std::move(startPt));
  }
}

void RoutingManager::MoveRoutePoint(size_t currentIndex, size_t targetIndex)
{
  RoutePointsLayout layout(*m_bmManager);
  auto points = layout.GetRoutePoints();
  ASSERT_NOT_EQUAL(currentIndex, targetIndex, ());
  if (points.size() == 1)
  {
    // Either endpoint slot may be dragged, including the empty one.
    ASSERT_LESS(currentIndex, 2, ());
    ASSERT_LESS(targetIndex, 2, ());
    auto & point = *points.front();
    ASSERT(point.GetRoutePointType() != RouteMarkType::Intermediate, ());
    AdvanceRouteRevision();
    SetPreviewPosition(point, point.GetRoutePointType() == RouteMarkType::Start ? 1 : 0, 2);
    return;
  }

  CHECK_LESS(currentIndex, points.size(), ());
  CHECK_LESS(targetIndex, points.size(), ());
  auto * moved = points[currentIndex];
  points.erase(points.begin() + currentIndex);
  points.insert(points.begin() + targetIndex, moved);
  AdvanceRouteRevision();
  for (size_t i = 0; i < points.size(); ++i)
    SetPreviewPosition(*points[i], i, points.size());
}

bool RoutingManager::ReorderRoutePoints(uint64_t revision, std::span<int const> order)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (revision != m_routeRevision)
    return false;

  RoutePointsLayout layout(*m_bmManager);
  auto const points = layout.GetRoutePoints();
  CHECK_EQUAL(order.size(), points.size(), ());
  CHECK_GREATER_OR_EQUAL(order.size(), 2, ());
  std::bitset<RoutePointsLayout::kMaxRoutePointsCount> used;
  for (size_t index : order)
  {
    CHECK_LESS(index, points.size(), ());
    CHECK(!used[index], ("Duplicate route point", index));
    used.set(index);
  }

  AdvanceRouteRevision();
  for (size_t i = 0; i < order.size(); ++i)
    SetPreviewPosition(*points[order[i]], i, points.size());
  return true;
}

bool RoutingManager::ReverseRoutePoints()
{
  ASSERT(m_bmManager != nullptr, ());
  RoutePointsLayout routePoints(*m_bmManager);
  auto const points = routePoints.GetRoutePoints();
  if (points.size() < 2 || points.front()->GetRoutePointType() != RouteMarkType::Start ||
      points.back()->GetRoutePointType() != RouteMarkType::Finish)
    return false;

  AdvanceRouteRevision();
  for (size_t i = 0; i < points.size(); ++i)
    SetPreviewPosition(*points[i], points.size() - 1 - i, points.size());
  return true;
}

void RoutingManager::SetPointsFollowingMode(bool enabled)
{
  ASSERT(m_bmManager != nullptr, ());
  RoutePointsLayout routePoints(*m_bmManager);
  routePoints.SetFollowingMode(enabled);
}

bool RoutingManager::ReorderIntermediatePoints(RoutePointsLayout & layout, RouteMarkPoint const * added)
{
  auto const points = layout.GetRoutePoints();
  ASSERT_GREATER_OR_EQUAL(points.size(), 3, ());
  ASSERT(points.front()->GetRoutePointType() == RouteMarkType::Start, ());
  ASSERT(points.back()->GetRoutePointType() == RouteMarkType::Finish, ());

  // Passed stops keep their slots; the rest of the route starts from the last of them.
  size_t lastPassedIndex = 0;
  for (size_t i = 1; i + 1 < points.size(); ++i)
    if (points[i]->IsPassed())
      lastPassedIndex = i;

  std::vector<RouteMarkPoint *> ordered;
  std::vector<RouteMarkPoint *> toPlace;
  for (size_t i = lastPassedIndex + 1; i + 1 < points.size(); ++i)
    if (added == nullptr || points[i] == added)
      toPlace.push_back(points[i]);
    else
      ordered.push_back(points[i]);

  std::vector<m2::PointD> positions;
  for (auto const * point : ordered)
    positions.push_back(point->GetPivot());

  CheckpointPredictor const predictor(points[lastPassedIndex]->GetPivot(), points.back()->GetPivot());
  for (auto * point : toPlace)
  {
    size_t const index = predictor.PredictPosition(positions, point->GetPivot());
    positions.insert(positions.begin() + index, point->GetPivot());
    ordered.insert(ordered.begin() + index, point);
  }

  // Greedy re-insertion depends on the current order and may produce a longer route. Commit only a strictly shorter
  // one to prevent repeated optimization from flipping between orders.
  if (added == nullptr)
  {
    double currentLength = 0.0;
    for (size_t i = lastPassedIndex; i + 1 < points.size(); ++i)
      currentLength += mercator::DistanceOnEarth(points[i]->GetPivot(), points[i + 1]->GetPivot());

    double optimizedLength = 0.0;
    m2::PointD const * previous = &points[lastPassedIndex]->GetPivot();
    for (auto const & position : positions)
    {
      optimizedLength += mercator::DistanceOnEarth(*previous, position);
      previous = &position;
    }
    optimizedLength += mercator::DistanceOnEarth(*previous, points.back()->GetPivot());
    if (optimizedLength >= currentLength)
      return false;
  }

  bool changed = false;
  for (size_t i = 0; i < ordered.size(); ++i)
  {
    size_t const index = lastPassedIndex + i;
    if (ordered[i]->GetIntermediateIndex() != index)
    {
      ordered[i]->SetIntermediateIndex(index);
      changed = true;
    }
  }
  if (changed)
    AdvanceRouteRevision();
  return changed;
}

std::string RoutingManager::GenerateTrackApproachNotification()
{
  return m_routingSession.GenerateTrackApproachNotification();
}

void RoutingManager::GenerateNotifications(std::vector<std::string> & turnNotifications, bool announceStreets)
{
  m_routingSession.GenerateNotifications(turnNotifications, announceStreets);
}

namespace
{
RoutingOptions LoadRoutePlanningOptions(RouterType router)
{
  auto const vehicle = RoutingOptions::GetVehicleType(router);
  return vehicle ? RoutingOptions::LoadFromSettings(*vehicle) : RoutingOptions{};
}
}  // namespace

bool RoutingManager::HaveRoutePlanningOptionsChanged() const
{
  auto const options = m_routingSession.GetRoutePlanningOptions();
  return options && options->GetOptions() != LoadRoutePlanningOptions(m_currentRouterType).GetOptions();
}

void RoutingManager::BuildRoute(uint32_t timeoutSec)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ("BuildRoute"));
  CHECK(m_numMwmIDs, ("Initialize routing before building a route"));
  CHECK(!IsFollowingTrack(), ("Select a regular routing mode before BuildRoute"));

  // Retire the previous build before notifying observers, including on validation failures.
  CloseRouting(false /* remove route points */);
  BuildRouteImpl(timeoutSec, m2::PointD::Zero(), false /* fitToViewport */);
}

void RoutingManager::BuildApiRoute(RouterType type, std::vector<RouteMarkData> points, bool optimize,
                                   m2::PointD const & startDirection, bool positionPending)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  CHECK(m_numMwmIDs, ("Initialize routing before building a route"));
  ReplaceRoutePoints(type, std::move(points), optimize);
  if (positionPending && !m_bmManager->MyPositionMark().HasPosition() && IsMyPosition(RouteMarkType::Start))
  {
    // The renderer can receive the first fix after the route link. Show the plan immediately
    // and keep its original build options until a usable fix or the location timeout.
    m_pendingApiRoute = std::make_shared<PendingApiRoute>(startDirection, optimize);
    platform::SafeCallback<void()> const timeout([this, pending = std::weak_ptr(m_pendingApiRoute)]
    {
      if (!pending.expired())
        FinishPositionWait(RouterResultCode::NoCurrentPosition);
    });
    GetPlatform().RunDelayedTask(Platform::Thread::Background, std::chrono::seconds(30), timeout);
    return;
  }
  BuildRouteImpl(RouterDelegate::kNoTimeout, startDirection, true /* fitToViewport */);
}

void RoutingManager::CancelPendingApiRoute()
{
  FinishPositionWait(RouterResultCode::Cancelled);
}

void RoutingManager::FinishPositionWait(RouterResultCode code)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto const pending = std::exchange(m_pendingApiRoute, {});
  if (!pending)
    return;
  if (code != RouterResultCode::NoError)
  {
    CallRouteBuilded(code, {});
    return;
  }
  if (pending->m_optimize)
  {
    RoutePointsLayout layout(*m_bmManager);
    layout.GetRoutePointForEdit(RouteMarkType::Start)->SetPosition(m_bmManager->MyPositionMark().GetPivot());
    OptimizeRoutePoints();
  }
  BuildRouteImpl(RouterDelegate::kNoTimeout, pending->m_startDirection, true /* fitToViewport */);
}

void RoutingManager::BuildRouteImpl(uint32_t timeoutSec, m2::PointD const & startDirection, bool fitToViewport)
{
  m_routingSession.SetRoutePlanningOptions(LoadRoutePlanningOptions(m_currentRouterType));
  m_bmManager->GetEditSession().ClearGroup(UserMark::Type::TRANSIT);

  // Remove already passed intermediate points so they don't affect the new route.
  // https://github.com/organicmaps/organicmaps/issues/7939
  // https://github.com/organicmaps/organicmaps/issues/9592
  // https://github.com/organicmaps/organicmaps/issues/11256
  RemovePassedRoutePoints();

  auto routePoints = GetRoutePoints();
  if (routePoints.size() < 2)
  {
    CallRouteBuilded(RouterResultCode::Cancelled, storage::CountriesSet());
    return;
  }

  // Update my position.
  for (auto & p : routePoints)
  {
    if (!p.m_isMyPosition)
      continue;

    auto const & myPosition = m_bmManager->MyPositionMark();
    if (!myPosition.HasPosition())
    {
      CallRouteBuilded(RouterResultCode::NoCurrentPosition, storage::CountriesSet());
      return;
    }
    p.m_position = myPosition.GetPivot();
    // Saved stops must use the fix that produced this route, even if GPS moves before Save.
    RoutePointsLayout layout(*m_bmManager);
    auto * mark = layout.GetRoutePointForEdit(p.m_pointType, p.m_intermediateIndex);
    CHECK(mark != nullptr, (static_cast<int>(p.m_pointType), p.m_intermediateIndex));
    mark->SetPosition(p.m_position);
  }

  // Check for equal points.
  for (size_t i = 0; i < routePoints.size(); i++)
  {
    for (size_t j = i + 1; j < routePoints.size(); j++)
    {
      if (routePoints[i].m_position.EqualDxDy(routePoints[j].m_position, mercator::kPointEqualityEps))
      {
        CallRouteBuilded(RouterResultCode::Cancelled, storage::CountriesSet());
        return;
      }
    }
  }

  ShowPreviewSegments(routePoints);

  m_routingSession.ClearPositionAccumulator();
  m_routingSession.SetUserCurrentPosition(routePoints.front().m_position);

  std::vector<m2::PointD> points;
  points.reserve(routePoints.size());
  for (auto const & point : routePoints)
    points.push_back(point.m_position);

  m_fitRouteToViewport = fitToViewport;
  m_routingSession.BuildRoute(Checkpoints(std::move(points)), timeoutSec, startDirection);
}

void RoutingManager::SetUserCurrentPosition(m2::PointD const & position)
{
  if (m_pendingApiRoute && m_bmManager->MyPositionMark().HasPosition())
  {
    FinishPositionWait(RouterResultCode::NoError);
    return;
  }
  m_routingSession.PushPositionAccumulator(position);

  if (IsRoutingActive())
    m_routingSession.SetUserCurrentPosition(position);

  if (m_routeRecommendCallback != nullptr)
  {
    // Check if we've found my position almost immediately after route points loading.
    auto constexpr kFoundLocationInterval = 2.0;
    auto const elapsed = std::chrono::steady_clock::now() - m_loadRoutePointsTimestamp;
    auto const sec = std::chrono::duration_cast<std::chrono::duration<double>>(elapsed).count();
    if (sec <= kFoundLocationInterval)
    {
      m_routeRecommendCallback(Recommendation::RebuildAfterPointsLoading);
      CancelRecommendation(Recommendation::RebuildAfterPointsLoading);
    }
  }
}

static std::string GetNameFromPoint(RouteMarkData const & rmd)
{
  if (rmd.m_subTitle.empty())
    return "";
  return rmd.m_title;
}

kml::TrackId RoutingManager::SaveRoute()
{
  auto const routePoints = GetRoutePoints();
  // RemoveRoutePoints() leaves the built route valid after clearing its editable marks.
  if (routePoints.size() < 2)
    return kml::kInvalidTrackId;

  RouteJunctions junctions;
  if (!RoutingSession().GetRouteJunctionPoints(junctions))
    return kml::kInvalidTrackId;

  kml::MultiGeometry::TimeT times;
  kml::MultiGeometry::RemoveDuplicatePoints(junctions, times);
  if (junctions.size() < 2)
    return kml::kInvalidTrackId;

  std::string const from = GetNameFromPoint(routePoints.front());
  std::string const to = GetNameFromPoint(routePoints.back());

  // GetRoutePoints() preserves stop order. A stop title needs no subtitle: imported stops have
  // plain names, whereas from/to use the subtitle guard to filter unnamed-pin placeholders.
  std::vector<kml::TrackStopData> stops;
  for (auto const & point : routePoints)
    if (point.m_pointType == RouteMarkType::Intermediate)
      stops.push_back({point.m_position, point.m_title});

  auto const & preferences = m_routingSession.GetRoute()->GetRoadRoutingPreferences();
  return m_bmManager->SaveRoute(std::move(junctions), from, to, std::move(stops), ToString(m_currentRouterType),
                                preferences ? preferences->ToTrackProperties() : kml::Properties{});
}

bool RoutingManager::DisableFollowMode()
{
  bool const disabled = m_routingSession.DisableFollowMode();
  if (disabled)
  {
    m_transitReadManager->BlockTransitSchemeMode(false /* isBlocked */);
    m_drapeEngine.SafeCall(&df::DrapeEngine::DeactivateRouteFollowing);
  }
  return disabled;
}

void RoutingManager::CheckLocationForRouting(location::GpsInfo const & info)
{
  if (!IsRoutingActive())
    return;

  uint64_t const revision = m_routeRevision;
  bool const hadReachedTrack = m_routingSession.HasReachedFollowedTrack();
  SessionState const state = m_routingSession.OnLocationPositionChanged(info);
  if (IsFollowingTrack() && !hadReachedTrack && m_routingSession.HasReachedFollowedTrack())
    HideTrackRouteMark(0);
  if (state == SessionState::RouteNeedRebuild && !IsFollowingTrack())
  {
    m_routingSession.RebuildRoute(mercator::FromLatLon(info.m_latitude, info.m_longitude),
                                  [this](RoutesResult const & result, RouterResultCode code)
    { OnRebuildRouteReady(result, code); }, nullptr /* needMoreMapsCallback */, nullptr /* removeRouteCallback */,
                                  RouterDelegate::kNoTimeout, SessionState::RouteRebuilding,
                                  true /* adjustToPrevRoute */);
  }

  // Keep callback delivery outside checkpoint processing. A listener may replace or close the route.
  auto callbacks = std::exchange(m_reachedRoutePointCallbacks, {});
  for (auto & callback : callbacks)
  {
    if (revision != m_routeRevision || !IsRoutingActive())
      break;
    m_pendingRoutePointCallback = std::move(callback);
    FlushRoutePointCallback();
  }
}

void RoutingManager::CallRouteBuilded(RouterResultCode code, storage::CountriesSet const & absentCountries)
{
  CHECK(m_routingBuildingCallback, ());
  m_routingBuildingCallback(code, absentCountries);
}

void RoutingManager::MatchLocationToRoute(location::GpsInfo & location, location::RouteMatchingInfo & routeMatchingInfo)
{
  if (!IsRoutingActive())
    return;

  bool const matchedToRoute = m_routingSession.MatchLocationToRoute(location, routeMatchingInfo);

  // TrackRouter rejects road-graph projections; ordinary car routes may use this fallback.
  if (!matchedToRoute && m_currentRouterType == RouterType::Vehicle)
    m_routingSession.MatchLocationToRoadGraph(location);
}

location::RouteMatchingInfo RoutingManager::GetRouteMatchingInfo(location::GpsInfo & info)
{
  CheckLocationForRouting(info);

  location::RouteMatchingInfo routeMatchingInfo;
  MatchLocationToRoute(info, routeMatchingInfo);
  return routeMatchingInfo;
}

void RoutingManager::SetDrapeEngine(ref_ptr<df::DrapeEngine> engine, bool is3dAllowed)
{
  m_drapeEngine.Set(engine);
  if (engine == nullptr)
    return;

  // Apply gps info which was set before drape engine creation.
  if (m_gpsInfoCache != nullptr)
  {
    auto routeMatchingInfo = GetRouteMatchingInfo(*m_gpsInfoCache);
    m_drapeEngine.SafeCall(&df::DrapeEngine::SetGpsInfo, *m_gpsInfoCache, m_routingSession.IsNavigable(),
                           routeMatchingInfo);
    m_gpsInfoCache.reset();
  }

  std::vector<std::string> symbols;
  symbols.reserve(kTransitSymbols.size() * 2);
  for (auto const & typePair : kTransitSymbols)
  {
    symbols.push_back(typePair.second + "-s");
    symbols.push_back(typePair.second + "-m");
  }
  m_drapeEngine.SafeCall(&df::DrapeEngine::RequestSymbolsSize, symbols,
                         [this, is3dAllowed](std::map<std::string, m2::PointF> && sizes)
  {
    GetPlatform().RunTask(Platform::Thread::Gui, [this, is3dAllowed, sizes = std::move(sizes)]() mutable
    {
      m_transitSymbolSizes = std::move(sizes);

      // In case of the engine reinitialization recover route.
      if (IsRoutingActive())
      {
        m_routingSession.RouteCall([this](RoutesResult const & result) { InsertRoute(result); });

        if (is3dAllowed && m_routingSession.IsFollowing())
          m_drapeEngine.SafeCall(&df::DrapeEngine::EnablePerspective);
      }
    });
  });
}

std::optional<RouteElevationData> RoutingManager::GetRouteElevationData() const
{
  RouteElevationData data;
  if (IsPreviewingTrack())
  {
    auto const & session = *m_followSession;
    auto const & source = *session.m_source;
    auto const entryLine = session.m_entry.m_line;
    bool const reverse = session.m_info.m_reversed;
    double const distanceOnLine = session.m_info.m_entryDistanceM - source.GetCumulativeLengths()[entryLine].front();
    ElevationInfo::Section const section{entryLine, distanceOnLine, session.m_destinationLine, reverse};
    auto const [statistics, elevationInfo] = source.GetStatisticsAndElevationInfo(&section);
    if (!elevationInfo)
      return std::nullopt;
    data.m_followedSection = elevationInfo->GetChartSection(section);
    data.m_elevationInfo = *elevationInfo;
    data.m_statistics = statistics;
    return data;
  }

  auto const * route = m_routingSession.GetRoute();
  if (!route || !route->IsValid() || !route->HaveAltitudes())
    return std::nullopt;

  geometry::Altitudes altitudes;
  route->GetAltitudes(altitudes);

  data.m_elevationInfo.Assign(route->GetSegDistanceMeters(), altitudes);
  data.m_elevationInfo.Simplify();
  if (!std::ranges::any_of(data.m_elevationInfo.GetLines().front(),
                           [](auto const & point) { return point.m_altitude != geometry::kDefaultAltitudeMeters; }))
  {
    return std::nullopt;
  }
  auto const info = data.m_elevationInfo.CalculateAltitudesInfo(ElevationInfo::kDefThresholdMWM);
  data.m_statistics.m_ascent = info.GetTotalAscent();
  data.m_statistics.m_descent = info.GetTotalDescent();
  data.m_statistics.m_minElevation = info.m_minAltitude;
  data.m_statistics.m_maxElevation = info.m_maxAltitude;
  return data;
}

std::optional<ElevationInfo::ChartSection> RoutingManager::GetTrackPreviewSectionAt(double distanceMeters) const
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  if (!IsPreviewingTrack())
    return std::nullopt;
  auto const & session = *m_followSession;
  auto const & source = *session.m_source;
  auto const * elevation = source.GetElevationInfo();
  if (!elevation)
    return std::nullopt;
  distanceMeters = std::clamp(distanceMeters, 0.0, source.GetLengthMeters());
  // Keep the accepted side when two lines share a chart distance at a gap.
  auto const entry =
      distanceMeters == session.m_info.m_entryDistanceM ? session.m_entry : ResolveTrackEntryAt(source, distanceMeters);
  bool reverse = session.m_info.m_reversed;
  size_t destinationLine = session.m_destinationLine;
  if (entry != session.m_entry)
  {
    if (!HasRemainingTrackGeometry(source.GetData().m_geometry, entry, reverse))
      reverse = !reverse;
    destinationLine = GetTrackSectionEnd(source.GetData().m_geometry, entry.m_line, reverse).m_line;
  }
  double const distanceOnLine = distanceMeters - source.GetCumulativeLengths()[entry.m_line].front();
  return elevation->GetChartSection({entry.m_line, distanceOnLine, destinationLine, reverse});
}

std::optional<m2::PointD> RoutingManager::GetRoutePointAtDistance(double distanceMeters) const
{
  if (IsPreviewingTrack())
  {
    if (distanceMeters == m_followSession->m_info.m_entryDistanceM)
      return m_followSession->m_data->m_points.front().GetPoint();
    return m_followSession->m_source->GetPoint(distanceMeters);
  }
  auto const * route = m_routingSession.GetRoute();
  if (!route || !route->IsValid())
    return std::nullopt;

  auto const & distances = route->GetSegDistanceMeters();
  auto const & points = route->GetPoly().GetPoints();
  auto const point = m2::InterpolatePointAtDistance(distances, points, distanceMeters);
  return route->IsTrack() ? mercator::NearestWorldCopy(point, 0.0) : point;
}

void RoutingManager::SetRouter(RouterType type)
{
  CHECK_THREAD_CHECKER(m_threadChecker, ("SetRouter"));

  // A profile preference can be saved after SDK setup, before asynchronous routing initialization.
  // Init() installs GetLastUsedRouter().
  if (!m_numMwmIDs)
  {
    SetLastUsedRouter(type);
    return;
  }

  // Close track navigation before installing the regular router, even when its type is unchanged.
  if (IsFollowingTrack())
  {
    m_followSession.reset();
    CloseRouting(false /* removeRoutePoints */);
  }
  else if (m_currentRouterType == type)
    return;

  m_pendingApiRoute.reset();
  // Hide preview.
  HidePreviewSegments();

  SetLastUsedRouter(type);
  SetRouterImpl(type);
}

// static
uint32_t RoutingManager::InvalidRoutePointsTransactionId()
{
  return kInvalidTransactionId;
}

uint32_t RoutingManager::GenerateRoutePointsTransactionId() const
{
  static uint32_t id = kInvalidTransactionId + 1;
  return id++;
}

uint32_t RoutingManager::OpenRoutePointsTransaction()
{
  CHECK(!IsFollowingTrack(), ("Route-point transactions require regular route planning"));
  auto const id = GenerateRoutePointsTransactionId();
  m_routePointsTransactions[id].m_routeMarks = GetRoutePoints();
  return id;
}

void RoutingManager::ApplyRoutePointsTransaction(uint32_t transactionId)
{
  if (m_routePointsTransactions.find(transactionId) == m_routePointsTransactions.end())
    return;

  // If we apply a transaction we can remove all earlier transactions.
  // Newer transactions remain available to be applied or cancelled.
  for (auto it = m_routePointsTransactions.begin(); it != m_routePointsTransactions.end();)
    if (it->first <= transactionId)
      it = m_routePointsTransactions.erase(it);
    else
      ++it;
}

void RoutingManager::CancelRoutePointsTransaction(uint32_t transactionId)
{
  auto const it = m_routePointsTransactions.find(transactionId);
  if (it == m_routePointsTransactions.end())
    return;
  auto routeMarks = it->second.m_routeMarks;

  // If we cancel a transaction we must remove all later transactions.
  for (auto it = m_routePointsTransactions.begin(); it != m_routePointsTransactions.end();)
    if (it->first >= transactionId)
      it = m_routePointsTransactions.erase(it);
    else
      ++it;

  // Revert route points.
  AdvanceRouteRevision();
  ASSERT(m_bmManager != nullptr, ());
  auto editSession = m_bmManager->GetEditSession();
  editSession.ClearGroup(UserMark::Type::ROUTING);
  RoutePointsLayout routePoints(*m_bmManager);
  for (auto & markData : routeMarks)
    routePoints.AddRoutePoint(std::move(markData));
}

bool RoutingManager::HasSavedRoutePoints() const
{
  auto const fileName = GetPlatform().SettingsPathForFile(kRoutePointsFile);
  return GetPlatform().IsFileExistsByFullPath(fileName);
}

std::vector<RouteMarkData> RoutingManager::ReadAndDeleteSavedRoutePoints() const
{
  if (!HasSavedRoutePoints())
    return {};

  auto const fileName = GetPlatform().SettingsPathForFile(kRoutePointsFile);
  // Consume the file before applying points and notifying mark observers.
  SCOPE_GUARD(routePointsFileGuard, [&fileName] { FileWriter::DeleteFileX(fileName); });
  try
  {
    std::string data;
    ReaderPtr<Reader>(GetPlatform().GetReader(fileName)).ReadAsString(data);
    return DeserializeRoutePoints(data);
  }
  catch (RootException const & ex)
  {
    // Recovery is optional; file read errors must not prevent opening the map.
    LOG(LWARNING, ("Loading route points failed:", ex.Msg()));
    return {};
  }
}

bool RoutingManager::LoadRoutePoints()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  ASSERT(m_bmManager != nullptr, ());
  if (IsRoutingActive() || !m_bmManager->GetUserMarkIds(UserMark::Type::ROUTING).empty())
    return false;

  auto points = ReadAndDeleteSavedRoutePoints();
  if (points.empty())
    return false;

  bool routeUsedPosition = false;
  auto const & myPosMark = m_bmManager->MyPositionMark();
  auto editSession = m_bmManager->GetEditSession();
  // Saved points have no intermediate indices; replay their order without optimization.
  for (auto & p : points)
  {
    bool const positionStart = p.m_replaceWithMyPositionAfterRestart && p.m_pointType == RouteMarkType::Start;
    routeUsedPosition |= positionStart;
    if (positionStart && myPosMark.HasPosition())
    {
      RouteMarkData startPt;
      startPt.m_pointType = RouteMarkType::Start;
      startPt.m_isMyPosition = true;
      startPt.m_title = m_callbacks.m_stringsBundleGetter().GetString("core_my_position");
      startPt.m_position = myPosMark.GetPivot();
      AddRoutePoint(std::move(startPt), false /* optimize */);
    }
    else
    {
      AddRoutePoint(std::move(p), false /* optimize */);
    }
  }

  // An imminent first position fix can replace the saved My Position origin.
  if (routeUsedPosition && !myPosMark.HasPosition())
    m_loadRoutePointsTimestamp = std::chrono::steady_clock::now();
  return true;
}

void RoutingManager::SaveRoutePoints()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  auto points = GetRoutePointsToSave();
  if (points.empty())
  {
    DeleteSavedRoutePoints();
    return;
  }

  try
  {
    auto const fileName = GetPlatform().SettingsPathForFile(kRoutePointsFile);
    FileWriter writer(fileName);
    std::string const pointsData = SerializeRoutePoints(points);
    writer.Write(pointsData.c_str(), pointsData.length());
  }
  catch (RootException const & ex)
  {
    LOG(LWARNING, ("Saving route points failed:", ex.Msg()));
  }
}

std::vector<RouteMarkData> RoutingManager::GetRoutePointsToSave() const
{
  auto points = GetRoutePoints();
  if (points.size() < 2 || points.back().m_isPassed)
    return {};

  std::vector<RouteMarkData> result;
  result.reserve(points.size());

  // Resume from the last passed point, or the original start when none was passed.
  result.emplace_back(GetLastPassedPoint(m_bmManager, points));

  for (auto & p : points)
  {
    // Here we skip passed points and the start point.
    if (p.m_isPassed || p.m_pointType == RouteMarkType::Start)
      continue;

    result.push_back(std::move(p));
  }

  if (result.size() < 2)
    return {};

  return result;
}

void RoutingManager::OnExtrapolatedLocationUpdate(location::GpsInfo const & info)
{
  location::GpsInfo gpsInfo(info);
  if (!m_drapeEngine)
    m_gpsInfoCache = std::make_unique<location::GpsInfo>(gpsInfo);

  auto routeMatchingInfo = GetRouteMatchingInfo(gpsInfo);
  m_drapeEngine.SafeCall(&df::DrapeEngine::SetGpsInfo, gpsInfo, m_routingSession.IsNavigable(), routeMatchingInfo);
}

void RoutingManager::DeleteSavedRoutePoints()
{
  CHECK_THREAD_CHECKER(m_threadChecker, ());
  Platform::RemoveFileIfExists(GetPlatform().SettingsPathForFile(kRoutePointsFile));
}

void RoutingManager::UpdatePreviewMode()
{
  SetSubroutesVisibility(false /* visible */);
  HidePreviewSegments();
  ShowPreviewSegments(GetRoutePoints());
}

void RoutingManager::CancelPreviewMode()
{
  SetSubroutesVisibility(true /* visible */);
  HidePreviewSegments();
}

void RoutingManager::ShowPreviewSegments(std::vector<RouteMarkData> const & routePoints)
{
  df::DrapeEngineLockGuard lock(m_drapeEngine);
  if (!lock)
    return;

  for (size_t i = 1; i < routePoints.size(); ++i)
    lock.Get()->AddRoutePreviewSegment(routePoints[i - 1].m_position, routePoints[i].m_position);
}

void RoutingManager::HidePreviewSegments()
{
  m_drapeEngine.SafeCall(&df::DrapeEngine::RemoveAllRoutePreviewSegments);
}

void RoutingManager::CancelRecommendation(Recommendation recommendation)
{
  if (recommendation == Recommendation::RebuildAfterPointsLoading)
    m_loadRoutePointsTimestamp = std::chrono::steady_clock::time_point();
}

TransitRouteInfo RoutingManager::GetTransitRouteInfo() const
{
  std::lock_guard<std::mutex> lock(m_drapeSubroutesMutex);
  return m_transitRouteInfo;
}

void RoutingManager::SetSubroutesVisibility(bool visible)
{
  df::DrapeEngineLockGuard lock(m_drapeEngine);
  if (!lock)
    return;

  std::lock_guard<std::mutex> lockSubroutes(m_drapeSubroutesMutex);
  for (auto const & subrouteId : m_drapeSubroutes)
    lock.Get()->SetSubrouteVisibility(subrouteId, visible);
}

bool RoutingManager::IsSpeedCamLimitExceeded() const
{
  return m_routingSession.IsSpeedCamLimitExceeded();
}
