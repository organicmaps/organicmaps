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

#include <utility>

using namespace routing;

namespace
{
enum class RouteBuildAction
{
  Preview,
  Start,
  Resume
};

// The core decodes callback parameters once. Normalize URL characters while preserving
// existing percent escapes, which can encode nested URL data.
NSURL * RoutePointCallbackURL(NSString * callbackString)
{
  if (callbackString.length == 0)
    return nil;

  static NSRegularExpression * danglingPercent =
      [NSRegularExpression regularExpressionWithPattern:@"%(?![0-9A-Fa-f]{2})" options:0 error:nil];
  NSString * fixed = [danglingPercent stringByReplacingMatchesInString:callbackString
                                                               options:0
                                                                 range:NSMakeRange(0, callbackString.length)
                                                          withTemplate:@"%25"];
  // RFC 3986 unreserved + gen-delims + sub-delims + '%'.
  static NSCharacterSet * allowed = [NSCharacterSet
      characterSetWithCharactersInString:@"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"
                                         @"-._~:/?#[]@!$&'()*+,;=%"];
  NSString * encoded = [fixed stringByAddingPercentEncodingWithAllowedCharacters:allowed];
  return encoded ? [NSURL URLWithString:encoded] : nil;
}

void OpenRoutePointCallback(std::string const & callback)
{
  ASSERT(NSThread.isMainThread, ());
  NSURL * url = RoutePointCallbackURL(@(callback.c_str()));
  if (!url)
    return;

  [[UIApplication sharedApplication] openURL:url options:@{} completionHandler:nil];
}

}  // namespace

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
@property(nonatomic) RouteBuildAction actionAfterBuild;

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
    [self router].actionAfterBuild = RouteBuildAction::Preview;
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

+ (BOOL)requiresPhoneRoutePresentation
{
  return GetFramework().GetRoutingManager().IsWaitingForApiPosition() ||
         [self router].actionAfterBuild == RouteBuildAction::Start ||
         MapViewController.sharedController.alertController.hasPendingRoutingDecision;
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
    if (UIApplication.sharedApplication.applicationState == UIApplicationStateActive)
      GetFramework().GetRoutingManager().SetRoutePointCallback(&OpenRoutePointCallback);
    [NSNotificationCenter.defaultCenter
        addObserverForName:UIApplicationDidBecomeActiveNotification
                    object:nil
                     queue:NSOperationQueue.mainQueue
                usingBlock:^(NSNotification *) {
                  GetFramework().GetRoutingManager().SetRoutePointCallback(&OpenRoutePointCallback);
                }];
    [NSNotificationCenter.defaultCenter
        addObserverForName:UIApplicationWillResignActiveNotification
                    object:nil
                     queue:NSOperationQueue.mainQueue
                usingBlock:^(NSNotification *) { GetFramework().GetRoutingManager().SetRoutePointCallback({}); }];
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
  router.actionAfterBuild = RouteBuildAction::Preview;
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
  if (!GetFramework().GetRoutingManager().ReplaceRoutePoint(point.markId, newPoint.routeMarkData))
    return;
  [[MWMNavigationDashboardManager sharedManager] onRoutePointsUpdated];
  if (point.type == MWMRoutePointTypeFinish)
    [self rebuildAfterSettingDestinationWithBestRouter:NO];
  else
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
  [self addPoint:startPoint];
  [self rebuildWithBestRouter:bestRouter];
}

+ (void)buildToPoint:(MWMRoutePoint *)finishPoint bestRouter:(BOOL)bestRouter
{
  if (!finishPoint)
    return;
  [self leaveTrackFollowIfNeeded];
  [self addPoint:finishPoint];
  [self rebuildAfterSettingDestinationWithBestRouter:bestRouter];
}

+ (void)rebuildAfterSettingDestinationWithBestRouter:(BOOL)bestRouter
{
  if (![self startPoint] && [MWMLocationManager lastLocation] && [MWMRouter router].canAutoAddLastLocation)
    [self addPoint:[[MWMRoutePoint alloc] initWithLastLocationAndType:MWMRoutePointTypeStart intermediateIndex:0]];
  if ([self startPoint] && [self finishPoint])
    [self rebuildWithBestRouter:bestRouter];
}

+ (void)buildApiRoute
{
  auto & framework = GetFramework();
  auto const & recipients = framework.GetApiDataHolder().GetRouteCallbackRecipients();
  if (recipients.empty())
  {
    [self resetRoutePresentation];
    [self executeApiRouteAllowingCallbacks:NO];
    return;
  }

  // Neither the previous trip nor its pending prompts should survive the new link.
  [self stopRouting];
  auto const generation = framework.GetParsedApiRequestGeneration();
  auto const revision = framework.GetRoutingManager().GetRouteRevision();
  [[MWMAlertViewController activeAlertController]
      presentRouteSharingAlertWithRecipients:@(recipients.c_str())
                                  completion:^(BOOL allow) {
                                    auto & current = GetFramework();
                                    if (generation == current.GetParsedApiRequestGeneration() &&
                                        revision == current.GetRoutingManager().GetRouteRevision())
                                      [self executeApiRouteAllowingCallbacks:allow];
                                  }];
}

+ (void)executeApiRouteAllowingCallbacks:(BOOL)allow
{
  auto & framework = GetFramework();
  auto const & rm = framework.GetRoutingManager();
  bool const wasFollowingTrack = rm.IsFollowingTrack();
  [self router].actionAfterBuild =
      framework.GetApiDataHolder().ShouldStartRouteNavigation() ? RouteBuildAction::Start : RouteBuildAction::Preview;
  // Validation can fail synchronously. Install a fresh dashboard before entering the core.
  [[MWMMapViewControlsManager manager] onRouteRebuildKeepingNavigation:NO];
  framework.ExecuteRouteApiRequest(allow);
  if (wasFollowingTrack)
    [[MWMCarPlayService shared] phoneTrackSessionDidEnd];
  [MWMThemeManager invalidate];
  [[MWMNavigationDashboardManager sharedManager] onRoutePointsUpdated];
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
  // Consecutive edits can resume guidance, but editing a pending link cancels automatic Start.
  bool const resume =
      ![MWMCarPlayService shared].isCarPlayRoutingActive &&
      (rm.IsRoutingFollowing() || (router.actionAfterBuild == RouteBuildAction::Resume && rm.IsRouteBuilding())) &&
      rm.IsMyPosition(RouteMarkType::Start);
  router.actionAfterBuild = resume ? RouteBuildAction::Resume : RouteBuildAction::Preview;
  [[MWMMapViewControlsManager manager] onRouteRebuildKeepingNavigation:resume];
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

+ (NSURL *)callbackURLFromString:(NSString *)callbackString
{
  return RoutePointCallbackURL(callbackString);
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
    if (!rm.IsRouteValid())
      return;
    if (rm.GetRoutePointsCount() >= 2)
    {
      CLLocation * lastLocation = [MWMLocationManager lastLocation];
      if (rm.IsMyPosition(RouteMarkType::Start) && lastLocation)
      {
        [[MWMRoutingManager routingManager] startRoute];
        [self showNavigationMapControls];
      }
      else
      {
        // The route is not followed here, and only following saves the points, so save them for
        // restoreRouteIfNeeded.
        [self saveRoute];

        BOOL const needToRebuild =
            lastLocation && [MWMLocationManager isStarted] && !rm.IsMyPosition(RouteMarkType::Finish);
        auto const revision = rm.GetRouteRevision();

        [[MWMAlertViewController activeAlertController]
            presentPoint2PointAlertWithOkBlock:^{
              if (revision != GetFramework().GetRoutingManager().GetRouteRevision())
                return;
              [self buildFromPoint:[[MWMRoutePoint alloc] initWithLastLocationAndType:MWMRoutePointTypeStart
                                                                    intermediateIndex:0]
                        bestRouter:NO];
            }
                                 needToRebuild:needToRebuild];
      }
    }
  };

  if ([MWMSettings routingDisclaimerApproved])
  {
    doStart();
  }
  else
  {
    auto const revision = GetFramework().GetRoutingManager().GetRouteRevision();
    [[MWMAlertViewController activeAlertController] presentRoutingDisclaimerAlertWithOkBlock:^{
      // A second link may have replaced the route while the alert was open.
      if (revision != GetFramework().GetRoutingManager().GetRouteRevision())
        return;
      [MWMSettings setRoutingDisclaimerApproved];
      doStart();
    }];
  }
}

+ (void)resetRoutePresentation
{
  [MapViewController.sharedController.alertController retireRoutingAlerts];
  GetFramework().HideRouteTransitIfNeeded();
  GetFramework().DeactivateMapSelection();
  [self hideNavigationMapControls];
  [self router].canAutoAddLastLocation = YES;
}

+ (void)stop:(BOOL)removeRoutePoints
{
  [self doStop:removeRoutePoints];
  [self resetRoutePresentation];
}

+ (void)doStop:(BOOL)removeRoutePoints
{
  [self router].actionAfterBuild = RouteBuildAction::Preview;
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
    [navManager updateFollowingInfo:info type:type];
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
  auto const action = std::exchange(_actionAfterBuild, RouteBuildAction::Preview);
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
  else if (action == RouteBuildAction::Resume)
  {
    // Disconnecting before CarPlay starts its session leaves the route active and the phone controls closed.
    auto const state = MWMNavigationDashboardManager.sharedManager.state;
    NSAssert(state == MWMNavigationDashboardStateNavigation || state == MWMNavigationDashboardStateClosed,
             @"Unexpected dashboard state %lu when resuming navigation", (unsigned long)state);
    [[MWMRoutingManager routingManager] startRoute];
    if (state == MWMNavigationDashboardStateClosed)
      [MWMRouter showNavigationMapControls];
  }

  auto const revision = rm.GetRouteRevision();
  [[MWMMapViewControlsManager manager] onRouteReady:hasWarnings];
  [self updateFollowingInfo];
  if (action == RouteBuildAction::Start && revision == rm.GetRouteRevision())
    [MWMRouter start];
}

- (void)processRouteBuilderEvent:(routing::RouterResultCode)code
                       countries:(storage::CountriesSet const &)absentCountries
{
  if (code != routing::RouterResultCode::NoError && code != routing::RouterResultCode::HasWarnings)
    self.actionAfterBuild = RouteBuildAction::Preview;
  switch (code)
  {
  case routing::RouterResultCode::NoError: [self onRouteReady:NO]; break;
  case routing::RouterResultCode::HasWarnings: [self onRouteReady:YES]; break;
  case routing::RouterResultCode::NeedMoreMaps:
    // Registering an optional map resets the running routing session.
    if ([MWMRouter isOnRoute])
      break;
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
    [MWMRouter addPointAndRebuild:[[MWMRoutePoint alloc] initWithLastLocationAndType:MWMRoutePointTypeStart
                                                                   intermediateIndex:0]];
    break;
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
    auto const revision = GetFramework().GetRoutingManager().GetRouteRevision();
    [activeAlertController presentDownloaderAlertWithCountries:countries
        code:code
        cancelBlock:^{
          if (code != routing::RouterResultCode::NeedMoreMaps &&
              revision == GetFramework().GetRoutingManager().GetRouteRevision())
            [MWMRouter stopRouting];
        }
        downloadBlock:^(storage::CountriesVec const & downloadCountries, MWMVoidBlock onSuccess) {
          if (revision != GetFramework().GetRoutingManager().GetRouteRevision() || [MWMRouter isOnRoute])
            return;
          NSMutableArray * array = [NSMutableArray arrayWithCapacity:downloadCountries.size()];
          for (auto const & cid : downloadCountries)
            [array addObject:@(cid.c_str())];
          [[MWMStorage sharedStorage] downloadMaps:array onSuccess:onSuccess];
        }
        downloadCompleteBlock:^{
          if (revision == GetFramework().GetRoutingManager().GetRouteRevision() && ![MWMRouter isOnRoute])
            [MWMRouter rebuildWithBestRouter:NO];
        }];
  }
  else if ([MWMRouter hasActiveDrivingOptions])
  {
    [activeAlertController presentCustomRoutingAlert:[MWMAlert defaultAlertWithTitle:L(@"unable_to_calc_alert_title")
                                                                             message:L(@"unable_to_calc_alert_subtitle")
                                                                    rightButtonTitle:L(@"settings")
                                                                     leftButtonTitle:L(@"cancel")
                                                                   rightButtonAction:^{
                                                                     [[MapViewController sharedController]
                                                                         openDrivingOptions];
                                                                   }]];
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
  [[MWMAlertViewController activeAlertController] retireRoutingAlerts];
  [[MWMMapViewControlsManager manager] onRouteStart];
}

+ (void)hideNavigationMapControls
{
  [[MWMMapViewControlsManager manager] onRouteStop];
}

@end
