#import <XCTest/XCTest.h>

#import "MWMAlertViewController.h"
#import "MWMFrameworkListener.h"
#import "MWMFrameworkObservers.h"
#import "MWMRoutePoint+CPP.h"
#import "MWMRouter.h"
#import "MWMRoutingManager.h"
#import "MWMRoutingOptions.h"
#import "MapViewController.h"

#include <CoreApi/Framework.h>

#include "geometry/mercator.hpp"
#include "routing/routing_options.hpp"
#include "routing/ruler_router.hpp"

#include "base/assert.hpp"

#include <chrono>
#include <memory>
#include <semaphore>
#include <utility>

@interface MWMRouter (RouteToStartTesting)
+ (void)routeToStart:(MWMRoutePoint *)origin fromLocation:(CLLocation *)location;
@end

namespace
{
struct RequestGate
{
  std::binary_semaphore m_waitingToRead{0};
  std::binary_semaphore m_mayRead{0};
  std::binary_semaphore m_didRead{0};
  std::binary_semaphore m_mayFinish{0};
};

using namespace std::chrono_literals;

// Keep the session and platform callbacks real without requiring downloaded maps.
class AvoidanceTestRouter final : public routing::RulerRouter
{
public:
  AvoidanceTestRouter(routing::RouterResultCode failure, routing::RoutingOptions::Road road,
                      std::shared_ptr<RequestGate> const & gate = {})
    : m_failure(failure)
    , m_road(road)
    , m_gate(gate)
  {}

private:
  routing::RouterResultCode CalculateRoute(routing::Checkpoints const & checkpoints, m2::PointD const & direction,
                                           bool adjust, bool alternatives, routing::RouterDelegate const & delegate,
                                           routing::RoutesResult & result) override
  {
    auto const gate = std::move(m_gate);
    if (gate)
    {
      gate->m_waitingToRead.release();
      if (!gate->m_mayRead.try_acquire_for(5s))
        return routing::RouterResultCode::InternalError;
    }
    auto const options = delegate.GetRoutingOptions();
    CHECK(options, ("Missing routing options in the submitted request"));
    bool const avoid = options->Has(m_road);
    if (gate)
    {
      gate->m_didRead.release();
      if (!gate->m_mayFinish.try_acquire_for(5s))
        return routing::RouterResultCode::InternalError;
    }
    if (avoid)
      return m_failure;
    return static_cast<routing::IRouter &>(m_ruler).CalculateRoute(checkpoints, direction, adjust, alternatives,
                                                                   delegate, result);
  }

  routing::RouterResultCode const m_failure;
  routing::RoutingOptions::Road const m_road;
  std::shared_ptr<RequestGate> m_gate;
  routing::RulerRouter m_ruler;
};
}  // namespace

@interface MWMRoutingOptionsRecoveryTests : XCTestCase <MWMFrameworkRouteBuilderObserver>
{
  MWMRouterType m_previousRouter;
  routing::RouterResultCode m_result;
  m2::PointD m_previousPosition;
  bool m_hadPosition;
}
@property(nonatomic) NSArray<MWMRoutingOptions *> * savedOptions;
@property(nonatomic) XCTestExpectation * completed;
@property(nonatomic) NSUInteger eventsCount;
@end

@implementation MWMRoutingOptionsRecoveryTests

- (void)setUp
{
  [super setUp];
  [[MapViewController sharedController] loadViewIfNeeded];
  m_previousRouter = MWMRouter.type;
  self.savedOptions = @[
    [[MWMRoutingOptions alloc] initWithRouterType:MWMRouterTypeVehicle],
    [[MWMRoutingOptions alloc] initWithRouterType:MWMRouterTypeBicycle],
    [[MWMRoutingOptions alloc] initWithRouterType:MWMRouterTypePedestrian]
  ];
  auto const & position = GetFramework().GetBookmarkManager().MyPositionMark();
  m_previousPosition = position.GetPivot();
  m_hadPosition = position.HasPosition();
  [MWMRouter stopRouting];
  [MWMRouter subscribeToEvents];
  [MWMFrameworkListener addObserver:self];
}

- (void)tearDown
{
  [MWMFrameworkListener removeObserver:self];
  self.completed = nil;
  [MWMRouter stopRouting];
  // Switching through another mode restores the real router even when its type is unchanged.
  [MWMRouter setType:m_previousRouter == MWMRouterTypeRuler ? MWMRouterTypeVehicle : MWMRouterTypeRuler];
  [MWMRouter setType:m_previousRouter];
  for (MWMRoutingOptions * options in self.savedOptions)
    [options save];
  GetFramework().GetBookmarkManager().MyPositionMark().SetUserPosition(m_previousPosition, m_hadPosition);
  [super tearDown];
}

- (void)processRouteBuilderEvent:(routing::RouterResultCode)code countries:(storage::CountriesSet const &)countries
{
  m_result = code;
  ++self.eventsCount;
  [self.completed fulfill];
}

- (void)expectResult:(routing::RouterResultCode)code action:(void (^)(void))action
{
  self.completed = [self expectationWithDescription:@"Route result"];
  action();
  [self waitForExpectations:@[self.completed] timeout:5];
  self.completed = nil;
  XCTAssertTrue(m_result == code, @"%s", routing::ToString(m_result).c_str());
  MWMAlertViewController * alerts = MWMAlertViewController.activeAlertController;
  if (alerts.isAlertDisplayed)
  {
    XCTestExpectation * closed = [self expectationWithDescription:@"Route alert closed"];
    [alerts closeAlert:^{ [closed fulfill]; }];
    [self waitForExpectations:@[closed] timeout:2];
  }
}

- (void)prepareRoute:(MWMRouterType)type
             failure:(routing::RouterResultCode)failure
                road:(routing::RoutingOptions::Road)road
{
  [MWMRouter stopRouting];
  [MWMRouter setType:type];
  auto & manager = GetFramework().GetRoutingManager();
  auto const vehicle = *routing::RoutingOptions::GetVehicleType(manager.GetRouter());
  routing::RoutingOptions::SaveToSettings(vehicle, {});
  manager.RoutingSession().SetRouter(std::make_unique<AvoidanceTestRouter>(failure, road), nullptr);
  RouteMarkData start;
  start.m_pointType = RouteMarkType::Start;
  start.m_position = {1, 1};
  manager.AddRoutePoint(std::move(start), false);
  RouteMarkData finish;
  finish.m_pointType = RouteMarkType::Finish;
  finish.m_position = {2, 2};
  manager.AddRoutePoint(std::move(finish), false);
  [self expectResult:routing::RouterResultCode::NoError action:^{ [MWMRouter rebuildWithBestRouter:NO]; }];
}

- (void)testRouteFromMyPositionPreservesTheDestination
{
  [MWMRouter setType:MWMRouterTypeRuler];
  auto & framework = GetFramework();
  auto & manager = framework.GetRoutingManager();
  RouteMarkData point;
  point.m_position = {1, 1};
  manager.AddRoutePoint(RouteMarkData(point), false);
  point.m_pointType = RouteMarkType::Intermediate;
  point.m_position = {2, 2};
  manager.AddRoutePoint(RouteMarkData(point), false);
  point.m_pointType = RouteMarkType::Finish;
  point.m_position = {3, 3};
  point.m_title = L(@"p2p_your_location").UTF8String;
  point.m_isMyPosition = true;
  manager.AddRoutePoint(RouteMarkData(point), false);

  point.m_pointType = RouteMarkType::Start;
  point.m_position = {4, 4};
  framework.GetBookmarkManager().MyPositionMark().SetUserPosition(point.m_position, true);
  MWMRoutePoint * start = [[MWMRoutePoint alloc] initWithRouteMarkData:point];
  [self expectResult:routing::RouterResultCode::NoError action:^{ [MWMRouter buildFromPoint:start bestRouter:NO]; }];

  auto const points = manager.GetRoutePoints();
  XCTAssertEqual(points.size(), 3u);
  XCTAssertTrue(points.front().m_isMyPosition);
  XCTAssertTrue(points.back().m_pointType == RouteMarkType::Finish);
  XCTAssertFalse(points.back().m_isMyPosition);
  XCTAssertTrue(points.back().m_position == m2::PointD(3, 3));
  auto * finish = MWMRouter.finishPoint;
  XCTAssertEqualObjects(finish.title, finish.latLonString);
}

- (void)testRouteToStartPreservesTheOriginalItinerary
{
  [MWMRouter setType:MWMRouterTypeRuler];
  auto & framework = GetFramework();
  auto & manager = framework.GetRoutingManager();
  RouteMarkData start;
  start.m_title = "A";
  start.m_position = {1, 1};
  manager.AddRoutePoint(RouteMarkData(start), false);
  RouteMarkData stop;
  stop.m_pointType = RouteMarkType::Intermediate;
  stop.m_position = {2, 2};
  manager.AddRoutePoint(std::move(stop), false);
  RouteMarkData finish;
  finish.m_pointType = RouteMarkType::Finish;
  finish.m_position = {3, 3};
  finish.m_isMyPosition = true;
  framework.GetBookmarkManager().MyPositionMark().SetUserPosition(finish.m_position, true);
  manager.AddRoutePoint(std::move(finish), false);
  [self expectResult:routing::RouterResultCode::NoError action:^{ [MWMRouter rebuildWithBestRouter:NO]; }];

  CLLocation * fix = [[CLLocation alloc] initWithLatitude:mercator::YToLat(5) longitude:5];
  MWMRoutePoint * origin = MWMRouter.startPoint;
  start.m_title = "Obsolete origin";
  [MWMRouter routeToStart:[[MWMRoutePoint alloc] initWithRouteMarkData:start] fromLocation:fix];
  [MWMRouter routeToStart:origin fromLocation:nil];
  XCTAssertEqual(manager.GetRoutePointsCount(), 3u);

  framework.GetBookmarkManager().MyPositionMark().SetUserPosition({4, 4}, true);
  [self expectResult:routing::RouterResultCode::NoError action:^{ [MWMRouter routeToStart:origin fromLocation:fix]; }];
  auto const points = manager.GetRoutePoints();
  XCTAssertEqual(points.size(), 4u);
  XCTAssertTrue(points.front().m_isMyPosition);
  XCTAssertTrue(points[1].m_pointType == RouteMarkType::Intermediate && points[1].m_title == "A");
  XCTAssertTrue(points[2].m_position == m2::PointD(2, 2));
  XCTAssertFalse(points.back().m_isMyPosition);
  XCTAssertTrue(points.front().m_position == m2::PointD(4, 4));
  XCTAssertTrue(points.back().m_position == m2::PointD(3, 3));
  XCTAssertFalse(manager.IsRoutingFollowing());
}

- (void)testChangedAvoidanceRetriesFailedRoutes
{
  using routing::RouterResultCode;
  using routing::RoutingOptions;
  struct Warning
  {
    MWMRouterType profile;
    MWMRoadType action;
    RoutingOptions::Road road;
  };
  Warning const warnings[] = {{MWMRouterTypeVehicle, MWMRoadTypeFerry, RoutingOptions::Ferry},
                              {MWMRouterTypeBicycle, MWMRoadTypeFerry, RoutingOptions::Ferry},
                              {MWMRouterTypePedestrian, MWMRoadTypeFerry, RoutingOptions::Ferry},
                              {MWMRouterTypePedestrian, MWMRoadTypeDifficultTrail, RoutingOptions::DifficultTrail}};
  for (auto const & warning : warnings)
  {
    for (auto const failure : {RouterResultCode::StartPointNotFound, RouterResultCode::EndPointNotFound,
                               RouterResultCode::IntermediatePointNotFound, RouterResultCode::RouteNotFound})
    {
      [self prepareRoute:warning.profile failure:failure road:warning.road];
      [self expectResult:failure action:^{ [MWMRouter avoidRoadTypeAndRebuild:warning.action]; }];
      XCTAssertFalse(MWMRouter.isRouteValid);
      XCTAssertEqual(MWMRouter.pointsCount, 2);
      MWMRoutingOptions * options = [[MWMRoutingOptions alloc] initWithRouterType:warning.profile];
      if (warning.road == RoutingOptions::DifficultTrail)
        options.avoidDifficultTrails = NO;
      else
        options.avoidFerry = NO;
      [options save];
      [self expectResult:RouterResultCode::NoError action:^{ [MWMRouter updateRoute]; }];
      XCTAssertTrue(MWMRouter.isRouteValid);
    }
  }
}

- (void)testChangedAvoidanceRetriesAfterMissingPosition
{
  [self prepareRoute:MWMRouterTypePedestrian
             failure:routing::RouterResultCode::StartPointNotFound
                road:routing::RoutingOptions::Ferry];
  auto & framework = GetFramework();
  auto & manager = framework.GetRoutingManager();
  framework.GetBookmarkManager().MyPositionMark().SetUserPosition({1, 1}, false);
  RouteMarkData start = manager.GetRoutePoints().front();
  start.m_isMyPosition = true;
  manager.ReplaceRoutePoint(RouteMarkType::Start, 0, std::move(start));
  [self expectResult:routing::RouterResultCode::NoCurrentPosition
              action:^{ [MWMRouter avoidRoadTypeAndRebuild:MWMRoadTypeFerry]; }];
  XCTAssertFalse(MWMRouter.isRoutingActive);
  NSUInteger const events = self.eventsCount;
  [MWMRouter updateRoute];
  XCTAssertEqual(self.eventsCount, events);
  framework.GetBookmarkManager().MyPositionMark().SetUserPosition({1, 1}, true);
  MWMRoutingOptions * options = [[MWMRoutingOptions alloc] initWithRouterType:MWMRouterTypePedestrian];
  options.avoidFerry = NO;
  [options save];
  [self expectResult:routing::RouterResultCode::NoError action:^{ [MWMRouter updateRoute]; }];
  XCTAssertTrue(MWMRouter.isRouteValid);
}

- (void)testEditAfterWorkerReadIsAppliedToSuccessfulAndFailedPlans
{
  using routing::RouterResultCode;
  using routing::RoutingOptions;
  auto const vehicle = routing::VehicleType::Pedestrian;
  for (bool const startsAvoiding : {false, true})
  {
    [self prepareRoute:MWMRouterTypePedestrian
               failure:RouterResultCode::StartPointNotFound
                  road:routing::RoutingOptions::Ferry];
    RoutingOptions::SaveToSettings(vehicle, RoutingOptions(startsAvoiding ? RoutingOptions::Steps : 0));
    auto const gate = std::make_shared<RequestGate>();
    GetFramework().GetRoutingManager().RoutingSession().SetRouter(
        std::make_unique<AvoidanceTestRouter>(RouterResultCode::StartPointNotFound, RoutingOptions::Steps, gate),
        nullptr);
    auto const first = startsAvoiding ? RouterResultCode::StartPointNotFound : RouterResultCode::NoError;
    auto const second = startsAvoiding ? RouterResultCode::NoError : RouterResultCode::StartPointNotFound;
    [self expectResult:first
                action:^{
                  [MWMRouter rebuildWithBestRouter:NO];
                  XCTAssertTrue(gate->m_waitingToRead.try_acquire_for(5s));
                  gate->m_mayRead.release();
                  XCTAssertTrue(gate->m_didRead.try_acquire_for(5s));
                  MWMRoutingOptions * options = [[MWMRoutingOptions alloc] initWithRouterType:MWMRouterTypePedestrian];
                  options.avoidSteps = !startsAvoiding;
                  [options save];
                  gate->m_mayFinish.release();
                }];
    [self expectResult:second action:^{ [MWMRouter updateRoute]; }];
    XCTAssertEqual(MWMRouter.isRouteValid, startsAvoiding);
  }
}

- (void)testWorkerUsesSubmittedOptionsWhenEditIsRevertedBeforeTheResult
{
  using routing::RouterResultCode;
  using routing::RoutingOptions;
  [self prepareRoute:MWMRouterTypePedestrian
             failure:RouterResultCode::StartPointNotFound
                road:routing::RoutingOptions::Ferry];
  auto const gate = std::make_shared<RequestGate>();
  GetFramework().GetRoutingManager().RoutingSession().SetRouter(
      std::make_unique<AvoidanceTestRouter>(RouterResultCode::StartPointNotFound, RoutingOptions::Steps, gate),
      nullptr);
  [self expectResult:RouterResultCode::NoError
              action:^{
                [MWMRouter rebuildWithBestRouter:NO];
                XCTAssertTrue(gate->m_waitingToRead.try_acquire_for(5s));
                MWMRoutingOptions * options = [[MWMRoutingOptions alloc] initWithRouterType:MWMRouterTypePedestrian];
                options.avoidSteps = YES;
                [options save];
                gate->m_mayRead.release();
                XCTAssertTrue(gate->m_didRead.try_acquire_for(5s));
                options.avoidSteps = NO;
                [options save];
                gate->m_mayFinish.release();
              }];
  [MWMRouter updateRoute];
  XCTAssertTrue(MWMRouter.isRouteValid);
}

- (void)testPreviewBuiltThroughRoutingManagerCanRecoverFromAnInFlightEdit
{
  using routing::RouterResultCode;
  using routing::RoutingOptions;
  auto const vehicle = routing::VehicleType::Car;
  [self prepareRoute:MWMRouterTypeVehicle
             failure:RouterResultCode::StartPointNotFound
                road:routing::RoutingOptions::Ferry];
  RoutingOptions::SaveToSettings(vehicle, RoutingOptions(RoutingOptions::Ferry));
  auto const gate = std::make_shared<RequestGate>();
  GetFramework().GetRoutingManager().RoutingSession().SetRouter(
      std::make_unique<AvoidanceTestRouter>(RouterResultCode::StartPointNotFound, RoutingOptions::Ferry, gate),
      nullptr);
  [self expectResult:RouterResultCode::StartPointNotFound
              action:^{
                NSError * error = nil;
                [[MWMRoutingManager routingManager] buildRouteWithDidFailError:&error];
                XCTAssertNil(error);
                XCTAssertTrue(gate->m_waitingToRead.try_acquire_for(5s));
                gate->m_mayRead.release();
                XCTAssertTrue(gate->m_didRead.try_acquire_for(5s));
                MWMRoutingOptions * options = [[MWMRoutingOptions alloc] initWithRouterType:MWMRouterTypeVehicle];
                options.avoidFerry = NO;
                [options save];
                gate->m_mayFinish.release();
              }];
  [self expectResult:RouterResultCode::NoError action:^{ [MWMRouter updateRoute]; }];
  XCTAssertTrue(MWMRouter.isRouteValid);
}

- (void)testChangedAvoidanceDoesNotRestartNavigationOrAnEmptyPlan
{
  [self prepareRoute:MWMRouterTypePedestrian
             failure:routing::RouterResultCode::StartPointNotFound
                road:routing::RoutingOptions::Ferry];
  auto & manager = GetFramework().GetRoutingManager();
  GetFramework().GetBookmarkManager().MyPositionMark().SetUserPosition({1, 1}, true);
  RouteMarkData start = manager.GetRoutePoints().front();
  start.m_isMyPosition = true;
  manager.ReplaceRoutePoint(RouteMarkType::Start, 0, std::move(start));
  [self expectResult:routing::RouterResultCode::NoError action:^{ [MWMRouter rebuildWithBestRouter:NO]; }];
  XCTAssertTrue(manager.RoutingSession().EnableFollowMode());
  MWMRoutingOptions * options = [[MWMRoutingOptions alloc] initWithRouterType:MWMRouterTypePedestrian];
  options.avoidFerry = YES;
  [options save];
  [MWMRouter updateRoute];
  XCTAssertTrue(MWMRouter.isOnRoute);
  [MWMRouter stopRouting];
  NSUInteger const events = self.eventsCount;
  [MWMRouter updateRoute];
  XCTAssertEqual(self.eventsCount, events);
}

@end
