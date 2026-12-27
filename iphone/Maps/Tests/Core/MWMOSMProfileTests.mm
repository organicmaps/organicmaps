#import <XCTest/XCTest.h>

#import <CoreApi/MWMTypes.h>

#import "MWMAuthorizationLoginViewController.h"
#import "MWMAuthorizationOSMLoginViewController.h"
#import "MWMNetworkPolicy+UI.h"
#import "MWMSettings.h"
#import "MapsAppDelegate.h"

#include "editor/server_api.hpp"

namespace osm_auth_ios
{
void RefreshOSMUserProfile(NSUserDefaults * defaults, MWMNetworkPolicy * policy,
                           osm::UserPreferences (^load)(NSString *));
void ExchangeOAuth2Code(std::string code, std::string (^exchange)(std::string const &), void (^completion)(BOOL));
}  // namespace osm_auth_ios

@interface MapsAppDelegate (OSMProfileTests)
- (void)dismissOSMLoginFrom:(UIViewController *)login;
@end

@interface DeferredProfilePolicy : MWMNetworkPolicy
@property(nonatomic, copy) MWMBoolBlock reply;
@end

@implementation DeferredProfilePolicy

- (void)callOnlineApi:(MWMBoolBlock)onlineCall
{
  self.reply = onlineCall;
}

@end

@interface MWMOSMProfileTests : XCTestCase
@property(nonatomic) NSUserDefaults * defaults;
@property(nonatomic) DeferredProfilePolicy * policy;
@end

@implementation MWMOSMProfileTests

- (void)setUp
{
  [super setUp];
  NSString * suite = NSUUID.UUID.UUIDString;
  self.defaults = [[NSUserDefaults alloc] initWithSuiteName:suite];
  NSUserDefaults * defaults = self.defaults;
  [self addTeardownBlock:^{ [defaults removePersistentDomainForName:suite]; }];
  [self.defaults setObject:@"first" forKey:@"OSMAuthToken"];
  [self.defaults setInteger:7 forKey:@"OSMUserChangesetsCount"];
  self.policy = [DeferredProfilePolicy new];
}

- (void)tearDown
{
  self.policy.reply = nil;
  [super tearDown];
}

- (void)testDelayedPermissionRefreshesCachedProfileOnMain
{
  XCTestExpectation * updated =
      [self expectationForNotification:MWMOSMUserProfileDidChangeNotification
                                object:self.defaults
                               handler:^BOOL(NSNotification * notification) {
                                 XCTAssertTrue(NSThread.isMainThread);
                                 XCTAssertEqualObjects([self.defaults stringForKey:@"UDOsmUserName"], @"Mapper");
                                 XCTAssertEqual([self.defaults integerForKey:@"OSMUserChangesetsCount"], 42);
                                 return YES;
                               }];
  osm_auth_ios::RefreshOSMUserProfile(self.defaults, self.policy, ^(NSString * token) {
    XCTAssertFalse(NSThread.isMainThread);
    XCTAssertEqualObjects(token, @"first");
    return osm::UserPreferences{.m_displayName = "Mapper", .m_changesets = 42};
  });
  XCTAssertEqual([self.defaults integerForKey:@"OSMUserChangesetsCount"], 7);
  self.policy.reply(YES);
  [self waitForExpectations:@[updated] timeout:3];
}

- (void)testBrowserLoginHandlesNetworkFailureOnMain
{
  XCTestExpectation * failed = [self expectationWithDescription:@"Exchange failed"];
  osm_auth_ios::ExchangeOAuth2Code("test",
                                   ^std::string(std::string const & code) {
                                     XCTAssertFalse(NSThread.isMainThread);
                                     XCTAssertTrue(code == "test");
                                     MYTHROW(osm::OsmOAuth::NetworkError, ("Offline"));
                                   },
                                   ^(BOOL success) {
                                     XCTAssertTrue(NSThread.isMainThread);
                                     XCTAssertFalse(success);
                                     [failed fulfill];
                                   });
  [self waitForExpectations:@[failed] timeout:3];
}

- (void)testBrowserSignInClosesThePasswordForm
{
  MapsAppDelegate * app = MapsAppDelegate.theApp;
  UINavigationController * navigation = app.mainNavigationController;
  UIViewController * root = navigation.topViewController;
  [self addTeardownBlock:^{ [navigation popToViewController:root animated:NO]; }];
  [navigation pushViewController:[MWMAuthorizationLoginViewController new] animated:NO];
  MWMAuthorizationOSMLoginViewController * password = [MWMAuthorizationOSMLoginViewController new];
  [navigation pushViewController:password animated:NO];

  [app dismissOSMLoginFrom:password];
  NSPredicate * closed = [NSPredicate predicateWithFormat:@"topViewController == %@", root];
  [self expectationForPredicate:closed evaluatedWithObject:navigation handler:nil];
  [self waitForExpectationsWithTimeout:3 handler:nil];
}

- (void)testDeniedPermissionAndAccountChangeWhileAskingSkipTheRequest
{
  for (BOOL permitted : {NO, YES})
  {
    osm_auth_ios::RefreshOSMUserProfile(self.defaults, self.policy, ^(NSString * token) {
      XCTFail(@"Unexpected profile request");
      return osm::UserPreferences{};
    });
    if (permitted)
      [self.defaults setObject:@"replacement" forKey:@"OSMAuthToken"];
    self.policy.reply(permitted);
    [self waitForSuccessfulRefresh];
  }
}

- (void)testFailedRequestPreservesTheCacheForRetry
{
  osm_auth_ios::RefreshOSMUserProfile(self.defaults, self.policy, ^osm::UserPreferences(NSString * token) {
    MYTHROW(osm::OsmOAuth::NetworkError, ("Offline"));
  });
  self.policy.reply(YES);
  [self waitForSuccessfulRefresh];
}

- (void)testLogoutDiscardsInFlightProfileAndSkipsQueuedRefresh
{
  XCTestExpectation * started = [self expectationWithDescription:@"Profile loading"];
  dispatch_semaphore_t resume = dispatch_semaphore_create(0);
  osm_auth_ios::RefreshOSMUserProfile(self.defaults, self.policy, ^(NSString * token) {
    [started fulfill];
    dispatch_semaphore_wait(resume, DISPATCH_TIME_FOREVER);
    return osm::UserPreferences{.m_displayName = "Old account", .m_changesets = 42};
  });
  self.policy.reply(YES);
  [self waitForExpectations:@[started] timeout:3];
  osm_auth_ios::RefreshOSMUserProfile(self.defaults, self.policy, ^(NSString * token) {
    XCTFail(@"The queued refresh must skip a signed-out account");
    return osm::UserPreferences{};
  });
  self.policy.reply(YES);
  [self.defaults removeObjectForKey:@"OSMAuthToken"];
  [self.defaults removeObjectForKey:@"OSMUserChangesetsCount"];
  dispatch_semaphore_signal(resume);
  [self.defaults setObject:@"second" forKey:@"OSMAuthToken"];
  [self waitForSuccessfulRefresh];
}

// A successful response drains earlier requests and their main-queue updates.
- (void)waitForSuccessfulRefresh
{
  NSString * previousName = [self.defaults stringForKey:@"UDOsmUserName"];
  NSNumber * previousCount = [self.defaults objectForKey:@"OSMUserChangesetsCount"];
  XCTestExpectation * updated =
      [self expectationForNotification:MWMOSMUserProfileDidChangeNotification
                                object:self.defaults
                               handler:^BOOL(NSNotification * notification) {
                                 XCTAssertEqualObjects([self.defaults stringForKey:@"UDOsmUserName"], @"New account");
                                 return YES;
                               }];
  osm_auth_ios::RefreshOSMUserProfile(self.defaults, self.policy, ^(NSString * token) {
    dispatch_async(dispatch_get_main_queue(), ^{
      XCTAssertEqualObjects([self.defaults stringForKey:@"UDOsmUserName"], previousName);
      XCTAssertEqualObjects([self.defaults objectForKey:@"OSMUserChangesetsCount"], previousCount);
    });
    return osm::UserPreferences{.m_displayName = "New account", .m_changesets = 1};
  });
  self.policy.reply(YES);
  [self waitForExpectations:@[updated] timeout:3];
}

@end
