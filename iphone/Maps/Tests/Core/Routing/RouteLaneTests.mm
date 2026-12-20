#import <XCTest/XCTest.h>

#import "MWMNavigationDashboardEntity.h"
#import "MWMRouteLane+Core.h"
#import "MWMRouterType.h"

#include "routing/following_info.hpp"

@class MWMRoutePoint;

@interface MWMNavigationDashboardEntity (LanesTesting)
- (instancetype)initWithFollowingInfo:(routing::FollowingInfo const &)info
                          routePoints:(NSArray<MWMRoutePoint *> *)points
                                 type:(MWMRouterType)type;
@end

using routing::turns::lanes::LanesInfo;
using routing::turns::lanes::LaneWay;

namespace
{
LanesInfo const kLanes = {{{LaneWay::Left, LaneWay::Through}, LaneWay::Through}, {{LaneWay::Right}}};
}  // namespace

@interface RouteLaneTests : XCTestCase
@end

@implementation RouteLaneTests

- (void)testMakeRouteLanes
{
  XCTAssertEqual(MakeRouteLanes({}).count, 0u);
  XCTAssertEqual(MakeRouteLanes(kLanes).count, 2u);
  XCTAssertEqualObjects(MakeRouteLanes(kLanes), MakeRouteLanes(kLanes));

  LanesInfo other = kLanes;
  other[0].recommendedWay = LaneWay::Left;
  XCTAssertNotEqualObjects(MakeRouteLanes(kLanes), MakeRouteLanes(other));

  LanesInfo preferred = kLanes;
  preferred[0].isPreferred = true;
  XCTAssertNotEqualObjects(MakeRouteLanes(kLanes), MakeRouteLanes(preferred));
}

- (void)testDashboardEntityLanes
{
  routing::FollowingInfo info;
  info.m_distToTurn = platform::Distance(100.0);
  info.m_lanes = kLanes;
  auto vehicle = [[MWMNavigationDashboardEntity alloc] initWithFollowingInfo:info
                                                                 routePoints:@[]
                                                                        type:MWMRouterTypeVehicle];
  XCTAssertEqualObjects(vehicle.lanes, MakeRouteLanes(kLanes));
  auto pedestrian = [[MWMNavigationDashboardEntity alloc] initWithFollowingInfo:info
                                                                    routePoints:@[]
                                                                           type:MWMRouterTypePedestrian];
  XCTAssertEqual(pedestrian.lanes.count, 0u);
}

@end
