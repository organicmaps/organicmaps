#import <XCTest/XCTest.h>

#import <CoreApi/MWMTypes.h>

#import "MWMNetworkPolicy+UI.h"
#import "MWMSettings.h"

#include "editor/server_api.hpp"

#include <stdexcept>

namespace osm_auth_ios
{
void RefreshOSMUserProfile(NSUserDefaults * defaults, MWMNetworkPolicy * policy,
                           osm::UserPreferences (^load)(NSString *));
}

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
  }
  XCTAssertEqual([self.defaults integerForKey:@"OSMUserChangesetsCount"], 7);
}

- (void)testFailedRequestPreservesTheCacheForRetry
{
  osm_auth_ios::RefreshOSMUserProfile(self.defaults, self.policy,
                                      ^osm::UserPreferences(NSString * token) { throw std::runtime_error("Offline"); });
  self.policy.reply(YES);

  XCTestExpectation * updated = [self expectationForNotification:MWMOSMUserProfileDidChangeNotification
                                                          object:self.defaults
                                                         handler:nil];
  osm_auth_ios::RefreshOSMUserProfile(self.defaults, self.policy, ^(NSString * token) {
    XCTAssertEqual([self.defaults integerForKey:@"OSMUserChangesetsCount"], 7);
    return osm::UserPreferences{.m_displayName = "Mapper", .m_changesets = 8};
  });
  self.policy.reply(YES);
  [self waitForExpectations:@[updated] timeout:3];
  XCTAssertEqual([self.defaults integerForKey:@"OSMUserChangesetsCount"], 8);
}

- (void)testLogoutBeforeCompletionDiscardsTheOldProfile
{
  XCTestExpectation * loaded = [self expectationWithDescription:@"Profile loaded"];
  osm_auth_ios::RefreshOSMUserProfile(self.defaults, self.policy, ^(NSString * token) {
    [loaded fulfill];
    return osm::UserPreferences{.m_displayName = "Old account", .m_changesets = 42};
  });
  self.policy.reply(YES);
  [self.defaults removeObjectForKey:@"OSMAuthToken"];
  [self.defaults removeObjectForKey:@"OSMUserChangesetsCount"];
  [self waitForExpectations:@[loaded] timeout:3];

  // A subsequent refresh completes after the first response has been processed.
  [self.defaults setObject:@"second" forKey:@"OSMAuthToken"];
  XCTestExpectation * updated =
      [self expectationForNotification:MWMOSMUserProfileDidChangeNotification
                                object:self.defaults
                               handler:^BOOL(NSNotification * notification) {
                                 XCTAssertEqualObjects([self.defaults stringForKey:@"UDOsmUserName"], @"New account");
                                 return YES;
                               }];
  osm_auth_ios::RefreshOSMUserProfile(self.defaults, self.policy, ^(NSString * token) {
    dispatch_async(dispatch_get_main_queue(), ^{
      XCTAssertNil([self.defaults stringForKey:@"UDOsmUserName"]);
      XCTAssertNil([self.defaults objectForKey:@"OSMUserChangesetsCount"]);
    });
    return osm::UserPreferences{.m_displayName = "New account", .m_changesets = 1};
  });
  self.policy.reply(YES);
  [self waitForExpectations:@[updated] timeout:3];
}

@end
