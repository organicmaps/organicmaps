#import <XCTest/XCTest.h>

#import "MWMAlertViewController+CPP.h"
#import "MWMDownloadTransitMapAlert.h"
#import "MWMFrameworkListener.h"
#import "MWMFrameworkObservers.h"
#import "MWMRouter.h"
#import "MWMRoutingManager.h"
#import "MWMRoutingOptions.h"
#import "MapViewController.h"

#import <objc/runtime.h>

#include <CoreApi/Framework.h>

#include "routing/routing_options.hpp"
#include "routing/ruler_router.hpp"

#include "base/assert.hpp"
#include "base/scope_guard.hpp"
#include "platform/settings.hpp"

#include <chrono>
#include <memory>
#include <semaphore>
#include <utility>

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

@interface MWMRouter (RouteAlertTests) <MWMFrameworkRouteBuilderObserver>
+ (MWMRouter *)router;
@end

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

- (void)testSharingApprovalBelongsToOneRouteRequest
{
  __block void (^answer)(BOOL) = nil;
  Method const present = class_getInstanceMethod(MWMAlertViewController.class,
                                                 @selector(presentRouteSharingAlertWithRecipients:completion:));
  IMP const capture = imp_implementationWithBlock(^(id, NSString * recipients, void (^completion)(BOOL)) {
    XCTAssertEqualObjects(recipients, @"https://example.org");
    answer = [completion copy];
  });
  IMP const original = method_setImplementation(present, capture);
  SCOPE_GUARD(restore, [&]
  {
    method_setImplementation(present, original);
    imp_removeBlock(capture);
  });

  auto & framework = GetFramework();
  auto & manager = framework.GetRoutingManager();
  [MWMRouter setType:MWMRouterTypeVehicle];
  manager.RoutingSession().SetRouter(std::make_unique<routing::RulerRouter>(), nullptr);
  auto const openLink = [&]
  {
    auto const type = framework.ParseAndSetApiURL("om://v2/dir?origin=1,1&destination=2,2"
                                                  "&destination_callback=https://example.org/arrival");
    XCTAssertTrue(type == url_scheme::ParsedMapApi::UrlType::Route);
    [MWMRouter buildApiRoute];
    XCTAssertEqual(manager.GetRoutePointsCount(), 0);
  };
  openLink();
  XCTAssertNotNil(answer);
  if (!answer)
    return;
  auto const stale = answer;
  openLink();
  stale(YES);
  XCTAssertEqual(manager.GetRoutePointsCount(), 0);
  [self expectResult:routing::RouterResultCode::NoError action:^{ answer(NO); }];
  XCTAssertTrue(manager.GetRoutePoints().back().m_callback.empty());

  openLink();
  [self expectResult:routing::RouterResultCode::NoError action:^{ answer(YES); }];
  XCTAssertTrue(manager.GetRoutePoints().back().m_callback == "https://example.org/arrival");
}

- (void)testObsoleteDownloaderActionsDoNotChangeReplacementLinks
{
  __block MWMVoidBlock cancel = nil;
  __block MWMVoidBlock complete = nil;
  Method const present = class_getInstanceMethod(
      MWMAlertViewController.class,
      @selector(presentDownloaderAlertWithCountries:code:cancelBlock:downloadBlock:downloadCompleteBlock:));
  IMP const capture = imp_implementationWithBlock(^(id, storage::CountriesSet const &, routing::RouterResultCode,
                                                    MWMVoidBlock onCancel, MWMDownloadBlock, MWMVoidBlock onComplete) {
    cancel = [onCancel copy];
    complete = [onComplete copy];
  });
  IMP const original = method_setImplementation(present, capture);
  SCOPE_GUARD(restore, [&]
  {
    method_setImplementation(present, original);
    imp_removeBlock(capture);
  });
  auto & framework = GetFramework();
  auto & manager = framework.GetRoutingManager();
  [MWMRouter setType:MWMRouterTypeVehicle];
  manager.RoutingSession().SetRouter(std::make_unique<routing::RulerRouter>(), nullptr);
  auto const openLink = [&](char const * url)
  {
    XCTAssertTrue(framework.ParseAndSetApiURL(url) == url_scheme::ParsedMapApi::UrlType::Route);
    [self expectResult:routing::RouterResultCode::NoError action:^{ [MWMRouter buildApiRoute]; }];
  };
  openLink("om://v2/dir?origin=1,1&destination=2,2");
  storage::CountriesSet const absent = {"Gibraltar"};
  [[MWMRouter router] processRouteBuilderEvent:routing::RouterResultCode::RouteNotFound countries:absent];
  XCTAssertNotNil(cancel);
  XCTAssertNotNil(complete);
  openLink("om://v2/dir?origin=3,3&destination=4,4");
  auto const revision = manager.GetRouteRevision();
  if (complete)
    complete();
  XCTAssertEqual(manager.GetRouteRevision(), revision, @"Old downloader completion rebuilt the new route");
  openLink("om://v2/dir?origin=5,5&destination=6,6");
  if (cancel)
    cancel();
  XCTAssertEqual([MWMRouter pointsCount], 2, @"Old downloader cancellation erased the new route");
}

- (void)testReplacingRouteRetiresOnlyItsDownloaderAlert
{
  auto & framework = GetFramework();
  [MWMRouter setType:MWMRouterTypeVehicle];
  framework.GetRoutingManager().RoutingSession().SetRouter(std::make_unique<routing::RulerRouter>(), nullptr);
  XCTAssertTrue(framework.ParseAndSetApiURL("om://v2/dir?origin=1,1&destination=2,2") ==
                url_scheme::ParsedMapApi::UrlType::Route);
  [self expectResult:routing::RouterResultCode::NoError action:^{ [MWMRouter buildApiRoute]; }];

  storage::CountriesSet const absent = {"Gibraltar"};
  [[MWMRouter router] processRouteBuilderEvent:routing::RouterResultCode::RouteNotFound countries:absent];
  MWMAlertViewController * alerts = MWMAlertViewController.activeAlertController;
  UIView * downloader = alerts.view.subviews.lastObject;
  XCTAssertTrue([downloader isKindOfClass:MWMDownloadTransitMapAlert.class]);
  [alerts presentInfoAlert:@"Unrelated alert"];
  UIView * unrelated = alerts.view.subviews.lastObject;
  XCTAssertNotEqual(unrelated, downloader);

  XCTAssertTrue(framework.ParseAndSetApiURL("om://v2/dir?origin=3,3&destination=4,4") ==
                url_scheme::ParsedMapApi::UrlType::Route);
  self.completed = [self expectationWithDescription:@"Replacement route built"];
  [MWMRouter buildApiRoute];
  [self waitForExpectations:@[self.completed] timeout:5];
  self.completed = nil;
  XCTAssertTrue(m_result == routing::RouterResultCode::NoError);
  XCTAssertNil(downloader.superview);
  XCTAssertEqual(alerts.view.subviews.lastObject, unrelated);

  XCTestExpectation * closed = [self expectationWithDescription:@"Unrelated alert closed"];
  [alerts closeAlert:^{ [closed fulfill]; }];
  [self waitForExpectations:@[closed] timeout:2];
}

- (void)waitForAlertTransition:(BOOL (^)(void))condition
{
  NSPredicate * predicate = [NSPredicate predicateWithBlock:^BOOL(id, NSDictionary *) { return condition(); }];
  XCTestExpectation * ready = [[XCTNSPredicateExpectation alloc] initWithPredicate:predicate object:nil];
  [self waitForExpectations:@[ready] timeout:2];
}

- (void)testOptionalMapsDoNotInterruptGuidance
{
  auto & framework = GetFramework();
  [MWMRouter setType:MWMRouterTypeVehicle];
  auto & session = framework.GetRoutingManager().RoutingSession();
  session.SetRouter(std::make_unique<routing::RulerRouter>(), nullptr);
  framework.GetBookmarkManager().MyPositionMark().SetUserPosition({1, 1}, true);
  XCTAssertTrue(framework.ParseAndSetApiURL("om://v2/dir?destination=2,2") == url_scheme::ParsedMapApi::UrlType::Route);
  [self expectResult:routing::RouterResultCode::NoError action:^{ [MWMRouter buildApiRoute]; }];

  auto const advisory = []
  { [[MWMRouter router] processRouteBuilderEvent:routing::RouterResultCode::NeedMoreMaps countries:{"Gibraltar"}]; };
  auto alerts = MWMAlertViewController.activeAlertController;
  advisory();
  XCTAssertTrue([alerts.view.subviews.lastObject isKindOfClass:MWMDownloadTransitMapAlert.class]);
  XCTAssertTrue(session.EnableFollowMode());
  [MWMRouter showNavigationMapControls];
  [self waitForAlertTransition:^BOOL { return !alerts.isAlertDisplayed; }];
  advisory();
  XCTAssertFalse(alerts.isAlertDisplayed);
  XCTAssertTrue(MWMRouter.isOnRoute);
}

- (void)testReplacementPreviewRetiresThePreviousLocationError
{
  auto & framework = GetFramework();
  [MWMRouter setType:MWMRouterTypeVehicle];
  framework.GetRoutingManager().RoutingSession().SetRouter(std::make_unique<routing::RulerRouter>(), nullptr);
  framework.GetBookmarkManager().MyPositionMark().SetUserPosition({}, false);
  XCTAssertTrue(framework.ParseAndSetApiURL("om://v2/nav?destination=2,2") == url_scheme::ParsedMapApi::UrlType::Route);
  [MWMRouter buildApiRoute];
  XCTAssertTrue(m_result == routing::RouterResultCode::NoCurrentPosition);
  auto alerts = MWMAlertViewController.activeAlertController;
  XCTAssertTrue(alerts.isAlertDisplayed);
  XCTAssertTrue(framework.ParseAndSetApiURL("om://v2/dir?origin=3,3&destination=4,4") ==
                url_scheme::ParsedMapApi::UrlType::Route);
  [MWMRouter buildApiRoute];
  [self waitForAlertTransition:^BOOL { return MWMRouter.isRouteValid && !alerts.isAlertDisplayed; }];
}

- (void)testLatestNavigationLinkReplacesPresentedDisclaimer
{
  bool approved = false;
  bool const hadSetting = settings::Get("IsDisclaimerApproved", approved);
  settings::Set("IsDisclaimerApproved", false);
  MapViewController * map = MapViewController.sharedController;
  SCOPE_GUARD(restore, [&]
  {
    [[MWMAlertViewController activeAlertController] retireRoutingAlerts];
    if (hadSetting)
      settings::Set("IsDisclaimerApproved", approved);
    else
      settings::Delete("IsDisclaimerApproved");
  });
  auto & framework = GetFramework();
  [MWMRouter setType:MWMRouterTypeVehicle];
  framework.GetRoutingManager().RoutingSession().SetRouter(std::make_unique<routing::RulerRouter>(), nullptr);
  framework.GetBookmarkManager().MyPositionMark().SetUserPosition({1, 1}, true);
  auto const openLink = [&](char const * url)
  {
    XCTAssertTrue(framework.ParseAndSetApiURL(url) == url_scheme::ParsedMapApi::UrlType::Route);
    [self expectResult:routing::RouterResultCode::NoError action:^{ [MWMRouter buildApiRoute]; }];
  };
  openLink("om://v2/nav?destination=2,2");
  UIViewController * first = map.presentedViewController;
  XCTAssertTrue([first isKindOfClass:UIAlertController.class]);
  XCTAssertTrue(first.isBeingPresented);
  openLink("om://v2/nav?destination=3,3");
  [self waitForAlertTransition:^BOOL {
    return [map.presentedViewController isKindOfClass:UIAlertController.class] && map.presentedViewController != first;
  }];
  [[MWMAlertViewController activeAlertController] retireRoutingAlerts];
  [self waitForAlertTransition:^BOOL { return map.presentedViewController == nil; }];
}

- (void)testReplacementLinkLeavesUnrelatedUIKitAlertPresented
{
  MapViewController * map = MapViewController.sharedController;
  UIAlertController * unrelated = [UIAlertController alertControllerWithTitle:@"Unrelated"
                                                                      message:nil
                                                               preferredStyle:UIAlertControllerStyleAlert];
  [map presentViewController:unrelated animated:YES completion:nil];
  SCOPE_GUARD(dismiss, [&] { [unrelated dismissViewControllerAnimated:NO completion:nil]; });
  XCTAssertTrue(unrelated.isBeingPresented);
  auto & framework = GetFramework();
  XCTAssertTrue(framework.ParseAndSetApiURL("om://v2/dir?destination=1,2&destination_callback=delivery://stop") ==
                url_scheme::ParsedMapApi::UrlType::Route);
  [MWMRouter buildApiRoute];
  [self waitForAlertTransition:^BOOL { return unrelated.presentedViewController != nil; }];
  UIAlertController * sharing = (UIAlertController *)unrelated.presentedViewController;
  XCTAssertTrue([sharing isKindOfClass:UIAlertController.class]);
  XCTAssertTrue([sharing.message containsString:@"delivery:"]);
  [MWMRouter stopRouting];
  [self waitForAlertTransition:^BOOL { return unrelated.presentedViewController == nil; }];
  XCTAssertEqual(map.presentedViewController, unrelated);
}

- (void)testRoutingAlertRequestedDuringDismissalIsPresentedNext
{
  MapViewController * map = MapViewController.sharedController;
  MWMAlertViewController * alerts = MWMAlertViewController.activeAlertController;
  UIAlertController * first = [UIAlertController alertControllerWithTitle:@"First"
                                                                  message:nil
                                                           preferredStyle:UIAlertControllerStyleAlert];
  UIAlertController * second = [UIAlertController alertControllerWithTitle:@"Second"
                                                                   message:nil
                                                            preferredStyle:UIAlertControllerStyleAlert];
  [alerts presentRoutingAlert:first];
  [self waitForAlertTransition:^BOOL { return map.presentedViewController == first && !first.isBeingPresented; }];

  [first dismissViewControllerAnimated:YES completion:nil];
  XCTAssertTrue(first.isBeingDismissed);
  [alerts presentRoutingAlert:second];
  [self waitForAlertTransition:^BOOL { return map.presentedViewController == second && !second.isBeingPresented; }];
  [alerts retireRoutingAlerts];
  [self waitForAlertTransition:^BOOL { return map.presentedViewController == nil; }];
}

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

- (void)testNavigationConfirmationBelongsToTheOriginalLink
{
  // Hold the confirmation while the phone receives another link.
  __block void (^accept)(void) = nil;
  Method const alert =
      class_getInstanceMethod(MWMAlertViewController.class, @selector(presentRoutingDisclaimerAlertWithOkBlock:));
  IMP const capture = imp_implementationWithBlock(^(id, void (^action)(void)) { accept = [action copy]; });
  IMP const original = method_setImplementation(alert, capture);
  bool approved = false;
  bool const hadSetting = settings::Get("IsDisclaimerApproved", approved);
  settings::Set("IsDisclaimerApproved", false);
  SCOPE_GUARD(restore, [&]
  {
    method_setImplementation(alert, original);
    imp_removeBlock(capture);
    if (hadSetting)
      settings::Set("IsDisclaimerApproved", approved);
    else
      settings::Delete("IsDisclaimerApproved");
  });

  auto & framework = GetFramework();
  [MWMRouter setType:MWMRouterTypeVehicle];
  framework.GetRoutingManager().RoutingSession().SetRouter(std::make_unique<routing::RulerRouter>(), nullptr);
  framework.GetBookmarkManager().MyPositionMark().SetUserPosition({1, 1}, true);
  auto const openLink = [&](std::string const & url)
  {
    XCTAssertTrue(framework.ParseAndSetApiURL(url) == url_scheme::ParsedMapApi::UrlType::Route);
    [self expectResult:routing::RouterResultCode::NoError action:^{ [MWMRouter buildApiRoute]; }];
  };
  // Editing before the worker returns must turn navigation into an ordinary preview.
  bool const parsed =
      framework.ParseAndSetApiURL("om://v2/nav?destination=2,2") == url_scheme::ParsedMapApi::UrlType::Route;
  XCTAssertTrue(parsed);
  [self expectResult:routing::RouterResultCode::NoError
              action:^{
                [MWMRouter buildApiRoute];
                MWMRoutePoint * stop = [[MWMRoutePoint alloc] initWithCGPoint:CGPointMake(1.5, 1.5)
                                                                        title:@"Stop"
                                                                     subtitle:nil
                                                                         type:MWMRoutePointTypeIntermediate
                                                            intermediateIndex:0];
                [MWMRouter addPointAndRebuild:stop];
              }];
  XCTAssertEqual([MWMRouter pointsCount], 3);
  XCTAssertNil(accept);

  openLink("om://v2/nav?destination=2,2");
  XCTAssertNotNil(accept);
  openLink("om://v2/dir?origin=3,3&destination=4,4");
  if (accept)
    accept();
  bool accepted = false;
  XCTAssertTrue(settings::Get("IsDisclaimerApproved", accepted));
  XCTAssertFalse(accepted);
  // Starting a fixed-origin plan saves it before asking to replace the start.
  XCTAssertFalse([MWMRouter hasSavedRoute]);
  XCTAssertFalse([MWMRouter isOnRoute]);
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
  manager.ReplaceRoutePoint(start.m_id, std::move(start));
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
  manager.ReplaceRoutePoint(start.m_id, std::move(start));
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
