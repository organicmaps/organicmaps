#import "MWMRouter.h"
#import "MWMAlertViewController+CPP.h"
#import "MWMCoreRouterType.h"
#import "MWMFrameworkListener.h"
#import "MWMFrameworkObservers.h"
#import "MWMLocationHelpers.h"
#import "MWMLocationObserver.h"
#import "MWMMapViewControlsManager.h"
#import "MWMNavigationDashboardManager+Entity.h"
#import "MWMRoutePoint+CPP.h"
#import "MWMRoutingManager.h"
#import "MWMStorage+UI.h"
#import "MapsAppDelegate.h"
#import "SwiftBridge.h"

#include <CoreApi/ElevationProfileData+Core.h>
#include <CoreApi/Framework.h>
#include <CoreApi/MWMBookmarksManager.h>
#include <CoreApi/RouteElevationPreviewData.h>
#include <CoreApi/StringUtils+Core.h>
#include <CoreApi/TrackInfo+Core.h>

#include "routing/routing_options.hpp"

#include "kml/type_utils.hpp"
#include "map/routing_mark.hpp"
#include "platform/local_country_file_utils.hpp"
#include "platform/localization.hpp"

using namespace routing;

@interface MWMFollowedTrackInfo ()

- (instancetype)initWithCoreInfo:(FollowedTrackInfo const &)info;

@end

@implementation MWMFollowedTrackInfo

- (instancetype)initWithCoreInfo:(FollowedTrackInfo const &)info
{
  self = [super init];
  if (self)
  {
    _trackId = info.m_id;
    _name = @(info.m_name.c_str());
    _entryDistanceMeters = info.m_entryDistanceM;
    _isReversed = info.m_reversed;
    _canReverse = info.m_canReverse;
    _endsAtGap = info.m_endsAtGap;
  }
  return self;
}

@end

@interface MWMRouter () <MWMLocationObserver, MWMFrameworkRouteBuilderObserver, MWMBookmarksObserver>

@property(nonatomic) uint32_t routeManagerTransactionId;
@property(nonatomic) BOOL canAutoAddLastLocation;
@property(nonatomic) BOOL isRestoreProcessCompleted;
@property(nonatomic) BOOL resumeFollowingAfterBuild;

+ (MWMRouter *)router;

@end

@implementation MWMRouter

+ (MWMRouter *)router
{
  static MWMRouter * router;
  static dispatch_once_t onceToken;
  dispatch_once(&onceToken, ^{ router = [[self alloc] initRouter]; });
  return router;
}

+ (RouteElevationPreviewData *)routeElevationProfileData
{
  auto const & manager = GetFramework().GetRoutingManager();
  auto const profile = manager.GetRenderRouterType();
  if (!manager.IsFollowingTrack() && profile != RouterType::Pedestrian && profile != RouterType::Bicycle)
    return nil;

  auto const data = manager.GetRouteElevationData();
  if (!data)
    return nil;

  auto const & statistics = data->m_statistics;
  TrackInfo * trackInfo = [[TrackInfo alloc] initWithTrackStatistics:statistics hasElevationInfo:YES];
  ElevationProfileData * profileData = [[ElevationProfileData alloc] initWithTrackId:kml::kInvalidTrackId
                                                                       elevationInfo:data->m_elevationInfo];
  auto const & section = data->m_followedSection;
  return [[RouteElevationPreviewData alloc]
      initWithTrackInfo:trackInfo
          elevationInfo:profileData
        entryPointIndex:section ? section->m_entryPoint : 0
       finishPointIndex:section ? static_cast<NSInteger>(section->m_finishPoint) : -1];
}

+ (NSNumber *)routeElevationActivePointDistance
{
  auto const & manager = GetFramework().GetRoutingManager();
  auto const info = manager.GetFollowedTrackInfo();
  return info && !manager.IsRoutingFollowing() ? @(info->m_entryDistanceM) : nil;
}

+ (MWMRouteElevationSection)routeElevationSectionAtDistance:(double)distance
{
  auto const section = GetFramework().GetRoutingManager().GetTrackPreviewSectionAt(distance);
  return section ? MWMRouteElevationSection{section->m_entryPoint, static_cast<NSInteger>(section->m_finishPoint)}
                 : MWMRouteElevationSection{0.0, -1};
}

+ (void)setRouteElevationActivePointDistance:(double)distance keepInView:(BOOL)keepInView
{
  GetFramework().SetRouteElevationActivePoint(distance, keepInView);
}

+ (void)resetRouteElevationActivePoint
{
  GetFramework().ResetRouteElevationActivePoint();
}

+ (BOOL)saveRouteAsTrack
{
  return GetFramework().SaveRoute();
}

+ (void)startRouting
{
  [self start];
}

+ (void)stopRouting
{
  [self stop:YES];
}

#pragma mark - Track navigation

static MWMFollowTrackResult ToMWMFollowTrackResult(FollowTrackResult result)
{
  switch (result)
  {
  case FollowTrackResult::Ok: return MWMFollowTrackResultOk;
  case FollowTrackResult::NoTrack: return MWMFollowTrackResultNoTrack;
  case FollowTrackResult::Busy: return MWMFollowTrackResultBusy;
  case FollowTrackResult::InvalidSelection: return MWMFollowTrackResultInvalidSelection;
  case FollowTrackResult::NoRemainingGeometry: return MWMFollowTrackResultNoRemainingGeometry;
  }
}

// The accepted core build reports ready/error/progress through the regular routing callbacks.
static MWMFollowTrackResult OnFollowTrackResult(FollowTrackResult result)
{
  if (result == FollowTrackResult::Ok)
    [[MWMMapViewControlsManager manager] onRouteRebuildKeepingNavigation:NO];
  return ToMWMFollowTrackResult(result);
}

+ (MWMFollowTrackResult)navigateTrack:(MWMTrackID)trackId
{
  // The core validates the selection and refuses busy sessions before any teardown.
  auto const result = GetFramework().GetRoutingManager().NavigateTrack(trackId);
  if (result == FollowTrackResult::Ok)
  {
    [self router].resumeFollowingAfterBuild = NO;
    [self hideNavigationMapControls];
    [[MWMCarPlayService shared] preservePhoneTrackSession];
  }
  return OnFollowTrackResult(result);
}

+ (MWMFollowTrackResult)updateFollowedTrackEntryAtDistance:(double)distance
{
  return OnFollowTrackResult(GetFramework().GetRoutingManager().UpdateFollowedTrackEntryAt(distance));
}

+ (MWMFollowTrackResult)reverseFollowedTrack
{
  return OnFollowTrackResult(GetFramework().GetRoutingManager().ReverseFollowedTrack());
}

+ (MWMFollowTrackResult)setFollowTrackProfile:(MWMRouterType)type
{
  return OnFollowTrackResult(GetFramework().GetRoutingManager().SetFollowTrackProfile(coreRouterType(type)));
}

+ (BOOL)hasTrackNavigationSession
{
  return GetFramework().GetRoutingManager().IsFollowingTrack();
}

+ (MWMFollowedTrackInfo *)followedTrackInfo
{
  auto const info = GetFramework().GetRoutingManager().GetFollowedTrackInfo();
  return info ? [[MWMFollowedTrackInfo alloc] initWithCoreInfo:*info] : nil;
}

+ (BOOL)isRoutingActive
{
  return GetFramework().GetRoutingManager().IsRoutingActive();
}
+ (BOOL)isRouteBuilt
{
  return GetFramework().GetRoutingManager().IsRouteBuilt();
}
+ (BOOL)isRouteFinished
{
  return GetFramework().GetRoutingManager().IsRouteFinished();
}
+ (BOOL)isRouteRebuildingOnly
{
  return GetFramework().GetRoutingManager().IsRouteRebuildingOnly();
}
+ (BOOL)isOnRoute
{
  return GetFramework().GetRoutingManager().IsRoutingFollowing();
}
+ (BOOL)isRouteValid
{
  return GetFramework().GetRoutingManager().IsRouteValid();
}

+ (BOOL)isSpeedCamLimitExceeded
{
  return GetFramework().GetRoutingManager().IsSpeedCamLimitExceeded();
}

+ (NSArray<MWMRoutePoint *> *)points
{
  NSMutableArray<MWMRoutePoint *> * points = [@[] mutableCopy];
  auto const routePoints = GetFramework().GetRoutingManager().GetRoutePoints();
  for (auto const & routePoint : routePoints)
    [points addObject:[[MWMRoutePoint alloc] initWithRouteMarkData:routePoint]];
  return [points copy];
}

+ (NSInteger)pointsCount
{
  return GetFramework().GetRoutingManager().GetRoutePointsCount();
}
+ (MWMRoutePoint *)startPoint
{
  auto const routePoints = GetFramework().GetRoutingManager().GetRoutePoints();
  if (routePoints.empty())
    return nil;
  auto const & routePoint = routePoints.front();
  if (routePoint.m_pointType == RouteMarkType::Start)
    return [[MWMRoutePoint alloc] initWithRouteMarkData:routePoint];
  return nil;
}

+ (MWMRoutePoint *)finishPoint
{
  auto const routePoints = GetFramework().GetRoutingManager().GetRoutePoints();
  if (routePoints.empty())
    return nil;
  auto const & routePoint = routePoints.back();
  if (routePoint.m_pointType == RouteMarkType::Finish)
    return [[MWMRoutePoint alloc] initWithRouteMarkData:routePoint];
  return nil;
}

+ (void)enableAutoAddLastLocation:(BOOL)enable
{
  [MWMRouter router].canAutoAddLastLocation = enable;
}

+ (BOOL)canAddIntermediatePoint
{
  return GetFramework().GetRoutingManager().CouldAddIntermediatePoint();
}

+ (BOOL)isRoutePointsLimitReached
{
  // Unlike canAddIntermediatePoint, this also works before routing becomes active.
  return GetFramework().GetRoutingManager().GetRoutePointsCount() >= RoutePointsLayout::kMaxRoutePointsCount;
}

- (instancetype)initRouter
{
  self = [super init];
  if (self)
  {
    self.routeManagerTransactionId = RoutingManager::InvalidRoutePointsTransactionId();
    [MWMLocationManager addObserver:self];
    [MWMFrameworkListener addObserver:self];
    [MWMBookmarksManager.sharedManager addObserver:self];
    _canAutoAddLastLocation = YES;
    _isRestoreProcessCompleted = NO;
  }
  return self;
}

+ (void)subscribeToEvents
{
  [MWMFrameworkListener addObserver:[MWMRouter router]];
  [MWMLocationManager addObserver:[MWMRouter router]];
  [MWMBookmarksManager.sharedManager addObserver:[MWMRouter router]];
}

+ (void)unsubscribeFromEvents
{
  MWMRouter * router = [self router];
  router.resumeFollowingAfterBuild = NO;
  [MWMFrameworkListener removeObserver:router];
  [MWMLocationManager removeObserver:router];
  [MWMBookmarksManager.sharedManager removeObserver:router];
}

- (void)onBookmarksChanged
{
  if (![MWMRouter hasTrackNavigationSession])
    return;
  // Core is still publishing bookmark edits. Recheck the current session after that edit finishes.
  dispatch_async(dispatch_get_main_queue(), ^{
    auto const info = [MWMRouter followedTrackInfo];
    // Closing a relation place page clears its temporary track; routing owns the selected geometry.
    if (info && info.trackId != kml::kTempRelationTrackId && ![MWMBookmarksManager.sharedManager hasTrack:info.trackId])
      [MWMRouter stopRouting];
  });
}

+ (void)setType:(MWMRouterType)type
{
  if (type == self.type)
    return;

  [self doStop:NO];
  GetFramework().GetRoutingManager().SetRouter(coreRouterType(type));
}

+ (MWMRouterType)type
{
  return routerType(GetFramework().GetRoutingManager().GetRouter());
}

+ (MWMRouterType)renderType
{
  return routerType(GetFramework().GetRoutingManager().GetRenderRouterType());
}

+ (NSString *)stringFromRouterType:(MWMRouterType)type
{
  return ToNSString(ToString(coreRouterType(type)).c_str());
}

+ (void)disableFollowMode
{
  GetFramework().GetRoutingManager().DisableFollowMode();
}
+ (void)enableTurnNotifications:(BOOL)active
{
  GetFramework().GetRoutingManager().EnableTurnNotifications(active);
}

+ (BOOL)areTurnNotificationsEnabled
{
  return GetFramework().GetRoutingManager().AreTurnNotificationsEnabled();
}

+ (void)setTurnNotificationsLocale:(NSString *)locale
{
  GetFramework().GetRoutingManager().SetTurnNotificationsLocale(locale.UTF8String);
}

+ (NSArray<NSString *> *)turnNotifications
{
  NSMutableArray<NSString *> * turnNotifications = [@[] mutableCopy];
  std::vector<std::string> notifications;
  auto announceStreets = [NSUserDefaults.standardUserDefaults boolForKey:@"UserDefaultsNeedToEnableStreetNamesTTS"];
  GetFramework().GetRoutingManager().GenerateNotifications(notifications, announceStreets);

  for (auto const & text : notifications)
    [turnNotifications addObject:@(text.c_str())];
  return [turnNotifications copy];
}

+ (void)removePointAndRebuild:(MWMRoutePoint *)point
{
  if (!point)
    return;
  if ([self pointsCount] == 1)
  {
    [self stopRouting];
    return;
  }
  RouteMarkData pt = point.routeMarkData;
  GetFramework().GetRoutingManager().RemoveRoutePoint(pt.m_pointType, pt.m_intermediateIndex);
  [[MWMNavigationDashboardManager sharedManager] onRoutePointsUpdated];
  [self rebuildWithBestRouter:NO];
}

+ (void)replacePointAndRebuild:(MWMRoutePoint *)point withPoint:(MWMRoutePoint *)newPoint
{
  if (!point)
  {
    NSAssert(NO, @"Source point can not be nil");
    return;
  }
  if (!newPoint)
  {
    NSAssert(NO, @"Target point can not be nil");
    return;
  }
  if (point.type == MWMRoutePointTypeStart)
  {
    [self buildFromPoint:newPoint bestRouter:NO];
    return;
  }
  if (point.type == MWMRoutePointTypeFinish)
  {
    // Destination setup can add the current location when this is the only route point.
    [self buildToPoint:newPoint bestRouter:NO];
    return;
  }

  auto & routingManager = GetFramework().GetRoutingManager();
  RouteMarkData pt = point.routeMarkData;
  RouteMarkData newPt = newPoint.routeMarkData;
  routingManager.ReplaceRoutePoint(pt.m_pointType, pt.m_intermediateIndex, std::move(newPt));
  [[MWMNavigationDashboardManager sharedManager] onRoutePointsUpdated];
  [self rebuildWithBestRouter:NO];
}

+ (void)reverseRoute
{
  if (!GetFramework().GetRoutingManager().ReverseRoutePoints())
    return;
  [self rebuildWithBestRouter:NO];
}

+ (void)removePoints
{
  GetFramework().GetRoutingManager().RemoveRoutePoints();
}

+ (void)addPoint:(MWMRoutePoint *)point
{
  if (!point)
  {
    NSAssert(NO, @"Point can not be nil");
    return;
  }

  RouteMarkData pt = point.routeMarkData;
  GetFramework().GetRoutingManager().AddRoutePoint(std::move(pt), RoutingOptions::LoadRouteOptimizationFromSettings());
  [[MWMNavigationDashboardManager sharedManager] onRoutePointsUpdated];
}

+ (void)continueRouteToPointAndRebuild:(MWMRoutePoint *)point
{
  if (!point)
  {
    NSAssert(NO, @"Point can not be nil");
    return;
  }

  RouteMarkData pt = point.routeMarkData;
  if (!GetFramework().GetRoutingManager().ContinueRouteToPoint(std::move(pt)))
    return;

  [[MWMNavigationDashboardManager sharedManager] onRoutePointsUpdated];
  [self rebuildWithBestRouter:NO];
}

+ (void)addPointAndRebuild:(MWMRoutePoint *)point
{
  if (!point)
    return;
  [self addPoint:point];
  [self rebuildWithBestRouter:NO];
}

// Stop the track session before adding editable points to the ordinary route.
+ (void)leaveTrackFollowIfNeeded
{
  if (![self hasTrackNavigationSession])
    return;
  [self stop:NO];
  [[MWMMapViewControlsManager manager] onRoutePrepare];
}

+ (void)buildFromPoint:(MWMRoutePoint *)startPoint bestRouter:(BOOL)bestRouter
{
  if (!startPoint)
    return;
  [self leaveTrackFollowIfNeeded];
  if (![[MWMRoutingManager routingManager] selectStartPoint:startPoint])
    return;
  [[MWMNavigationDashboardManager sharedManager] onRoutePointsUpdated];
  [self rebuildWithBestRouter:bestRouter];
}

+ (void)buildToPoint:(MWMRoutePoint *)finishPoint bestRouter:(BOOL)bestRouter
{
  if (!finishPoint)
    return;
  [self leaveTrackFollowIfNeeded];
  auto & manager = GetFramework().GetRoutingManager();
  auto finish = finishPoint.routeMarkData;
  finish.m_pointType = RouteMarkType::Finish;
  BOOL changed = manager.SelectRouteEndpoint(std::move(finish));
  BOOL hasStart = [self startPoint] != nil;
  if (!hasStart && !finishPoint.isMyPosition && self.router.canAutoAddLastLocation)
  {
    MWMRoutePoint * start = [[MWMRoutePoint alloc] initWithLastLocationAndType:MWMRoutePointTypeStart
                                                             intermediateIndex:0];
    hasStart = start && [[MWMRoutingManager routingManager] selectStartPoint:start];
    changed = changed || hasStart;
  }
  if (changed)
    [[MWMNavigationDashboardManager sharedManager] onRoutePointsUpdated];
  // Selecting the same destination can retry an existing route.
  if (hasStart && (changed || [self finishPoint]))
    [self rebuildWithBestRouter:bestRouter];
}

+ (void)buildApiRouteWithType:(MWMRouterType)type
                   startPoint:(MWMRoutePoint *)startPoint
                  finishPoint:(MWMRoutePoint *)finishPoint
{
  if (!startPoint || !finishPoint)
    return;

  // Notify mark observers only after both endpoints have replaced the itinerary.
  {
    auto editSession = GetFramework().GetBookmarkManager().GetEditSession();
    [self doStop:YES];
    GetFramework().GetRoutingManager().SetRouter(coreRouterType(type));
    [self addPoint:startPoint];
    [self addPoint:finishPoint];
  }

  [self rebuildWithBestRouter:NO];
}

+ (void)rebuildWithBestRouter:(BOOL)bestRouter
{
  auto & rm = GetFramework().GetRoutingManager();
  // Track previews rebuild through their profile and entry APIs, using their captured geometry.
  if (rm.IsFollowingTrack())
    return;
  if (rm.GetRoutePointsCount() < 2)
  {
    [self doStop:NO];
    [[MWMMapViewControlsManager manager] onRoutePrepare];
    return;
  }
  if (bestRouter)
  {
    auto const points = rm.GetRoutePoints();
    self.type = routerType(rm.GetBestRouter(points.front().m_position, points.back().m_position));
  }

  MWMRouter * router = [self router];
  // Carry a pending resume over to a newer edit only while the previous build is running.
  router.resumeFollowingAfterBuild =
      ![MWMCarPlayService shared].isCarPlayRoutingActive &&
      (rm.IsRoutingFollowing() || (router.resumeFollowingAfterBuild && rm.IsRouteBuilding())) &&
      rm.IsMyPosition(RouteMarkType::Start);
  [[MWMMapViewControlsManager manager] onRouteRebuildKeepingNavigation:router.resumeFollowingAfterBuild];
  rm.BuildRoute();
}

+ (void)playGuidance
{
  if (![self isOnRoute])
    return;
  auto * tts = [MWMTextToSpeech tts];
  NSArray<NSString *> * turnNotifications = [self turnNotifications];
  if (tts.active)
  {
    [tts playTurnNotifications:turnNotifications];
    [tts playWarningSound];
  }
}

+ (void)enterTrackNavigation
{
  if (MWMNavigationDashboardManager.sharedManager.state == MWMNavigationDashboardStateNavigation)
    return;
  [self showNavigationMapControls];
  auto * tts = [MWMTextToSpeech tts];
  auto const approach = GetFramework().GetRoutingManager().GenerateTrackApproachNotification();
  if (!approach.empty() && tts.active)
    [tts playTurnNotifications:@[@(approach.c_str())]];
}

+ (MWMRoutePoint *)plannedStart
{
  auto & rm = GetFramework().GetRoutingManager();
  // A fixed-origin preview can be valid after following has been disabled.
  if (!rm.IsRouteValid() || rm.IsRouteBuilding() || rm.IsRoutingFollowing() || rm.IsRouteFinished())
    return nil;
  auto const points = rm.GetRoutePoints();
  if (points.size() < 2 || points.front().m_pointType != RouteMarkType::Start ||
      points.back().m_pointType != RouteMarkType::Finish)
    return nil;
  return [[MWMRoutePoint alloc] initWithRouteMarkData:points.front()];
}

+ (void)routeToStart:(MWMRoutePoint *)origin fromLocation:(CLLocation *)location
{
  // The alert can outlive the preview or the location fix.
  if (!location || ![origin isEqual:[self plannedStart]] || !GetFramework().GetCurrentPosition())
    return;
  if (!GetFramework().GetRoutingManager().PrependMyPosition())
  {
    [Toast showWithText:L(@"routing_max_stops_reached")];
    return;
  }
  [[MWMNavigationDashboardManager sharedManager] onRoutePointsUpdated];
  [self rebuildWithBestRouter:NO];
}

+ (void)start
{
  auto const doStart = ^{
    auto & rm = GetFramework().GetRoutingManager();
    if (rm.IsFollowingTrack())
    {
      // Track navigation needs a GPS fix for its approach, using the existing missing-location alert.
      if ([MWMLocationManager lastLocation])
      {
        [[MWMRoutingManager routingManager] startRoute];
        if (rm.IsRoutingFollowing())
          [self enterTrackNavigation];
        else if (rm.IsStartingFollowedTrack())
          [[MWMMapViewControlsManager manager] onRouteRebuildKeepingNavigation:NO];
      }
      else
      {
        [[MWMAlertViewController activeAlertController] presentAlert:RouterResultCode::NoCurrentPosition];
      }
      return;
    }
    // A map change can cancel the route while the disclaimer is shown.
    MWMRoutePoint * start = [self plannedStart];
    if (!start)
      return;
    CLLocation * location = [MWMLocationManager lastLocation];
    if (start.isMyPosition && location)
    {
      [[MWMRoutingManager routingManager] startRoute];
      [[MWMMapViewControlsManager manager] onRouteStart];
      return;
    }

    // Only following saves the points, so save this preview for restoreRouteIfNeeded.
    [self saveRoute];
    MWMAlertViewController * alerts = MWMAlertViewController.activeAlertController;
    if (!location)
    {
      [alerts presentInfoAlert:L(@"p2p_only_from_current") text:L(@"unknown_current_position")];
      return;
    }
    [alerts
        presentDefaultAlertWithTitle:L(@"p2p_only_from_current")
                             message:start.title
                    rightButtonTitle:L(@"route_to_start")
                     leftButtonTitle:L(@"cancel")
                   rightButtonAction:^{ [self routeToStart:start fromLocation:[MWMLocationManager lastLocation]]; }];
  };

  if ([MWMSettings routingDisclaimerApproved])
  {
    doStart();
  }
  else
  {
    [[MWMAlertViewController activeAlertController] presentRoutingDisclaimerAlertWithOkBlock:^{
      doStart();
      [MWMSettings setRoutingDisclaimerApproved];
    }];
  }
}

+ (void)stop:(BOOL)removeRoutePoints
{
  // End transit previews even when quick actions stop without an active route.
  GetFramework().HideRouteTransitIfNeeded();
  GetFramework().DeactivateMapSelection();
  [self doStop:removeRoutePoints];
  [self hideNavigationMapControls];
  [MWMRouter router].canAutoAddLastLocation = YES;
}

+ (void)doStop:(BOOL)removeRoutePoints
{
  [self router].resumeFollowingAfterBuild = NO;
  [[MWMRoutingManager routingManager] stopRoutingAndRemoveRoutePoints:removeRoutePoints];
  if (removeRoutePoints)
    [[MWMRoutingManager routingManager] deleteSavedRoutePoints];
}

- (void)updateFollowingInfo
{
  if (![MWMRouter isRoutingActive])
    return;
  auto const & rm = GetFramework().GetRoutingManager();
  routing::FollowingInfo info;
  rm.GetRouteFollowingInfo(info);
  if (!info.IsValid())
    return;
  auto navManager = [MWMNavigationDashboardManager sharedManager];
  // The render type: a followed track is presented as its follow profile, never as transit.
  auto const type = [MWMRouter renderType];
  if (type == MWMRouterTypePublicTransport)
    [navManager updateTransitInfo:rm.GetTransitRouteInfo()];
  else
    [navManager updateFollowingInfo:info routePoints:[MWMRouter points] type:type];
}

#pragma mark - MWMLocationObserver

- (void)onLocationUpdate:(CLLocation *)location
{
  if (![MWMCarPlayService shared].isCarPlayRoutingActive)
    [self updateFollowingInfo];
}

#pragma mark - MWMFrameworkRouteBuilderObserver

- (void)onRouteReady:(BOOL)hasWarnings
{
  BOOL const resumeFollowing = self.resumeFollowingAfterBuild;
  self.resumeFollowingAfterBuild = NO;
  auto & rm = GetFramework().GetRoutingManager();
  if (rm.IsFollowingTrack())
  {
    // Track previews have no route marks. Disabling following would prevent Start.
    if (rm.IsRoutingFollowing())
    {
      [MWMRouter enterTrackNavigation];
      [self updateFollowingInfo];
      return;
    }
  }
  else if (!rm.IsMyPosition(RouteMarkType::Start))
  {
    [MWMRouter disableFollowMode];
  }
  else if (resumeFollowing)
  {
    // Disconnecting before CarPlay starts its session leaves the route active and the phone controls closed.
    auto const state = MWMNavigationDashboardManager.sharedManager.state;
    NSAssert(state == MWMNavigationDashboardStateNavigation || state == MWMNavigationDashboardStateClosed,
             @"Unexpected dashboard state %lu when resuming navigation", (unsigned long)state);
    [[MWMRoutingManager routingManager] startRoute];
    if (state == MWMNavigationDashboardStateClosed)
      [MWMRouter showNavigationMapControls];
  }

  [[MWMMapViewControlsManager manager] onRouteReady:hasWarnings];
  [self updateFollowingInfo];
}

- (void)processRouteBuilderEvent:(routing::RouterResultCode)code
                       countries:(storage::CountriesSet const &)absentCountries
{
  if (code != routing::RouterResultCode::NoError && code != routing::RouterResultCode::HasWarnings)
    self.resumeFollowingAfterBuild = NO;
  switch (code)
  {
  case routing::RouterResultCode::NoError: [self onRouteReady:NO]; break;
  case routing::RouterResultCode::HasWarnings: [self onRouteReady:YES]; break;
  case routing::RouterResultCode::NeedMoreMaps:
    [self presentDownloaderAlert:code countries:absentCountries];
    // NeedMoreMaps can arrive after a valid route is already built. In that case
    // the user may decline extra maps and still navigate along the current route.
    if (![MWMRouter isRouteValid])
      [[MWMNavigationDashboardManager sharedManager] onRouteError:L(@"routing_planning_error")];
    break;
  case routing::RouterResultCode::FileTooOld:
  case routing::RouterResultCode::RouteNotFound:
    [self presentDownloaderAlert:code countries:absentCountries];
    [[MWMNavigationDashboardManager sharedManager] onRouteError:L(@"routing_planning_error")];
    break;
  case routing::RouterResultCode::Cancelled:
  {
    auto dashboardManager = [MWMNavigationDashboardManager sharedManager];
    // An edited stop can be cancelled during navigation, which hides the map controls and disables auto-lock.
    if (dashboardManager.state == MWMNavigationDashboardStateNavigation)
      [MWMRouter hideNavigationMapControls];
    // A map change can cancel the preview while the user picks a stop in the bookmarks: don't close them.
    [dashboardManager onRouteCancelled];
    break;
  }
  case routing::RouterResultCode::StartPointNotFound:
  case routing::RouterResultCode::EndPointNotFound:
  case routing::RouterResultCode::NoCurrentPosition:
  case routing::RouterResultCode::PointsInDifferentMWM:
  case routing::RouterResultCode::InternalError:
  case routing::RouterResultCode::IntermediatePointNotFound:
  case routing::RouterResultCode::TransitRouteNotFoundNoNetwork:
  case routing::RouterResultCode::TransitRouteNotFoundTooLongPedestrian:
  case routing::RouterResultCode::RouteNotFoundRedressRouteError:
    [[MWMAlertViewController activeAlertController] presentAlert:code];
    [[MWMNavigationDashboardManager sharedManager] onRouteError:L(@"routing_planning_error")];
    break;
  }
}

- (void)processRouteBuilderProgress:(CGFloat)progress
{
  [[MWMNavigationDashboardManager sharedManager] setRouteBuilderProgress:progress];
}

- (void)processRouteRecommendation:(MWMRouterRecommendation)recommendation
{
  switch (recommendation)
  {
  case MWMRouterRecommendationRebuildAfterPointsLoading:
  {
    MWMRoutePoint * start = [[MWMRoutePoint alloc] initWithLastLocationAndType:MWMRoutePointTypeStart
                                                             intermediateIndex:0];
    if (start)
    {
      if ([[MWMRoutingManager routingManager] selectStartPoint:start])
        [[MWMNavigationDashboardManager sharedManager] onRoutePointsUpdated];
      [MWMRouter rebuildWithBestRouter:NO];
    }
    break;
  }
  }
}

- (void)processTrackEntryTapRebuild
{
  [[MWMMapViewControlsManager manager] onRouteRebuildKeepingNavigation:NO];
}

#pragma mark - Alerts

- (void)presentDownloaderAlert:(routing::RouterResultCode)code countries:(storage::CountriesSet const &)countries
{
  MWMAlertViewController * activeAlertController = [MWMAlertViewController activeAlertController];
  if (!countries.empty())
  {
    [activeAlertController presentDownloaderAlertWithCountries:countries
        code:code
        cancelBlock:^{
          if (code != routing::RouterResultCode::NeedMoreMaps)
            [MWMRouter stopRouting];
        }
        downloadBlock:^(storage::CountriesVec const & downloadCountries, MWMVoidBlock onSuccess) {
          NSMutableArray * array = [NSMutableArray arrayWithCapacity:downloadCountries.size()];
          for (auto const & cid : downloadCountries)
            [array addObject:@(cid.c_str())];
          [[MWMStorage sharedStorage] downloadMaps:array onSuccess:onSuccess];
        }
        downloadCompleteBlock:^{ [MWMRouter rebuildWithBestRouter:NO]; }];
  }
  else if ([MWMRouter hasActiveDrivingOptions])
  {
    [activeAlertController
        presentDefaultAlertWithTitle:L(@"unable_to_calc_alert_title")
                             message:L(@"unable_to_calc_alert_subtitle")
                    rightButtonTitle:L(@"settings")
                     leftButtonTitle:L(@"cancel")
                   rightButtonAction:^{ [[MapViewController sharedController] openDrivingOptions]; }];
  }
  else
  {
    [activeAlertController presentAlert:code];
  }
}

#pragma mark - Save / Load route points

+ (void)saveRoute
{
  GetFramework().GetRoutingManager().SaveRoutePoints();
}

+ (void)saveRouteIfNeeded
{
  if ([self isOnRoute])
    [self saveRoute];
}

+ (void)restoreRouteIfNeeded
{
  if ([MapsAppDelegate theApp].isDrapeEngineCreated)
  {
    auto & rm = GetFramework().GetRoutingManager();
    if (rm.LoadRoutePoints())
      [self rebuildWithBestRouter:YES];
    self.router.isRestoreProcessCompleted = YES;
  }
  else
  {
    dispatch_async(dispatch_get_main_queue(), ^{ [self restoreRouteIfNeeded]; });
  }
}

+ (BOOL)isRestoreProcessCompleted
{
  return self.router.isRestoreProcessCompleted;
}

+ (BOOL)hasSavedRoute
{
  return GetFramework().GetRoutingManager().HasSavedRoutePoints();
}

+ (void)updateRoute
{
  auto const & rm = GetFramework().GetRoutingManager();
  if (rm.GetRoutePointsCount() >= 2 && !rm.IsRoutingFollowing() && rm.HaveRoutePlanningOptionsChanged())
    [self rebuildWithBestRouter:YES];
}

+ (BOOL)hasActiveDrivingOptions
{
  return [[MWMRoutingOptions alloc] initWithRouterType:self.type].hasOptions;
}

+ (void)avoidRoadTypeAndRebuild:(MWMRoadType)type
{
  MWMRoutingOptions * options = [[MWMRoutingOptions alloc] initWithRouterType:MWMRouter.type];
  switch (type)
  {
  case MWMRoadTypeToll: options.avoidToll = YES; break;
  case MWMRoadTypeDirty: options.avoidDirty = YES; break;
  case MWMRoadTypeSteps: options.avoidSteps = YES; break;
  case MWMRoadTypeDifficultTrail: options.avoidDifficultTrails = YES; break;
  case MWMRoadTypeFerry: options.avoidFerry = YES; break;
  case MWMRoadTypeMotorway: options.avoidMotorway = YES; break;
  }
  [options save];
  [self rebuildWithBestRouter:YES];
}

+ (void)optimizeRoutePointsAndRebuild
{
  // The core keeps the approved order while following or in Ruler mode.
  if ([self isRoutingActive] && GetFramework().GetRoutingManager().OptimizeRoutePoints())
    [self rebuildWithBestRouter:NO];
}

+ (void)showNavigationMapControls
{
  [[MWMMapViewControlsManager manager] onRouteStart];
}

+ (void)hideNavigationMapControls
{
  [[MWMMapViewControlsManager manager] onRouteStop];
}

@end
