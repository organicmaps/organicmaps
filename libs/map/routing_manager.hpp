#pragma once

#include "map/bookmark_manager.hpp"
#include "map/elevation_info.hpp"
#include "map/extrapolation/extrapolator.hpp"
#include "map/routing_mark.hpp"
#include "map/track_follow_data.hpp"
#include "map/track_statistics.hpp"
#include "map/transit/transit_display.hpp"
#include "map/transit/transit_reader.hpp"

#include "routing/following_info.hpp"
#include "routing/route.hpp"
#include "routing/router.hpp"
#include "routing/routing_callbacks.hpp"
#include "routing/routing_session.hpp"
#include "routing/speed_camera_manager.hpp"
#include "routing/track_router.hpp"

#include "storage/storage_defines.hpp"

#include "drape_frontend/drape_engine_safe_ptr.hpp"

#include "drape/pointers.hpp"

#include "base/thread_checker.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace storage
{
class CountryInfoGetter;
}

namespace routing
{
class NumMwmIds;
}

class DataSource;
class Track;

namespace power_management
{
class PowerManager;
}

struct RoutePointInfo
{
  std::string m_name;
  RouteMarkType m_markType = RouteMarkType::Start;
  size_t m_intermediateIndex = 0;
  bool m_isPassed = false;
  bool m_isMyPosition = false;
  m2::PointD m_position;
};

/// Captured track details remain valid after the source is edited or deleted.
struct FollowedTrackInfo
{
  kml::TrackId m_id = kml::kInvalidTrackId;
  std::string m_name;
  /// Captured distance along the full source, independent of the map selection.
  double m_entryDistanceM = 0.0;
  /// Travel runs toward the beginning of the recorded section.
  bool m_reversed = false;
  /// The destination borders a gap inside the recorded track.
  bool m_endsAtGap = false;
  /// The selected entry supports travel in the opposite direction.
  bool m_canReverse = false;
  /// The router type the track is followed and rendered as (never Transit or Ruler).
  routing::RouterType m_profile = routing::RouterType::Vehicle;
};

/// A refused command preserves the current routing session.
enum class FollowTrackResult
{
  Ok,
  /// The requested live source track does not exist.
  NoTrack,
  /// The current build or navigation state prevents this operation.
  Busy,
  /// The selection does not identify a valid occurrence in its source.
  InvalidSelection,
  /// No horizontal geometry remains in the requested direction.
  NoRemainingGeometry,
};

std::string DebugPrint(FollowTrackResult result);

struct RouteElevationData
{
  ElevationInfo m_elevationInfo;
  std::optional<ElevationInfo::ChartSection> m_followedSection;
  TrackStatistics m_statistics;
};

class RoutingManager final
{
public:
  using RoutePointCallback = std::function<void(std::string const &)>;

  class Delegate
  {
  public:
    virtual void OnRouteFollow(routing::RouterType type) = 0;
    virtual ~Delegate() = default;
  };

  /// @todo Refactor and replace with the single interface of multiple function-members.
  struct Callbacks
  {
    using DataSourceGetterFn = std::function<DataSource &()>;
    using CountryInfoGetterFn = std::function<storage::CountryInfoGetter const &()>;
    using CountryParentNameGetterFn = std::function<std::string(std::string const &)>;
    using GetStringsBundleFn = std::function<StringsBundle const &()>;
    using PowerManagerGetter = std::function<power_management::PowerManager const &()>;

    template <typename DataSourceGetter, typename CountryInfoGetter, typename CountryParentNameGetter,
              typename StringsBundleGetter, typename PowerManagerGetter>
    Callbacks(DataSourceGetter && dataSourceGetter, CountryInfoGetter && countryInfoGetter,
              CountryParentNameGetter && countryParentNameGetter, StringsBundleGetter && stringsBundleGetter,
              PowerManagerGetter && powerManagerGetter)
      : m_dataSourceGetter(std::forward<DataSourceGetter>(dataSourceGetter))
      , m_countryInfoGetter(std::forward<CountryInfoGetter>(countryInfoGetter))
      , m_countryParentNameGetterFn(std::forward<CountryParentNameGetter>(countryParentNameGetter))
      , m_stringsBundleGetter(std::forward<StringsBundleGetter>(stringsBundleGetter))
      , m_powerManagerGetter(std::forward<PowerManagerGetter>(powerManagerGetter))
    {}

    DataSourceGetterFn m_dataSourceGetter;
    CountryInfoGetterFn m_countryInfoGetter;
    CountryParentNameGetterFn m_countryParentNameGetterFn;
    GetStringsBundleFn m_stringsBundleGetter;
    PowerManagerGetter m_powerManagerGetter;
  };

  using RouteBuildingCallback = std::function<void(routing::RouterResultCode, storage::CountriesSet const &)>;
  using RouteSpeedCamShowCallback = std::function<void(m2::PointD const &, double)>;
  using RouteSpeedCamsClearCallback = std::function<void()>;
  using TrackEntryTapCallback = std::function<void()>;

  using RouteStartBuildCallback = std::function<void(std::vector<RouteMarkData> const & points)>;

  enum class Recommendation
  {
    // It can be recommended if location is found almost immediately
    // after restoring route points from file. In this case we can
    // rebuild route using "my position".
    RebuildAfterPointsLoading = 0,
  };
  using RouteRecommendCallback = std::function<void(Recommendation)>;

  RoutingManager(Callbacks && callbacks, Delegate & delegate);
  void Init(std::shared_ptr<routing::NumMwmIds> ptr);

  void SetBookmarkManager(BookmarkManager * bmManager);
  void SetTransitManager(TransitReadManager * transitManager);

  routing::RoutingSession const & RoutingSession() const { return m_routingSession; }
  routing::RoutingSession & RoutingSession() { return m_routingSession; }
  void SetRouter(routing::RouterType type);
  routing::RouterType GetRouter() const { return m_currentRouterType; }
  bool IsRoutingActive() const { return m_routingSession.IsActive(); }
  bool IsRouteBuilt() const { return m_routingSession.IsBuilt(); }
  bool IsWaitingForApiPosition() const { return m_pendingApiRoute != nullptr; }
  bool IsRouteBuilding() const { return IsWaitingForApiPosition() || m_routingSession.IsBuilding(); }
  bool IsRouteRebuildingOnly() const { return m_routingSession.IsRebuildingOnly(); }
  bool IsRouteFinished() const { return m_routingSession.IsFinished(); }
  bool IsOnRoute() const { return m_routingSession.IsOnRoute(); }
  bool IsRoutingFollowing() const { return m_routingSession.IsFollowing(); }
  bool IsRouteValid() const { return m_routingSession.IsRouteValid(); }
  /// Identifies the itinerary across edits, builds, and closure, including identical replacement requests.
  uint64_t GetRouteRevision() const
  {
    CHECK_THREAD_CHECKER(m_threadChecker, ());
    return m_routeRevision;
  }
  // Requires routing initialization and a regular routing mode; builds from editable route points.
  void BuildRoute(uint32_t timeoutSec = routing::RouterDelegate::kNoTimeout);
  /// Replaces the itinerary and builds a full-route preview with the requested initial direction.
  void BuildApiRoute(routing::RouterType type, std::vector<RouteMarkData> points, bool optimize,
                     m2::PointD const & startDirection, bool positionPending);
  /// A new link or leaving the app invalidates a navigation request waiting for its origin.
  void CancelPendingApiRoute();
  bool HaveRoutePlanningOptionsChanged() const;
  void SetUserCurrentPosition(m2::PointD const & position);
  void ResetRoutingSession();
  // Built routes track progress before Start too. Explicit-origin previews opt out of that tracking.
  bool DisableFollowMode();
  kml::TrackId SaveRoute();

  void SetRouteBuildingListener(RouteBuildingCallback const & buildingCallback)
  {
    m_routingBuildingCallback = buildingCallback;
  }

  void SetRouteSpeedCamShowListener(RouteSpeedCamShowCallback const & speedCamShowCallback)
  {
    m_routeSpeedCamShowCallback = speedCamShowCallback;
  }

  void SetRouteSpeedCamsClearListener(RouteSpeedCamsClearCallback const & speedCamsClearCallback)
  {
    m_routeSpeedCamsClearCallback = speedCamsClearCallback;
  }

  void SetRouteProgressListener(routing::ProgressCallback const & progressCallback)
  {
    m_routingSession.SetProgressCallback(progressCallback);
  }
  void SetRouteRecommendationListener(RouteRecommendCallback const & recommendCallback)
  {
    m_routeRecommendCallback = recommendCallback;
  }
  // Platform commands report the track builds they start. A map tap starts one inside the core, so it notifies here.
  void SetTrackEntryTapListener(TrackEntryTapCallback const & callback) { m_trackEntryTapCallback = callback; }
  // Track navigation requires a current position and completes any approach build before following.
  void FollowRoute();
  void CloseRouting(bool removeRoutePoints);

  // Follow the connected section forward, or backward when only that direction has geometry.
  // Active navigation and a pending Start return Busy.
  // Requires routing initialization. Accepted previews use the route-building callbacks.
  FollowTrackResult NavigateTrack(kml::TrackId trackId);
  // The following preview edits require a captured session.
  // Return to the captured preview.
  FollowTrackResult ResetFollowedTrackToPlanning();
  // Clamp a finite source distance to the full track, preserving profile and viewport.
  // Keep the direction unless only the opposite side of the entry has geometry.
  // At a gap the exact accepted distance keeps its section. Other distances use source order.
  FollowTrackResult UpdateFollowedTrackEntryAt(double distanceM);
  // Move a track preview's entry to the source point within |touchRect| nearest to its center.
  // Returns false, leaving the tap to the place page, when it misses the track or the preview rejects that entry.
  bool TryTapOnFollowedTrack(m2::RectD const & touchRect);
  // Near a loop trailhead reverse from the other recorded endpoint. Elsewhere keep the captured entry.
  FollowTrackResult ReverseFollowedTrack();
  // Change this preview's profile (Vehicle, Bicycle or Pedestrian) without writing global defaults.
  FollowTrackResult SetFollowTrackProfile(routing::RouterType type);
  bool IsFollowingTrack() const { return m_followSession.has_value(); }
  // A requested Start waits for the approach build before native following can begin.
  bool IsStartingFollowedTrack() const { return m_followSession && m_followSession->m_startWhenReady; }
  /// Borrowed on the GUI thread until the follow session changes or closes.
  /// Returns nullptr when there is no follow session.
  FollowedTrackInfo const * GetFollowedTrackInfo() const
  {
    return m_followSession ? &m_followSession->m_info : nullptr;
  }
  // Profile for route presentation and camera behavior, including a track session's local choice.
  routing::RouterType GetRenderRouterType() const;

  /// \brief Activate alternative |idx| (typically triggered by tapping its ETA balloon).
  /// Returns false if the index is out of range, already active, or its adjustment caches are
  /// unavailable or belong to another result. Re-renders the drape to highlight the selected variant.
  bool SwapActiveAlternative(size_t idx);

  /// \brief Hit-tests |mercator| against the alternative-route polylines. If one is closer than
  /// a tap-area threshold (kTapPixels * |mercatorPerPixel|), swaps it to active and returns true.
  /// No-op when navigation is active (alts aren't drawn then) or there are no alternatives.
  bool TryTapOnAlternativeRoute(m2::PointD const & mercator, double mercatorPerPixel);
  void GetRouteFollowingInfo(routing::FollowingInfo & info) const { m_routingSession.GetRouteFollowingInfo(info); }

  TransitRouteInfo GetTransitRouteInfo() const;

  m2::PointD GetRouteEndPoint() const { return m_routingSession.GetEndPoint(); }
  /// Returns the most situable router engine type.
  routing::RouterType GetBestRouter(m2::PointD const & startPoint, m2::PointD const & finalPoint) const;
  routing::RouterType GetLastUsedRouter() const;
  void SetLastUsedRouter(routing::RouterType type);
  // Sound notifications for turn instructions.
  void EnableTurnNotifications(bool enable) { m_routingSession.EnableTurnNotifications(enable); }
  bool AreTurnNotificationsEnabled() const { return m_routingSession.AreTurnNotificationsEnabled(); }
  /// \brief Sets a locale for TTS.
  /// \param locale is a string with locale code. For example "en", "ru", "zh-Hant" and so on.
  /// \note See data/sound-strings/ for the available locales.
  void SetTurnNotificationsLocale(std::string const & locale) { m_routingSession.SetTurnNotificationsLocale(locale); }
  /// @return current TTS locale. For example "en", "ru", "zh-Hant" and so on.
  /// In case of error returns an empty string.
  /// \note The method returns correct locale after SetTurnNotificationsLocale has been called.
  /// If not, it returns an empty string.
  std::string GetTurnNotificationsLocale() const { return m_routingSession.GetTurnNotificationsLocale(); }
  // @return polyline of the route.
  m2::PolylineD const & GetRoutePolyline() const { return m_routingSession.GetRoute()->GetPoly(); }
  // @return generated turns on the route.
  std::vector<routing::turns::TurnItem> GetTurnsOnRouteForTests() const
  {
    std::vector<routing::turns::TurnItem> turns;
    m_routingSession.GetRoute()->GetTurnsForTesting(turns);
    return turns;
  }

  Callbacks & GetCallbacksForTests() { return m_callbacks; }

  /// Consume the initial track approach without polling maneuver or departure speech.
  std::string GenerateTrackApproachNotification();

  /// \brief Adds to @param notifications strings - notifications, which are ready to be
  /// pronounced to end user right now.
  /// Adds notifications about turns and speed camera on the road.
  /// \param announceStreets is true when TTS street names should be pronounced
  ///
  /// \note Current notifications will be deleted after call and second call
  /// will not return previous data, only newer.
  void GenerateNotifications(std::vector<std::string> & notifications, bool announceStreets);

  /// Appends an intermediate stop before the finish, ignoring markData.m_intermediateIndex; Start/Finish replace the
  /// existing endpoint instead. A new stop is dropped at capacity, except when it takes over an existing My Position
  /// mark. optimize places only the new stop at the predicted position (needs both endpoints, ignored in Ruler mode,
  /// still applied while following). Returns false when a new point cannot be added at capacity.
  bool AddRoutePoint(RouteMarkData && markData, bool optimize);
  /// Replaces an existing slot without optimization. If the target is gone, adds the point normally; otherwise the
  /// target slot's current type overrides markData.
  void ReplaceRoutePoint(RouteMarkType type, size_t intermediateIndex, RouteMarkData && markData);
  /// A pending pick follows its mark through optimization. A removed mark cancels the pick.
  bool ReplaceRoutePoint(kml::MarkId id, RouteMarkData && markData);
  /// Reorders stops after the last passed mark in place, keeping endpoints, passed marks, and earlier stops fixed.
  /// Returns whether the order changed; the caller rebuilds. No-op while following, in Ruler mode, or without
  /// both endpoints.
  bool OptimizeRoutePoints();

  bool ContinueRouteToPoint(RouteMarkData && markData);
  std::vector<RouteMarkData> GetRoutePoints() const;
  /// Attach only while a UI can open links. Attaching delivers the latest pending stop callback.
  void SetRoutePointCallback(RoutePointCallback && callback);
  size_t GetRoutePointsCount() const;
  void RemoveRoutePoint(RouteMarkType type, size_t intermediateIndex = 0);
  void RemoveRoutePoints();
  void RemoveIntermediateRoutePoints();
  void RemovePassedRoutePoints();
  void MoveRoutePoint(size_t currentIndex, size_t targetIndex);
  /// Reverses the complete route, including intermediate points. Returns false without changing points if either
  /// endpoint is missing.
  bool ReverseRoutePoints();
  /// order[i] is the current index of the point to put at position i.
  /// Returns false without changes if a delayed drop targets a stale revision.
  bool ReorderRoutePoints(uint64_t revision, std::span<int const> order);
  void HideRoutePoint(RouteMarkType type, size_t intermediateIndex = 0);
  bool CouldAddIntermediatePoint() const;
  bool IsMyPosition(RouteMarkType type, size_t intermediateIndex = 0);

  void RemoveRoute(bool deactivateFollowing);

  void CheckLocationForRouting(location::GpsInfo const & info);
  void CallRouteBuilded(routing::RouterResultCode code, storage::CountriesSet const & absentCountries);
  void OnBuildRouteReady(routing::RoutesResult const & result, routing::RouterResultCode code);
  void OnRebuildRouteReady(routing::RoutesResult const & result, routing::RouterResultCode code);
  void OnNeedMoreMaps(uint64_t routeId, storage::CountriesSet const & absentCountries);
  void OnRemoveRoute(routing::RouterResultCode code);
  void OnRoutePointPassed(RouteMarkType type, size_t intermediateIndex);
  void OnLocationUpdate(location::GpsInfo const & info);
  void OnLocationLost();

  routing::SpeedCameraManager & GetSpeedCamManager() { return m_routingSession.GetSpeedCamManager(); }
  bool IsSpeedCamLimitExceeded() const;

  void SetTurnNotificationsUnits(measurement_utils::Units const units)
  {
    m_routingSession.SetTurnNotificationsUnits(units);
  }
  void SetDrapeEngine(ref_ptr<df::DrapeEngine> engine, bool is3dAllowed);

  // Preview charts show the full source profile with elevation totals for the followed section.
  // Navigation charts use the active route.
  // Returns nullopt when chart geometry or useful complete altitudes are unavailable.
  std::optional<RouteElevationData> GetRouteElevationData() const;

  // Read-only prospective chart section. Preserves the accepted entry, route and profile.
  // Uses the preview's direction, or its opposite at an endpoint with no remaining geometry.
  std::optional<ElevationInfo::ChartSection> GetTrackPreviewSectionAt(double distanceMeters) const;

  // Resolve a finite chart distance on the same geometry as GetRouteElevationData().
  // The accepted preview entry identifies its section at a shared boundary distance.
  std::optional<m2::PointD> GetRoutePointAtDistance(double distanceMeters) const;

  uint32_t OpenRoutePointsTransaction();
  void ApplyRoutePointsTransaction(uint32_t transactionId);
  void CancelRoutePointsTransaction(uint32_t transactionId);
  static uint32_t InvalidRoutePointsTransactionId();

  /// \returns true if there are route points saved in file and false otherwise.
  bool HasSavedRoutePoints() const;
  /// Synchronously restores into an empty, inactive itinerary on the GUI thread. Returns whether points were restored.
  /// Leaves recovery untouched while an itinerary is present or active; consumes the file after a read attempt.
  bool LoadRoutePoints();
  /// Saves remaining route points synchronously on the GUI thread; incomplete or finished routes discard recovery.
  void SaveRoutePoints();
  /// Deletes saved recovery synchronously on the GUI thread.
  void DeleteSavedRoutePoints();

  void UpdatePreviewMode();
  void CancelPreviewMode();

private:
  struct FollowSession;

  void SetRouterImpl(routing::RouterType type);
  void ReplaceRoutePoints(routing::RouterType type, std::vector<RouteMarkData> points, bool optimize);
  void BuildRouteImpl(uint32_t timeoutSec, m2::PointD const & startDirection, bool fitToViewport);
  void AdvanceRouteRevision();
  void FinishPositionWait(routing::RouterResultCode code);

  FollowTrackResult CheckFollowedTrackEditable(bool allowFollowing = false) const;
  bool IsPreviewingTrack() const { return m_followSession && !IsRoutingFollowing(); }

  FollowTrackResult BuildFollowedTrack(std::shared_ptr<Track const> source, TrackSourcePosition entry,
                                       double entryDistanceM, bool reverse, routing::RouterType profile,
                                       bool keepViewport = false);
  FollowTrackResult UpdateFollowedTrackEntry(TrackSourcePosition const & entry, double entryDistanceM);
  void InstallFollowedTrack(FollowSession session, bool keepViewport = false);
  void HideTrackRouteMark(size_t checkpointIndex);
  void BuildFollowedTrackPreview(std::vector<m2::PointD> checkpoints, std::optional<m2::PointD> const & position);
  std::optional<m2::PointD> GetLatestGpsPosition() const;

  struct RoadInfo
  {
    m2::PointD m_startPoint;
    FeatureID m_featureId;
    // Span length in metres, or zero for point warnings.
    double m_distance = 0.0;
  };
  using RoadWarningsCollection = std::map<RoadWarningMarkType, std::vector<RoadInfo>>;

  MwmSet::MwmId GetMwmId(routing::NumMwmId numMwmId) const;

  /// \brief Draws the active route and, during preview, its dimmed alternatives.
  /// Creates road-warning marks for all displayed routes.
  /// \returns true if any displayed car route has an avoidable warning (toll/ferry/dirty),
  /// which triggers RouterResultCode::HasWarnings.
  bool InsertRoute(routing::RoutesResult const & result);

  // Helper: build drape subroutes for a single route. |isActive| controls styling
  // (alternatives are dimmed). |roadWarnings| is appended for every route (active and alternatives)
  // so warning marks of all routes are shown together.
  void InsertSingleRoute(routing::RouteBase const & route, bool isActive, double depthOffset,
                         std::shared_ptr<TransitRouteDisplay> const & transitRouteDisplay,
                         RoadWarningsCollection & roadWarnings);

  // Point warnings (gate/lift_gate): barrier nodes precomputed on the routing thread and stored in
  // the route (see routing::RouteBase::GetWarnings); here we just map them to mark types.
  void CollectRoadPointWarnings(routing::RouteBase const & route, RoadWarningsCollection & roadWarnings);
  void CreateRoadWarningMarks(RoadWarningsCollection && roadWarnings);

  // Creates an ETA balloon (RouteAltMark) at the midpoint of each route variant in |result|.
  // Active variant uses the route palette; alternatives use a dimmer palette.
  void CreateRouteAltMarks(routing::RoutesResult const & result);

  // Synchronously remove the alternative-route subroutes from drape and clear the alt ETA
  // balloons when rebuilding or entering navigation. The active route is left untouched.
  void ClearAlternativeRoutes();

  // Match GPS to the active route, allowing ordinary car routes to fall back to the road graph.
  void MatchLocationToRoute(location::GpsInfo & info, location::RouteMatchingInfo & routeMatchingInfo);
  location::RouteMatchingInfo GetRouteMatchingInfo(location::GpsInfo & info);
  uint32_t GenerateRoutePointsTransactionId() const;

  void SetPointsFollowingMode(bool enabled);

  /// Places |added| among the unpassed stops, keeping their relative order, or re-inserts all of them if it is null.
  /// Returns whether any stop index changed.
  bool ReorderIntermediatePoints(RoutePointsLayout & layout, RouteMarkPoint const * added);
  void FlushRoutePointCallback();

  void ShowPreviewSegments(std::vector<RouteMarkData> const & routePoints);
  void HidePreviewSegments();

  void SetSubroutesVisibility(bool visible);

  void CancelRecommendation(Recommendation recommendation);
  void ClearRoutePoints();

  std::vector<RouteMarkData> ReadAndDeleteSavedRoutePoints() const;
  std::vector<RouteMarkData> GetRoutePointsToSave() const;

  void OnExtrapolatedLocationUpdate(location::GpsInfo const & info);

  RouteBuildingCallback m_routingBuildingCallback;
  RouteSpeedCamShowCallback m_routeSpeedCamShowCallback;
  RouteSpeedCamsClearCallback m_routeSpeedCamsClearCallback;
  RouteRecommendCallback m_routeRecommendCallback;
  TrackEntryTapCallback m_trackEntryTapCallback;
  Callbacks m_callbacks;
  df::DrapeEngineSafePtr m_drapeEngine;
  routing::RouterType m_currentRouterType = routing::RouterType::Count;
  routing::RoutingSession m_routingSession;
  Delegate & m_delegate;

  BookmarkManager * m_bmManager = nullptr;
  extrapolation::Extrapolator m_extrapolator;

  struct FollowSession
  {
    std::vector<m2::PointD> GetCheckpoints() const;

    FollowedTrackInfo m_info;
    std::shared_ptr<Track const> m_source;
    TrackSourcePosition m_entry;
    size_t m_destinationLine;
    // Reverse starts at m_entry or at the other endpoint of a loop. Empty when neither gives a route.
    std::optional<TrackSourcePosition> m_reverseEntry;
    std::shared_ptr<routing::TrackFollowingData const> m_data;
    bool m_keepViewport = false;
    bool m_startWhenReady = false;
  };
  std::optional<FollowSession> m_followSession;
  // Display-only marks in routing checkpoint order, starting at the track entry.
  std::vector<kml::MarkId> m_trackRouteMarks;
  // Explicit track-profile choices survive session teardown without changing road-router defaults.
  std::optional<routing::RouterType> m_lastTrackProfile;

  std::vector<dp::DrapeID> m_drapeSubroutes;
  mutable std::mutex m_drapeSubroutesMutex;
  RoutePointCallback m_routePointCallback;
  std::vector<std::string> m_reachedRoutePointCallbacks;
  // Latest stop awaiting a foreground UI; replacement itineraries discard it.
  std::string m_pendingRoutePointCallback;
  // Imported itineraries request a full-route preview; ordinary stop edits keep the current viewport.
  bool m_fitRouteToViewport = false;

  std::unique_ptr<location::GpsInfo> m_gpsInfoCache;

  TransitRouteInfo m_transitRouteInfo;

  struct RoutePointsTransaction
  {
    std::vector<RouteMarkData> m_routeMarks;
  };
  std::map<uint32_t, RoutePointsTransaction> m_routePointsTransactions;
  // Identifies the plan for route observers and delayed navigation confirmations.
  uint64_t m_routeRevision = 0;
  struct PendingApiRoute
  {
    m2::PointD m_startDirection;
    bool m_optimize;
  };
  std::shared_ptr<PendingApiRoute> m_pendingApiRoute;
  std::chrono::steady_clock::time_point m_loadRoutePointsTimestamp;
  std::map<std::string, m2::PointF> m_transitSymbolSizes;

  std::shared_ptr<routing::NumMwmIds> m_numMwmIDs;
  std::shared_ptr<m4::Tree<routing::NumMwmId>> m_numMwmTree;

  TransitReadManager * m_transitReadManager = nullptr;

  DECLARE_THREAD_CHECKER(m_threadChecker);
};
