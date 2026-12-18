#import "MapsAppDelegate.h"

#import "EAGLView.h"
#import "MWMAuthorizationCommon.h"
#import "MWMCoreRouterType.h"
#import "MWMFrameworkListener.h"
#import "MWMFrameworkObservers.h"
#import "MWMMapViewControlsManager.h"
#import "MWMRoutePoint+CPP.h"
#import "MWMRouter.h"
#import "MWMSearch+CoreSpotlight.h"
#import "MWMSettings.h"
#import "MWMTextToSpeech.h"
#import "MapViewController.h"
#import "NSDate+TimeDistance.h"
#import "SwiftBridge.h"

#import <CoreSpotlight/CoreSpotlight.h>
#import <CoreTelephony/CTTelephonyNetworkInfo.h>
#import <UserNotifications/UserNotifications.h>

#import <CoreApi/AppInfo.h>
#import <CoreApi/Framework.h>
#import <CoreApi/MWMFrameworkHelper.h>

#include "map/gps_tracker.hpp"

#include "platform/background_downloader_ios.h"
#include "platform/local_country_file_utils.hpp"

#include "base/assert.hpp"

#include "private.h"

namespace
{
NSString * const kUDLastLaunchDateKey = @"LastLaunchDate";
NSString * const kUDSessionsCountKey = @"SessionsCount";
NSString * const kUDFirstVersionKey = @"FirstVersion";
NSString * const kUDLastShareRequstDate = @"LastShareRequestDate";
NSString * const kUDAutoNightModeOff = @"AutoNightModeOff";
NSString * const kIOSIDFA = @"IFA";
NSString * const kBundleVersion = @"BundleVersion";

// Class C data stays readable after the first unlock, even when protectedDataAvailable is false.
bool CanAccessFilesAfterFirstUnlock()
{
  if (UIApplication.sharedApplication.protectedDataAvailable)
    return true;

  NSString * probe = [NSTemporaryDirectory() stringByAppendingPathComponent:@"first_unlock_probe"];
  NSData * data = [@"1" dataUsingEncoding:NSUTF8StringEncoding];
  NSError * error = nil;
  if ([data writeToFile:probe options:NSDataWritingFileProtectionCompleteUntilFirstUserAuthentication error:&error])
  {
    // Reopen the protected file to check access after Foundation has applied the protection class.
    BOOL const readable = [NSData dataWithContentsOfFile:probe options:0 error:&error] != nil;
    [NSFileManager.defaultManager removeItemAtPath:probe error:nil];
    if (readable)
      return true;
  }
  // A full disk or other unrelated write failure should still allow ordinary startup.
  if ([error.domain isEqualToString:NSCocoaErrorDomain] &&
      (error.code == NSFileReadNoPermissionError || error.code == NSFileWriteNoPermissionError))
    return false;
  NSError * posixError =
      [error.domain isEqualToString:NSPOSIXErrorDomain] ? error : error.userInfo[NSUnderlyingErrorKey];
  return ![posixError.domain isEqualToString:NSPOSIXErrorDomain] ||
         (posixError.code != EACCES && posixError.code != EPERM);
}

/// Adds needed localized strings to C++ code
/// @TODO Refactor localization mechanism to make it simpler
void InitLocalizedStrings()
{
  Framework & f = GetFramework();

  f.AddString("core_entrance", L(@"core_entrance").UTF8String);
  f.AddString("core_exit", L(@"core_exit").UTF8String);
  f.AddString("core_my_places", L(@"core_my_places").UTF8String);
  f.AddString("core_my_position", L(@"core_my_position").UTF8String);
  f.AddString("core_placepage_unknown_place", L(@"core_placepage_unknown_place").UTF8String);
  f.AddString("open_in_app", L(@"open_in_app").UTF8String);
  f.AddString("postal_code", L(@"postal_code").UTF8String);
  f.AddString("share_my_position", L(@"share_my_position").UTF8String);
  f.AddString("share_open_in_om_or_browser", L(@"share_open_in_om_or_browser").UTF8String);
  f.AddString("share_get_om", L(@"share_get_om").UTF8String);
}
}  // namespace

using namespace osm_auth_ios;

@interface MapsAppDelegate () <MWMStorageObserver>

@property(nonatomic) NSInteger standbyCounter;
@property(nonatomic) BOOL standbyDisabledForDownloads;
@property(nonatomic) MWMBackgroundFetchScheduler * backgroundFetchScheduler;

@end

@implementation MapsAppDelegate
{
  UINavigationController * _mainNavigationController;
  NSMutableArray<dispatch_block_t> * _storageReadyActions;
  BOOL _startingCore;
  BOOL _isStorageReady;
  BOOL _deferredForFirstUnlock;
  BOOL _checkingRestoredDownloads;
  BOOL _restoredDownloadsKnown;
  BOOL _backgroundMapEventsPending;
  BOOL _pendingWillEnterForeground;
  BOOL _applicationActive;
  BOOL _coreActive;
}

@synthesize isStorageReady = _isStorageReady;

+ (MapsAppDelegate *)theApp
{
  return (MapsAppDelegate *)UIApplication.sharedApplication.delegate;
}

- (void)completeOAuth2Authorization
{
  AuthorizationStoreCredentialsWithOauth2Code(GetFramework().GetParsedOAuth2Code());
}

- (BOOL)isDrapeEngineCreated
{
  return self.mapViewController.mapView.drapeEngineCreated;
}

- (void)searchQuery:(SearchQuery *)query
{
  if (!self.isDrapeEngineCreated)
  {
    dispatch_async(dispatch_get_main_queue(), ^{ [self searchQuery:query]; });
    return;
  }
  [[MWMMapViewControlsManager manager] search:query];
}

- (void)commonInit
{
  GetFramework().SetupMeasurementSystem();
  [[MWMStorage sharedStorage] addObserver:self];
  [MapsAppDelegate customizeAppearance];

  self.standbyCounter = 0;
  [self updateApplicationIconBadgeNumber];
  [TrackRecordingManager.shared setup];
}

#pragma mark - Application lifecycle

// With UIScene adopted, UIKit reports activation and background transitions per scene and no
// longer calls the UIApplicationDelegate lifecycle methods. The framework, rendering and location
// updates must follow the application as a whole: stay active while any scene (phone or CarPlay)
// is in the foreground and go to background only when all of them are. That aggregate is exactly
// what the app-wide UIApplication notifications express, and UIKit keeps posting them for
// scene-based apps.
- (void)observeApplicationLifecycle
{
  NSNotificationCenter * nc = NSNotificationCenter.defaultCenter;
  [nc addObserver:self
         selector:@selector(handleApplicationDidBecomeActive:)
             name:UIApplicationDidBecomeActiveNotification
           object:nil];
  [nc addObserver:self
         selector:@selector(handleApplicationWillResignActive:)
             name:UIApplicationWillResignActiveNotification
           object:nil];
  [nc addObserver:self
         selector:@selector(handleApplicationWillEnterForeground:)
             name:UIApplicationWillEnterForegroundNotification
           object:nil];
  [nc addObserver:self
         selector:@selector(handleApplicationDidEnterBackground:)
             name:UIApplicationDidEnterBackgroundNotification
           object:nil];
}

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)launchOptions
{
  NSLog(@"application:didFinishLaunchingWithOptions: %@", launchOptions);

  [self observeApplicationLifecycle];
  [NSNotificationCenter.defaultCenter addObserver:self
                                         selector:@selector(protectedDataDidBecomeAvailable:)
                                             name:UIApplicationProtectedDataDidBecomeAvailable
                                           object:nil];
  [self startCoreIfPossible];

  return YES;
}

- (void)protectedDataDidBecomeAvailable:(NSNotification *)notification
{
  dispatch_async(dispatch_get_main_queue(), ^{ [self startCoreIfPossible]; });
}

- (void)performWhenStorageReady:(dispatch_block_t)action
{
  if (self.isStorageReady)
  {
    action();
    return;
  }
  if (_storageReadyActions == nil)
    _storageReadyActions = [NSMutableArray array];
  [_storageReadyActions addObject:[action copy]];
  [self startCoreIfPossible];
}

- (void)startCoreIfPossible
{
  if (self.isStorageReady || _startingCore)
    return;
  if (!CanAccessFilesAfterFirstUnlock())
  {
    if (!_deferredForFirstUnlock)
      LOG(LINFO, ("Core startup is deferred until the first unlock"));
    _deferredForFirstUnlock = YES;
    return;
  }
  // The task snapshot can omit transfers whose completed files are still waiting for delivery.
  // Let that batch publish its files before queue restoration can start replacement tasks.
  if (_backgroundMapEventsPending)
    return;
  if (_deferredForFirstUnlock && !_restoredDownloadsKnown)
  {
    if (!_checkingRestoredDownloads)
    {
      _checkingRestoredDownloads = YES;
      [[BackgroundDownloader sharedBackgroundMapDownloader] whenRestoredTasksKnown:^{
        self->_restoredDownloadsKnown = YES;
        [self startCoreIfPossible];
      }];
    }
    return;
  }

  _startingCore = YES;
  [NSNotificationCenter.defaultCenter removeObserver:self name:UIApplicationProtectedDataDidBecomeAvailable object:nil];
  [MWMSettings initializeLogging];
  NSBundle * bundle = NSBundle.mainBundle;
  NSString * appName = [bundle objectForInfoDictionaryKey:@"CFBundleName"];
  auto const & platform = GetPlatform();
  LOG(LINFO, (appName.UTF8String, bundle.bundleIdentifier.UTF8String, platform.Version(),
              "started, detected CPU cores:", platform.CpuCores()));
  InitLocalizedStrings();
  [MWMThemeManager invalidate];

  [self commonInit];

  if ([FirstSession isFirstSession])
    [self firstLaunchSetup];
  else
    [self incrementSessionCount];
  [self enableTTSForTheFirstTime];

  if (![MapsAppDelegate isTestsEnvironment])
    [[iCloudSynchronizaionManager shared] start];

  _isStorageReady = YES;
  _startingCore = NO;
  NSArray<dispatch_block_t> * actions = _storageReadyActions;
  _storageReadyActions = nil;
  for (dispatch_block_t action in actions)
    action();
  if (_pendingWillEnterForeground)
  {
    _pendingWillEnterForeground = NO;
    [self showTrackWarningIfNeeded];
  }
  if (_applicationActive)
    [self activateCore];
}

- (void)handleShortcutItem:(UIApplicationShortcutItem *)shortcutItem completionHandler:(void (^)(BOOL))completionHandler
{
  [self.mapViewController performAction:shortcutItem.type];
  completionHandler(YES);
}

- (void)runBackgroundTasks:(NSArray<BackgroundFetchTask *> * _Nonnull)tasks
         completionHandler:(void (^_Nullable)(UIBackgroundFetchResult))completionHandler
{
  self.backgroundFetchScheduler = [[MWMBackgroundFetchScheduler alloc] initWithTasks:tasks
                                                                   completionHandler:^(UIBackgroundFetchResult result) {
                                                                     if (completionHandler)
                                                                       completionHandler(result);
                                                                   }];
  [self.backgroundFetchScheduler run];
}

- (void)applicationWillTerminate:(UIApplication *)application
{
  if (!self.isStorageReady)
    return;
  [self.mapViewController onTerminate];
  // Global cleanup
  DeleteFramework();
}

- (void)handleApplicationDidEnterBackground:(NSNotification *)notification
{
  _pendingWillEnterForeground = NO;
  if (!self.isStorageReady)
    return;
  LOG(LINFO, ("applicationDidEnterBackground - begin"));
  [DeepLinkHandler.shared reset];

  auto tasks = @[[[MWMBackgroundEditsUpload alloc] init]];
  [self runBackgroundTasks:tasks completionHandler:nil];

  [MWMRouter saveRouteIfNeeded];
  LOG(LINFO, ("applicationDidEnterBackground - end"));
}

- (void)handleApplicationWillResignActive:(NSNotification *)notification
{
  _applicationActive = NO;
  if (!_coreActive)
    return;
  _coreActive = NO;
  LOG(LINFO, ("applicationWillResignActive - begin"));
  [self.mapViewController onGetFocus:NO];
  auto & f = GetFramework();
  f.SetRenderingDisabled(false);
  [MWMLocationManager applicationWillResignActive];
  f.EnterBackground();
  LOG(LINFO, ("applicationWillResignActive - end"));
}

- (void)handleApplicationWillEnterForeground:(NSNotification *)notification
{
  if (!self.isStorageReady)
  {
    _pendingWillEnterForeground = YES;
    [self startCoreIfPossible];
    return;
  }
  [self showTrackWarningIfNeeded];
}

- (void)showTrackWarningIfNeeded
{
  LOG(LINFO, ("applicationWillEnterForeground - begin"));
  if (!GpsTracker::Instance().IsEnabled())
    return;

  MWMViewController * topVc =
      static_cast<MWMViewController *>(self.mapViewController.navigationController.topViewController);
  if (![topVc isKindOfClass:[MWMViewController class]])
    return;

  if ([MWMSettings isTrackWarningAlertShown])
    return;

  [topVc.alertController presentTrackWarningAlertWithCancelBlock:^{ GetFramework().DiscardTrackRecording(); }];

  [MWMSettings setTrackWarningAlertShown:YES];
  LOG(LINFO, ("applicationWillEnterForeground - end"));
}

- (void)handleApplicationDidBecomeActive:(NSNotification *)notification
{
  _applicationActive = YES;
  if (!self.isStorageReady)
  {
    [self startCoreIfPossible];
    return;
  }
  [self activateCore];
}

- (void)activateCore
{
  if (_coreActive)
    return;
  _coreActive = YES;
  LOG(LINFO, ("applicationDidBecomeActive - begin"));

  auto & f = GetFramework();
  f.EnterForeground();
  [self.mapViewController onGetFocus:YES];
  f.SetRenderingEnabled();
  [MWMLocationManager applicationDidBecomeActive];
  // Unit tests exercise indexing with a mock and must not modify the system index.
  if (![MapsAppDelegate isTestsEnvironment])
    [MWMSearch addCategoriesToSpotlight];
  [MWMKeyboard applicationDidBecomeActive];
  [MWMTextToSpeech applicationDidBecomeActive];

  uint64_t const kRateUsRequestDisplayingDelay = 4;
  dispatch_after(dispatch_time(DISPATCH_TIME_NOW, kRateUsRequestDisplayingDelay * NSEC_PER_SEC),
                 dispatch_get_main_queue(), ^{ [[RateUsManager shared] showSKStoreReviewRequest]; });

  LOG(LINFO, ("applicationDidBecomeActive - end"));
}

// TODO: Drape enabling and iCloud sync are skipped during the test run due to the app crashing in teardown. This is a
// temporary solution. Drape should be properly disabled instead of merely skipping the enabling process.
+ (BOOL)isTestsEnvironment
{
  NSProcessInfo * processInfo = [NSProcessInfo processInfo];
  NSArray<NSString *> * launchArguments = [processInfo arguments];
  BOOL isTests = [launchArguments containsObject:@"-IsTests"];
  return isTests;
}

- (BOOL)handleUserActivity:(NSUserActivity *)userActivity
{
  if ([userActivity.activityType isEqualToString:CSSearchableItemActionType])
  {
    NSString * identifier = userActivity.userInfo[CSSearchableItemActivityIdentifier];
    SearchQuery * query = [MWMSearch searchQueryForSpotlightIdentifier:identifier];
    if (!query)
      return NO;
    [self searchQuery:query];
    return YES;
  }
  else if ([userActivity.activityType isEqualToString:NSUserActivityTypeBrowsingWeb] && userActivity.webpageURL != nil)
  {
    LOG(LINFO, ("handleUserActivity", userActivity.webpageURL.absoluteString.UTF8String));
    return [DeepLinkHandler.shared applicationDidReceiveUniversalLink:userActivity.webpageURL];
  }

  return NO;
}

+ (void)customizeAppearanceForNavigationBar:(UINavigationBar *)navigationBar
{
  auto backImage =
      [[UIImage imageNamed:@"ic_nav_bar_back_sys"] imageWithRenderingMode:UIImageRenderingModeAlwaysOriginal];
  navigationBar.backIndicatorImage = backImage;
  navigationBar.backIndicatorTransitionMaskImage = backImage;
}

+ (void)customizeAppearance
{
  [UIButton appearance].exclusiveTouch = YES;

  [self customizeAppearanceForNavigationBar:[UINavigationBar appearance]];
}

- (void)showMap
{
  [self.mainNavigationController popToRootViewControllerAnimated:YES];
}

- (void)updateApplicationIconBadgeNumber
{
  auto const number = [self badgeNumber];

  // Delay init because BottomTabBarViewController.controller is null here.
  dispatch_async(dispatch_get_main_queue(), ^{
    [UIApplication.sharedApplication setApplicationIconBadgeNumber:number];
    BottomTabBarViewController.controller.isApplicationBadgeHidden = (number == 0);
  });
}

- (NSUInteger)badgeNumber
{
  auto & s = GetFramework().GetStorage();
  storage::Storage::UpdateInfo updateInfo{};
  s.GetUpdateInfo(s.GetRootId(), updateInfo);
  return updateInfo.m_numberOfMwmFilesToUpdate;
}

- (void)application:(UIApplication *)application
    handleEventsForBackgroundURLSession:(NSString *)identifier
                      completionHandler:(void (^)())completionHandler
{
  // Deliver the system's temporary download URLs while storage is locked. The durable queue will
  // reuse each saved .ready file or retry a missing one as part of normal framework startup.
  _backgroundMapEventsPending = YES;
  [BackgroundDownloader sharedBackgroundMapDownloader].backgroundCompletionHandler = ^{
    self->_backgroundMapEventsPending = NO;
    completionHandler();
    [self startCoreIfPossible];
  };
}

#pragma mark - MWMStorageObserver

- (void)processCountryEvent:(NSString *)countryId
{
  // Dispatch this method after delay since there are too many events for group mwms download.
  // We do not need to update badge frequently.
  // Update after 1 second delay (after last country event) is sure enough for app badge.
  SEL const updateBadge = @selector(updateApplicationIconBadgeNumber);
  [NSObject cancelPreviousPerformRequestsWithTarget:self selector:updateBadge object:nil];
  [self performSelector:updateBadge withObject:nil afterDelay:1.0];

  // Prevent screen auto-lock while any map download is active.
  // Only call disable/enable on transitions to avoid counter drift.
  BOOL const downloading = [MWMStorage sharedStorage].downloadInProgress;
  if (downloading && !self.standbyDisabledForDownloads)
  {
    self.standbyDisabledForDownloads = YES;
    [self disableStandby];
  }
  else if (!downloading && self.standbyDisabledForDownloads)
  {
    self.standbyDisabledForDownloads = NO;
    [self enableStandby];
  }
}

#pragma mark - Properties

- (UINavigationController *)mainNavigationController
{
  // Lazily load the Main storyboard's root navigation controller so a single shared MapViewController
  // (and its Drape engine) exists even on a CarPlay-first cold launch, before MainSceneDelegate connects
  // the phone window scene. Both the phone scene and CarPlayService reuse this same instance.
  if (!_mainNavigationController)
  {
    UIStoryboard * storyboard = [UIStoryboard instance:MWMStoryboardMain];
    _mainNavigationController = (UINavigationController *)[storyboard instantiateInitialViewController];
  }
  return _mainNavigationController;
}

- (MapViewController *)mapViewController
{
  for (id vc in self.mainNavigationController.viewControllers)
    if ([vc isKindOfClass:[MapViewController class]])
      return vc;
  NSAssert(false, @"Please check the logic");
  return nil;
}

#pragma mark - TTS

- (void)enableTTSForTheFirstTime
{
  if (![MWMTextToSpeech savedLanguage].length)
    [MWMTextToSpeech setTTSEnabled:YES];
}

#pragma mark - Standby

- (void)enableStandby
{
  self.standbyCounter--;
}
- (void)disableStandby
{
  self.standbyCounter++;
}
- (void)setStandbyCounter:(NSInteger)standbyCounter
{
  _standbyCounter = MAX(0, standbyCounter);
  dispatch_async(dispatch_get_main_queue(),
                 ^{ [UIApplication sharedApplication].idleTimerDisabled = (self.standbyCounter != 0); });
}

#pragma mark - Alert logic

- (void)firstLaunchSetup
{
  NSString * currentVersion = [NSBundle.mainBundle objectForInfoDictionaryKey:(NSString *)kCFBundleVersionKey];
  NSUserDefaults * standartDefaults = NSUserDefaults.standardUserDefaults;
  [standartDefaults setObject:currentVersion forKey:kUDFirstVersionKey];
  [standartDefaults setInteger:1 forKey:kUDSessionsCountKey];
  [standartDefaults setObject:NSDate.date forKey:kUDLastLaunchDateKey];
}

- (void)incrementSessionCount
{
  NSUserDefaults * standartDefaults = NSUserDefaults.standardUserDefaults;
  NSUInteger sessionCount = [standartDefaults integerForKey:kUDSessionsCountKey];
  NSUInteger const kMaximumSessionCountForShowingShareAlert = 50;
  if (sessionCount > kMaximumSessionCountForShowingShareAlert)
    return;

  NSDate * lastLaunchDate = [standartDefaults objectForKey:kUDLastLaunchDateKey];
  if (lastLaunchDate.daysToNow > 0)
  {
    sessionCount++;
    [standartDefaults setInteger:sessionCount forKey:kUDSessionsCountKey];
    [standartDefaults setObject:NSDate.date forKey:kUDLastLaunchDateKey];
  }
}

#pragma mark - Rate

- (BOOL)userIsNew
{
  NSString * currentVersion = [NSBundle.mainBundle objectForInfoDictionaryKey:(NSString *)kCFBundleVersionKey];
  NSString * firstVersion = [NSUserDefaults.standardUserDefaults stringForKey:kUDFirstVersionKey];
  if (!firstVersion.length || firstVersionIsLessThanSecond(firstVersion, currentVersion))
    return NO;

  return YES;
}

@end
