#import <XCTest/XCTest.h>

#import "MWMFrameworkListener.h"
#import "MWMFrameworkObservers.h"
#import "MWMLocationManager.h"
#import "MWMMapViewControlsManager.h"
#import "MWMNavigationDashboardManager+Entity.h"
#import "MWMNavigationDashboardManager.h"
#import "MWMNavigationInfoView.h"
#import "MWMRouter.h"
#import "MWMRoutingManager.h"
#import "MWMSearch.h"
#import "MapViewController.h"

#import <objc/runtime.h>

#include <CoreApi/Framework.h>

#include "map/search_api.hpp"
#include "map/search_mark.hpp"

#include "routing/following_info.hpp"
#include "routing/ruler_router.hpp"

#include "search/result.hpp"

#include "platform/settings.hpp"

#include <memory>
#include <utility>

@protocol BookmarksCoordinatorTesting
- (void)hideWithCategoryId:(MWMMarkGroupID)categoryId;
- (void)open;
- (void)close;
@end

@protocol NavigationSearchSheetTesting
@property(nonatomic, readonly) UIViewController * viewController;
- (void)startSearchingWithIsRouting:(BOOL)isRouting;
- (void)setMapIsDragging;
- (void)close;
@end

@interface MWMSearch (Tests)
+ (MWMSearch *)manager;
- (void)publishEverywhereResults:(search::Results)results;
@end

namespace
{
UIView * FindView(UIView * root, BOOL (^matches)(UIView *))
{
  if (matches(root))
    return root;
  for (UIView * subview in root.subviews.reverseObjectEnumerator)
    if (auto * match = FindView(subview, matches))
      return match;
  return nil;
}

MWMNavigationInfoView * FindNavigationInfoView(UIView * view)
{
  return (MWMNavigationInfoView *)FindView(view, ^BOOL(UIView * candidate) {
    return [candidate isKindOfClass:MWMNavigationInfoView.class] &&
           ((MWMNavigationInfoView *)candidate).state == MWMNavigationInfoViewStateNavigation;
  });
}
}  // namespace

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
  // UIKit can ignore a stack replacement during another transition.
  NSPredicate * idle = [NSPredicate predicateWithBlock:^BOOL(UINavigationController * controller, NSDictionary *) {
    return controller.transitionCoordinator == nil;
  }];
  XCTestExpectation * transitionFinished = [self expectationForPredicate:idle
                                                     evaluatedWithObject:navigation
                                                                 handler:nil];
  [self waitForExpectations:@[transitionFinished] timeout:5];
  [navigation setViewControllers:@[MapViewController.sharedController, [MWMViewController new]] animated:NO];
  XCTAssertEqual(navigation.viewControllers.count, 2U);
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

- (id<NavigationSearchSheetTesting>)prepareNavigationSearch
{
  self.continueAfterFailure = NO;
  id<NavigationSearchSheetTesting> sheet = (id)MapViewController.sharedController.searchManager;
  SearchMode const previousMode = MWMSearch.searchMode;
  auto const previousViewport = GetFramework().GetCurrentViewport();
  [MWMSearch clear];
  [self addTeardownBlock:^{
    [sheet close];
    [MWMSearch clear];
    [MWMSearch setSearchMode:previousMode];
    GetFramework().GetSearchAPI().OnViewportChanged(previousViewport);
  }];
  return sheet;
}

- (void)updateVehicleFollowingInfo
{
  routing::FollowingInfo followingInfo;
  followingInfo.m_distToTarget = platform::Distance::CreateFormatted(1000);
  [MWMNavigationDashboardManager.sharedManager updateFollowingInfo:followingInfo
                                                       routePoints:MWMRouter.points
                                                              type:MWMRouterTypeVehicle];
}

- (void)testCategorySearchSurvivesNavigationUpdatesAfterClosingOrdinarySearch
{
  id<NavigationSearchSheetTesting> sheet = [self prepareNavigationSearch];
  [sheet startSearchingWithIsRouting:NO];
  [sheet close];
  [self startNavigation];
  auto * info = FindNavigationInfoView(MapViewController.sharedController.view);
  XCTAssertNotNil(info);

  auto & framework = GetFramework();
  auto & search = framework.GetSearchAPI();
  auto & bookmarks = framework.GetBookmarkManager();
  auto const markCount = [&] { return bookmarks.GetUserMarkIds(UserMark::Type::SEARCH).size(); };
  search.OnViewportChanged({0, 0, 2, 2});

  UIButton * mainButton = [info valueForKey:@"searchMainButton"];
  [mainButton sendActionsForControlEvents:UIControlEventTouchUpInside];
  for (NSString * outlet in @[@"searchParkingButton", @"searchGasButton"])
  {
    XCTAssertEqual(info.searchState, NavigationSearchStateMaximized, @"%@", outlet);
    UIButton * category = [info valueForKey:outlet];
    [category sendActionsForControlEvents:UIControlEventTouchUpInside];
    auto const selected = [outlet isEqualToString:@"searchParkingButton"] ? NavigationSearchStateMinimizedParking
                                                                          : NavigationSearchStateMinimizedGas;
    XCTAssertEqual(info.searchState, selected);
    XCTAssertEqual(MWMSearch.searchMode, SearchModeViewport);
    XCTAssertTrue(search.IsViewportSearchActive());
    NSString * query = MWMSearch.query;
    XCTAssertGreaterThan(query.length, 0U);
    // Seed a viewport result without relying on downloaded maps or asynchronous search results.
    {
      auto session = bookmarks.GetEditSession();
      session.CreateUserMark<SearchMarkPoint>({1, 1});
    }

    [self updateVehicleFollowingInfo];
    XCTAssertEqual(info.searchState, selected, @"%@ after new following info", outlet);

    search.OnViewportChanged({0.5, 0.5, 2.5, 2.5});
    [MWMNavigationDashboardManager updateNavigationInfoAvailableArea:CGRectOffset(info.availableArea, 0, 1)];
    XCTAssertEqual(info.searchState, selected, @"%@ after viewport and layout updates", outlet);
    XCTAssertEqualObjects(MWMSearch.query, query);
    XCTAssertTrue(search.IsViewportSearchActive());
    XCTAssertEqual(markCount(), 1U);

    [mainButton sendActionsForControlEvents:UIControlEventTouchUpInside];
    XCTAssertEqual(info.searchState, NavigationSearchStateMinimizedNormal, @"%@", outlet);
    XCTAssertEqual(MWMSearch.query.length, 0U);
    XCTAssertFalse(search.IsViewportSearchActive());
    XCTAssertEqual(markCount(), 0U);

    [mainButton sendActionsForControlEvents:UIControlEventTouchUpInside];
    XCTAssertEqual(info.searchState, NavigationSearchStateMaximized);
    // Start the next category from the same viewport.
    search.OnViewportChanged({0, 0, 2, 2});
  }

  [MWMNavigationDashboardManager updateNavigationInfoAvailableArea:CGRectOffset(info.availableArea, 0, 1)];
  XCTAssertEqual(info.searchState, NavigationSearchStateMaximized, @"After updating the expanded menu layout");

  UIButton * parkingButton = [info valueForKey:@"searchParkingButton"];
  [parkingButton sendActionsForControlEvents:UIControlEventTouchUpInside];
  [sheet startSearchingWithIsRouting:YES];
  XCTAssertEqual(info.searchState, NavigationSearchStateMinimizedNormal, @"When ordinary search opens");
  [sheet close];
  XCTAssertEqual(MWMSearch.query.length, 0U);
  XCTAssertFalse(search.IsViewportSearchActive());

  [mainButton sendActionsForControlEvents:UIControlEventTouchUpInside];
  [parkingButton sendActionsForControlEvents:UIControlEventTouchUpInside];
  XCTAssertTrue(search.IsViewportSearchActive());
  [(id<RouteNavigationControlsDelegate>)MWMNavigationDashboardManager.sharedManager stopRoutingButtonDidTap];
  XCTAssertEqual(MWMNavigationDashboardManager.sharedManager.state, MWMNavigationDashboardStateClosed);
  XCTAssertEqual(MWMSearch.query.length, 0U);
  XCTAssertFalse(search.IsViewportSearchActive());
}

- (void)testSelectingNavigationCategoryReplacesAnOpenSearchSheet
{
  id<NavigationSearchSheetTesting> sheet = [self prepareNavigationSearch];
  GetFramework().GetSearchAPI().OnViewportChanged({0, 0, 2, 2});
  [self startNavigation];
  auto * info = FindNavigationInfoView(MapViewController.sharedController.view);
  XCTAssertNotNil(info);
  UIButton * mainButton = [info valueForKey:@"searchMainButton"];
  UIButton * parkingButton = [info valueForKey:@"searchParkingButton"];
  [mainButton sendActionsForControlEvents:UIControlEventTouchUpInside];
  [mainButton sendActionsForControlEvents:UIControlEventTouchUpInside];

  UIViewController * oldSheet = sheet.viewController;
  XCTAssertNotNil(oldSheet);
  UISearchBar * searchBar = (UISearchBar *)FindView(
      oldSheet.view, ^BOOL(UIView * candidate) { return [candidate isKindOfClass:UISearchBar.class]; });
  XCTAssertNotNil(searchBar);
  searchBar.text = @"bakery";
  [searchBar.delegate searchBar:searchBar textDidChange:searchBar.text];
  [sheet setMapIsDragging];
  XCTAssertEqualObjects(MWMSearch.query, @"bakery");

  // Populate the results sheet without depending on downloaded maps or worker timing.
  search::Result pin({1, 1}, "Bakery");
  pin.SetType(search::Result::Type::Postcode);
  search::Results results;
  results.AddResultNoChecks(std::move(pin));
  [[MWMSearch manager] publishEverywhereResults:std::move(results)];
  UITableView * table = (UITableView *)FindView(oldSheet.view, ^BOOL(UIView * candidate) {
    return [candidate isKindOfClass:UITableView.class] && ((UITableView *)candidate).dataSource == (id)oldSheet;
  });
  XCTAssertNotNil(table);
  XCTAssertEqual([table numberOfRowsInSection:0], 1);
  XCTAssertEqual(MWMSearch.resultsCount, 1U);

  [mainButton sendActionsForControlEvents:UIControlEventTouchUpInside];
  [parkingButton sendActionsForControlEvents:UIControlEventTouchUpInside];
  XCTAssertNil(sheet.viewController);
  XCTAssertEqual(info.searchState, NavigationSearchStateMinimizedParking);
  XCTAssertTrue(GetFramework().GetSearchAPI().IsViewportSearchActive());
  XCTAssertEqual(MWMSearch.resultsCount, 0U);
  XCTAssertNotEqualObjects(MWMSearch.query, @"bakery");

  NSPredicate * detached = [NSPredicate predicateWithBlock:^BOOL(UIViewController * controller, NSDictionary *) {
    return controller.parentViewController == nil;
  }];
  XCTestExpectation * sheetClosed = [self expectationForPredicate:detached evaluatedWithObject:oldSheet handler:nil];
  [self waitForExpectations:@[sheetClosed] timeout:5];

  [self updateVehicleFollowingInfo];
  XCTAssertEqual(info.searchState, NavigationSearchStateMinimizedParking);
  [mainButton sendActionsForControlEvents:UIControlEventTouchUpInside];
  XCTAssertEqual(info.searchState, NavigationSearchStateMinimizedNormal);
  XCTAssertEqual(MWMSearch.query.length, 0U);
  [mainButton sendActionsForControlEvents:UIControlEventTouchUpInside];
  [mainButton sendActionsForControlEvents:UIControlEventTouchUpInside];
  UIViewController * newSheet = sheet.viewController;
  XCTAssertNotNil(newSheet);
  XCTAssertNotEqual(newSheet, oldSheet);
  UISearchBar * freshSearchBar = (UISearchBar *)FindView(
      newSheet.view, ^BOOL(UIView * candidate) { return [candidate isKindOfClass:UISearchBar.class]; });
  XCTAssertNotNil(freshSearchBar);
  XCTAssertEqual(freshSearchBar.text.length, 0U);
}

@end
