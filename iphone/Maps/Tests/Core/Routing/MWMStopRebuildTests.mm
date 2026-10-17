#import <XCTest/XCTest.h>

#import "MWMFrameworkListener.h"
#import "MWMFrameworkObservers.h"
#import "MWMLocationManager.h"
#import "MWMMapViewControlsManager.h"
#import "MWMNavigationDashboardManager.h"
#import "MWMRouter.h"
#import "MWMRoutingManager.h"
#import "MapViewController.h"
#import "RoutePreviewView.h"

#import <objc/runtime.h>

#include <CoreApi/Framework.h>

#include "routing/ruler_router.hpp"

#include "platform/settings.hpp"

#include <memory>
#include <utility>

@protocol BookmarksCoordinatorTesting
- (void)hideWithCategoryId:(MWMMarkGroupID)categoryId;
- (void)open;
- (void)close;
@end

@interface MWMStopRebuildTests : XCTestCase <MWMFrameworkRouteBuilderObserver>
{
  MWMRouterType m_previousRouter;
  m2::PointD m_previousPosition;
  bool m_hadPosition;
  routing::RouterResultCode m_expectedResult;
}
@property(nonatomic) XCTestExpectation * routeResult;
@end

@implementation MWMStopRebuildTests

- (void)setUp
{
  [super setUp];
  [MapViewController.sharedController loadViewIfNeeded];
  m_previousRouter = MWMRouter.type;
  [MWMRouter stopRouting];
  [MWMRouter subscribeToEvents];
  [MWMFrameworkListener addObserver:self];

  // The test host has no renderer. Keep route saving and the core follow transition real.
  Method const startRoute = class_getInstanceMethod(MWMRoutingManager.class, @selector(startRoute));
  IMP const replacement = imp_implementationWithBlock(^(MWMRoutingManager *) {
    auto & manager = GetFramework().GetRoutingManager();
    manager.SaveRoutePoints();
    XCTAssertTrue(manager.RoutingSession().EnableFollowMode());
  });
  IMP const original = method_setImplementation(startRoute, replacement);
  [self addTeardownBlock:^{
    method_setImplementation(startRoute, original);
    imp_removeBlock(replacement);
  }];

  auto & framework = GetFramework();
  auto & position = framework.GetBookmarkManager().MyPositionMark();
  m_previousPosition = position.GetPivot();
  m_hadPosition = position.HasPosition();
  position.SetUserPosition({1, 1}, true);

  [MWMRouter setType:MWMRouterTypeVehicle];
  auto & manager = framework.GetRoutingManager();
  // Use the real route worker and a deterministic geometry without downloaded road maps.
  manager.RoutingSession().SetRouter(std::make_unique<routing::RulerRouter>(), nullptr);
  RouteMarkData start;
  start.m_pointType = RouteMarkType::Start;
  start.m_isMyPosition = true;
  start.m_position = {1, 1};
  manager.AddRoutePoint(std::move(start), false);
  RouteMarkData finish;
  finish.m_pointType = RouteMarkType::Finish;
  finish.m_position = {2, 2};
  manager.AddRoutePoint(std::move(finish), false);
  [self waitForRouteReadyAfter:^{ [MWMRouter rebuildWithBestRouter:NO]; }];
}

- (void)tearDown
{
  [MWMFrameworkListener removeObserver:self];
  [MWMRouter stopRouting];
  // Restore the regular router even if its profile did not change during the test.
  [MWMRouter setType:MWMRouterTypeRuler];
  [MWMRouter setType:m_previousRouter];
  GetFramework().GetBookmarkManager().MyPositionMark().SetUserPosition(m_previousPosition, m_hadPosition);
  [super tearDown];
}

- (void)processRouteBuilderEvent:(routing::RouterResultCode)code countries:(storage::CountriesSet const &)countries
{
  XCTAssertTrue(code == m_expectedResult, @"%s", routing::ToString(code).c_str());
  [self.routeResult fulfill];
}

- (void)waitForRouteResult:(routing::RouterResultCode)expected after:(void (^)(void))action
{
  m_expectedResult = expected;
  self.routeResult = [self expectationWithDescription:@"Route build result"];
  action();
  [self waitForExpectations:@[self.routeResult] timeout:5];
  self.routeResult = nil;
}

- (void)waitForRouteReadyAfter:(void (^)(void))action
{
  [self waitForRouteResult:routing::RouterResultCode::NoError after:action];
}

- (void)startNavigation
{
  [MWMRoutingManager.routingManager startRoute];
  [MWMRouter showNavigationMapControls];
}

- (void)addStopAt:(CGPoint)point title:(NSString *)title
{
  MWMRoutePoint * stop = [[MWMRoutePoint alloc] initWithCGPoint:point
                                                          title:title
                                                       subtitle:nil
                                                           type:MWMRoutePointTypeIntermediate
                                              intermediateIndex:0];
  [MWMRouter addPointAndRebuild:stop];
}

- (void)checkRouteActionsEnabled:(BOOL)enabled
{
  UIViewController * dashboard;
  for (UIViewController * child in MapViewController.sharedController.childViewControllers)
    if ([NSStringFromClass(child.class) hasSuffix:@"NavigationDashboardViewController"])
      dashboard = child;
  XCTAssertNotNil(dashboard);

  NSMutableSet<NSString *> * found = [NSMutableSet set];
  NSMutableArray<UIView *> * views = [NSMutableArray arrayWithObject:dashboard.view];
  while (views.count > 0)
  {
    UIView * view = views.lastObject;
    [views removeLastObject];
    [views addObjectsFromArray:view.subviews];
    if (![view isKindOfClass:UIButton.class])
      continue;
    UIButton * button = (UIButton *)view;
    for (NSString * action in [button actionsForTarget:dashboard forControlEvent:UIControlEventTouchUpInside])
    {
      if (![@[@"didTapStartRouteButton", @"didTapSaveRouteAsTrackButton"] containsObject:action])
        continue;
      [found addObject:action];
      XCTAssertEqual(button.isEnabled, enabled, @"%@", action);
    }
  }
  XCTAssertEqual(found.count, 2U);
}

- (void)testAddingStopsResumesNavigationAndSavesTheUpdatedItinerary
{
  [self startNavigation];

  [self waitForRouteReadyAfter:^{
    [self addStopAt:CGPointMake(1.25, 1.25) title:@"First stop"];
    XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateNavigation);
    [self addStopAt:CGPointMake(1.75, 1.75) title:@"Second stop"];
    XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateNavigation);
  }];
  XCTAssertTrue(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateNavigation);

  auto & manager = GetFramework().GetRoutingManager();
  manager.DeleteSavedRoutePoints();
  [MWMRouter saveRouteIfNeeded];
  manager.CloseRouting(true);
  XCTAssertTrue(manager.LoadRoutePoints());
  NSArray<MWMRoutePoint *> * points = MWMRouter.points;
  XCTAssertEqual(points.count, 4);
  XCTAssertTrue([[points valueForKey:@"title"] containsObject:@"First stop"]);
  XCTAssertTrue([[points valueForKey:@"title"] containsObject:@"Second stop"]);
}

- (void)testRemovingAStopKeepsNavigation
{
  [self waitForRouteReadyAfter:^{ [self addStopAt:CGPointMake(1.5, 1.5) title:@"Stop"]; }];
  [self startNavigation];
  [self waitForRouteReadyAfter:^{
    [MWMRouter removePointAndRebuild:MWMRouter.points[1]];
    XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateNavigation);
  }];
  XCTAssertTrue(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMRouter.pointsCount, 2);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateNavigation);
}

- (void)testAddingAStopToAPreviewLeavesItReadyToStart
{
  [self waitForRouteReadyAfter:^{ [self addStopAt:CGPointMake(1.5, 1.5) title:@"Preview stop"]; }];
  XCTAssertFalse(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateReady);
}

- (void)testAddingAStopClosesTheHiddenBookmarksList
{
  [self startNavigation];
  MapViewController * map = MapViewController.sharedController;
  id<BookmarksCoordinatorTesting> bookmarks = (id)map.bookmarksCoordinator;
  // Selecting a bookmark hides the category and its list while the place page is open.
  [map.navigationController setViewControllers:@[map, [MWMViewController new], [MWMViewController new]] animated:NO];
  [bookmarks hideWithCategoryId:1];
  XCTAssertEqual(map.navigationController.topViewController, map);

  [self waitForRouteReadyAfter:^{ [self addStopAt:CGPointMake(1.5, 1.5) title:@"Bookmark"]; }];
  [UIView performWithoutAnimation:^{
    [bookmarks open];
    XCTAssertEqual(map.navigationController.viewControllers.count, 2U,
                   @"Expected only the map and bookmark categories");
    [bookmarks close];
  }];
}

- (void)testStoppingWhileAddingAStopLeavesTheNextRouteInPreview
{
  [self startNavigation];
  MWMRoutePoint * start = MWMRouter.startPoint;
  MWMRoutePoint * finish = MWMRouter.finishPoint;
  [self waitForRouteReadyAfter:^{
    [self addStopAt:CGPointMake(1.5, 1.5) title:@"Old stop"];
    [MWMRouter stopRouting];
    [MWMRouter buildFromPoint:start bestRouter:NO];
    [MWMRouter buildToPoint:finish bestRouter:NO];
  }];
  XCTAssertFalse(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMRouter.pointsCount, 2);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateReady);
}

- (void)testStopSelectionFollowsTheMarkWhenTheFirstFixOptimizesTheRoute
{
  auto & framework = GetFramework();
  auto & position = framework.GetBookmarkManager().MyPositionMark();
  position.SetUserPosition({}, false);
  RouteMarkData start;
  start.m_isMyPosition = true;
  auto const stop = [](double x, char const * name)
  {
    RouteMarkData point;
    point.m_position = {x, 1};
    point.m_title = name;
    return point;
  };
  framework.GetRoutingManager().BuildApiRoute(routing::RouterType::Vehicle,
                                              {start, stop(4, "C"), stop(2, "A"), stop(3, "B"), stop(5, "Finish")},
                                              true, {}, true);
  XCTAssertTrue(MWMRouter.requiresPhoneRoutePresentation);
  auto dashboard = MWMNavigationDashboardManager.sharedManager;
  [dashboard onRoutePlanning];
  auto selected = MWMRouter.points[1];
  XCTAssertEqualObjects(selected.title, @"C");
  [(id<MWMRoutePreviewDelegate>)dashboard
      routePreviewDidSelect:[[MWMRoutePointSelection alloc] initWithPoint:selected type:selected.type shouldAppend:NO]];

  position.SetUserPosition({1, 1}, true);
  [self waitForRouteReadyAfter:^{ GetFramework().GetRoutingManager().SetUserCurrentPosition({1, 1}); }];
  XCTAssertFalse(MWMRouter.requiresPhoneRoutePresentation);
  XCTAssertEqualObjects(MWMRouter.points[1].title, @"A");
  [self waitForRouteReadyAfter:^{
    MWMRoutePoint * replacement = [[MWMRoutePoint alloc] initWithCGPoint:CGPointMake(4.5, 1)
                                                                   title:@"New"
                                                                subtitle:nil
                                                                    type:MWMRoutePointTypeIntermediate
                                                       intermediateIndex:0];
    XCTAssertTrue([dashboard selectRoutePoint:replacement]);
  }];
  XCTAssertEqualObjects([MWMRouter.points[1] title], @"A");
  XCTAssertEqualObjects([MWMRouter.points[3] title], @"New");
}

- (void)testPreviewLinkReplacesPendingResumeAfterAddingAStop
{
  [self startNavigation];
  [self waitForRouteReadyAfter:^{
    [self addStopAt:CGPointMake(1.5, 1.5) title:@"Old stop"];
    auto const type = GetFramework().ParseAndSetApiURL("om://v2/dir?destination=3,3");
    XCTAssertTrue(type == url_scheme::ParsedMapApi::UrlType::Route);
    [MWMRouter buildApiRoute];
  }];
  XCTAssertEqual(MWMRouter.pointsCount, 2);
  XCTAssertFalse(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateReady);
}

- (void)testCancelledStopRebuildLeavesTheNextBuildInPreview
{
  [self startNavigation];
  [self waitForRouteResult:routing::RouterResultCode::Cancelled
                     after:^{ [self addStopAt:CGPointMake(1, 1) title:@"Duplicate start"]; }];
  XCTAssertFalse(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStatePrepare);
  MWMMapViewControlsManager * controls = MWMMapViewControlsManager.manager;
  XCTAssertFalse([[controls valueForKey:@"disableStandbyOnRouteFollowing"] boolValue]);
  XCTAssertFalse(controls.trafficButtonHidden);

  [self waitForRouteReadyAfter:^{ [MWMRouter removePointAndRebuild:MWMRouter.points[1]]; }];
  XCTAssertFalse(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateReady);
}

- (void)testMapResetDuringAnEditLeavesTheNextBuildInPreview
{
  [self startNavigation];
  [self waitForRouteResult:routing::RouterResultCode::Cancelled
                     after:^{
                       [self addStopAt:CGPointMake(1.25, 1.25) title:@"First stop"];
                       GetFramework().GetRoutingManager().ResetRoutingSession();
                     }];
  [self waitForRouteReadyAfter:^{ [self addStopAt:CGPointMake(1.75, 1.75) title:@"Second stop"]; }];
  XCTAssertFalse(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateReady);
}

- (void)testMapResetOfAPreviewKeepsTheBookmarksOpen
{
  UINavigationController * navigation = MapViewController.sharedController.navigationController;
  [navigation setViewControllers:@[MapViewController.sharedController, [MWMViewController new]] animated:NO];
  [self waitForRouteResult:routing::RouterResultCode::Cancelled
                     after:^{ GetFramework().GetRoutingManager().ResetRoutingSession(); }];
  XCTAssertEqual(navigation.viewControllers.count, 2U);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStatePrepare);
  [navigation popToRootViewControllerAnimated:NO];
}

- (void)testMapResetKeepsThePlanHiddenByAPlacePage
{
  MWMNavigationDashboardManager * manager = MWMNavigationDashboardManager.sharedManager;
  [manager onSelectPlacePage:YES];
  [self waitForRouteResult:routing::RouterResultCode::Cancelled
                     after:^{ GetFramework().GetRoutingManager().ResetRoutingSession(); }];
  XCTAssertEqual(manager.state, MWMNavigationDashboardStateHidden);

  [manager onSelectPlacePage:NO];
  XCTAssertEqual(manager.state, MWMNavigationDashboardStateReady);
  [self checkRouteActionsEnabled:NO];
}

- (void)testMapResetDisablesTheActionsOfAReadyAndAPendingPreview
{
  [self checkRouteActionsEnabled:YES];
  [self waitForRouteResult:routing::RouterResultCode::Cancelled
                     after:^{ GetFramework().GetRoutingManager().ResetRoutingSession(); }];
  [self checkRouteActionsEnabled:NO];

  [self waitForRouteResult:routing::RouterResultCode::Cancelled
                     after:^{
                       [MWMRouter rebuildWithBestRouter:NO];
                       GetFramework().GetRoutingManager().ResetRoutingSession();
                     }];
  [self checkRouteActionsEnabled:NO];

  [self waitForRouteReadyAfter:^{ [MWMRouter rebuildWithBestRouter:NO]; }];
  [self checkRouteActionsEnabled:YES];
}

- (void)testStartIsIgnoredWhenAMapResetCancelsTheRoute
{
  // Start follows the route from My Position only with a known location.
  Method const lastLocation = class_getClassMethod(MWMLocationManager.class, @selector(lastLocation));
  IMP const replacement =
      imp_implementationWithBlock(^(id) { return [[CLLocation alloc] initWithLatitude:1 longitude:1]; });
  IMP const original = method_setImplementation(lastLocation, replacement);
  [self addTeardownBlock:^{
    method_setImplementation(lastLocation, original);
    imp_removeBlock(replacement);
  }];
  // Start without the disclaimer alert.
  char const * const disclaimerKey = "IsDisclaimerApproved";
  bool wasApproved = false;
  UNUSED_VALUE(settings::Get(disclaimerKey, wasApproved));
  settings::Set(disclaimerKey, true);
  [self waitForRouteResult:routing::RouterResultCode::Cancelled
                     after:^{ GetFramework().GetRoutingManager().ResetRoutingSession(); }];
  [MWMRouter startRouting];
  XCTAssertFalse(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStatePrepare);
  settings::Set(disclaimerKey, wasApproved);
}

- (void)testReversingToAFixedOriginLeavesTheRouteInPreview
{
  [self startNavigation];
  [self waitForRouteReadyAfter:^{ [MWMRouter reverseRoute]; }];
  XCTAssertFalse(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateReady);
}

- (void)testCarPlayHandoffClearsPendingPhoneResume
{
  [self startNavigation];
  [self waitForRouteReadyAfter:^{
    [self addStopAt:CGPointMake(1.5, 1.5) title:@"Stop"];
    // Relinquish and regain the phone's routing presentation before the pending build finishes.
    [MWMRouter unsubscribeFromEvents];
    [MWMRouter hideNavigationMapControls];
    [MWMRouter subscribeToEvents];
  }];
  XCTAssertFalse(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateReady);
}

- (void)testReturningFromCarPlayWithAFollowedRouteRestoresPhoneControls
{
  [self startNavigation];
  [MWMRouter unsubscribeFromEvents];
  [MWMRouter hideNavigationMapControls];
  // Disconnect while CarPlay is still installing the navigation template. It hands back a preview.
  [MWMRouter subscribeToEvents];
  [self waitForRouteReadyAfter:^{ [MWMRouter rebuildWithBestRouter:YES]; }];
  XCTAssertTrue(MWMRouter.isOnRoute);
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateNavigation);
}

@end
