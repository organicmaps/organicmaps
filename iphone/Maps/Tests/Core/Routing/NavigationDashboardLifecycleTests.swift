@testable import Organic_Maps__Debug_
import XCTest

final class NavigationDashboardLifecycleTests: XCTestCase {
  private var mapViewController: MapViewController!
  private var manager: MWMNavigationDashboardManager!

  override func setUpWithError() throws {
    try super.setUpWithError()
    mapViewController = try XCTUnwrap(MapViewController.shared())
    mapViewController.loadViewIfNeeded()
  }

  override func tearDown() {
    mapViewController = nil
    super.tearDown()
  }

  func testStoppingWithoutDashboardDoesNotCreateOne() {
    let manager = MockDashboardManager(parentViewController: mapViewController)

    manager.onRouteStop()

    XCTAssertEqual(manager.dashboardRequests, 0)
  }

  func testReplacementDashboardIgnoresTheRetiringDashboardsCommands() throws {
    manager = MWMNavigationDashboardManager.shared()
    let previousRouterType = MWMRouter.type()
    defer {
      MWMRouter.stopRouting()
      MWMRouter.setType(previousRouterType)
      waitForDashboardsToClose()
      manager.setValue(nil, forKey: "navigationDashboardView")
      manager = nil
    }
    MWMRouter.stopRouting()
    MWMRouter.setType(.ruler)
    waitForDashboardsToClose()
    manager.setValue(nil, forKey: "navigationDashboardView")

    buildRoute(prefix: "Old")
    waitUntilRouteReady()
    let oldDashboard = try activeDashboard()
    let oldInteractor = try XCTUnwrap(oldDashboard.interactor)

    MWMRouter.stopRouting()
    buildRoute(prefix: "Replacement")
    let replacement = try XCTUnwrap(manager.value(forKey: "_navigationDashboardView") as? NavigationDashboard.Interactor)
    XCTAssertFalse(replacement === oldInteractor)
    XCTAssertTrue(dashboards.contains { $0.interactor === replacement })
    oldInteractor.process(.close)

    XCTAssertEqual(MWMRouter.points().map(\.title), ["Replacement start", "Replacement finish"])
    waitUntilRouteReady()
    withExtendedLifetime(oldDashboard) {}
  }

  func testClosingDashboardIgnoresLateElevationSelection() {
    let (dashboard, interactor) = makeElevationDashboard()
    interactor.updateMapPoint(distance: 25)
    interactor.stateClosed()
    XCTAssertEqual(ElevationRouter.resetCount, 1)

    interactor.updateMapPoint(distance: 75)
    interactor.statePrepare()
    interactor.stateClosed()

    XCTAssertEqual(ElevationRouter.selectedDistances, [25])
    XCTAssertEqual(ElevationRouter.resetCount, 1)
    withExtendedLifetime(dashboard) {}
  }

  func testClosingVisibleDashboardClearsViewportInsets() throws {
    let (dashboard, interactor) = makeElevationDashboard()
    defer {
      interactor.stateClosed()
      mapViewController.updateVisibleAreaInsets(for: interactor, insets: .zero, updatingViewport: true)
      withExtendedLifetime(dashboard) {}
    }
    let constraints = try ["visibleAreaBottom", "sideButtonsAreaBottom"].map {
      try XCTUnwrap(mapViewController.value(forKey: $0) as? NSLayoutConstraint)
    }
    interactor.process(.updateVisibleAreaInsets(.zero))
    let original = constraints.map(\.constant)
    let bottom = ((original.max() ?? 0) + mapViewController.view.bounds.height) / 2
    XCTAssertGreaterThan(bottom, original.max() ?? 0)
    let insets = UIEdgeInsets(top: 0, left: 0, bottom: bottom, right: 0)
    interactor.process(.updateVisibleAreaInsets(insets))
    XCTAssertEqual(constraints.map(\.constant), Array(repeating: bottom, count: constraints.count))

    interactor.stateClosed()
    XCTAssertEqual(constraints.map(\.constant), original)
    interactor.process(.updateVisibleAreaInsets(insets))
    XCTAssertEqual(constraints.map(\.constant), original)
  }

  func testIPadRoutePreviewReservesTheSidebarInANarrowMap() throws {
    try checkRoutePreview(widths: [(540, 170), (480, 120), (375, 94), (540, 170)])
  }

  func testIPadRoutePreviewFitsWhenOpenedInSmallWindow() throws {
    try checkRoutePreview(widths: [(375, 94), (320, 80)])
  }

  func testIPadRoutePreviewAtMinimumViewportBoundary() throws {
    try checkRoutePreview(widths: [(494, 124), (493, 124), (494, 124)])
  }

  @available(iOS 17, *)
  func testIPadRoutePreviewSwitchesBetweenSideAndBottomInsets() throws {
    let map = try XCTUnwrap(mapViewController.view)
    try XCTSkipUnless(isiPad && map.usesTabletLayout, "Requires the iPad route preview side panel")
    let window = try XCTUnwrap(map.window)
    let area = try XCTUnwrap(mapViewController.value(forKey: "visibleArea") as? VisibleArea)
    let (dashboard, interactor) = makeElevationDashboard()
    defer {
      interactor.stateClosed()
      withExtendedLifetime(dashboard) {}
    }
    interactor.statePlanning()
    map.layoutIfNeeded()
    let sideInset = dashboard.availableAreaView.frame.maxX
    XCTAssertEqual(area.frame.minX, sideInset, accuracy: 0.5)

    window.traitOverrides.horizontalSizeClass = .compact
    window.layoutIfNeeded()
    XCTAssertEqual(area.frame.width, map.bounds.width, accuracy: 0.5)
    XCTAssertEqual(area.frame.maxY, dashboard.availableAreaView.frame.minY, accuracy: 0.5)
    window.traitOverrides.remove(UITraitHorizontalSizeClass.self)
    window.layoutIfNeeded()
    XCTAssertEqual(area.frame.minX, sideInset, accuracy: 0.5)
    XCTAssertEqual(area.frame.height, map.bounds.height, accuracy: 0.5)
  }

  private func checkRoutePreview(widths: [(window: CGFloat, viewport: CGFloat)]) throws {
    let mapView = try XCTUnwrap(mapViewController.view)
    try XCTSkipUnless(isiPad && mapView.usesTabletLayout, "Requires the iPad route preview side panel")
    let originalFrame = mapView.frame
    mapView.frame.size.width = widths[0].window
    defer {
      mapView.frame = originalFrame
      mapView.layoutIfNeeded()
    }

    let (dashboard, interactor) = makeElevationDashboard()
    defer {
      interactor.stateClosed()
      withExtendedLifetime(dashboard) {}
    }
    interactor.statePlanning()
    let visibleArea = try XCTUnwrap(mapViewController.value(forKey: "visibleArea") as? VisibleArea)
    for (width, expectedWidth) in widths {
      mapView.frame.size.width = width
      mapView.layoutIfNeeded()
      let panel = dashboard.availableAreaView.frame
      XCTAssertEqual(panel.minX, 20, accuracy: 0.5)
      XCTAssertEqual(panel.maxX, width - expectedWidth, accuracy: 0.5, "Window width: \(width)")
      let frame = try XCTUnwrap(visibleArea.usableFrame, "Window width: \(width)")
      XCTAssertEqual(frame.minX, panel.maxX, accuracy: 0.5)
      XCTAssertEqual(frame.width, expectedWidth, accuracy: 0.5)
    }

    interactor.stateClosed()
    mapView.layoutIfNeeded()
    XCTAssertEqual(try XCTUnwrap(visibleArea.usableFrame).width, mapView.bounds.width, accuracy: 0.5)
  }

  private var dashboards: [NavigationDashboardViewController] {
    mapViewController.children.compactMap { $0 as? NavigationDashboardViewController }
  }

  private func activeDashboard() throws -> NavigationDashboardViewController {
    let interactor = try XCTUnwrap(manager.value(forKey: "_navigationDashboardView") as? NavigationDashboard.Interactor)
    return try XCTUnwrap(dashboards.first { $0.interactor === interactor })
  }

  private func buildRoute(prefix: String) {
    MWMRouter.addPoint(MWMRoutePoint(cgPoint: CGPoint(x: 10, y: 10), title: "\(prefix) start",
                                     subtitle: nil, type: .start, intermediateIndex: 0))
    MWMRouter.addPoint(MWMRoutePoint(cgPoint: CGPoint(x: 11, y: 11), title: "\(prefix) finish",
                                     subtitle: nil, type: .finish, intermediateIndex: 0))
    MWMRouter.rebuild(withBestRouter: false)
  }

  private func waitUntilRouteReady() {
    let ready = XCTNSPredicateExpectation(predicate: NSPredicate { [manager] _, _ in
      manager?.state == .ready
    }, object: nil)
    wait(for: [ready], timeout: 5)
    XCTAssertTrue(MWMRouter.isRoutingActive())
  }

  private func waitForDashboardsToClose() {
    let closed = XCTNSPredicateExpectation(predicate: NSPredicate { [weak self] _, _ in
      self?.dashboards.isEmpty == true
    }, object: nil)
    wait(for: [closed], timeout: 5)
  }

  private func makeElevationDashboard() -> (NavigationDashboardViewController, NavigationDashboard.Interactor) {
    ElevationRouter.selectedDistances = []
    ElevationRouter.resetCount = 0
    let dashboard = NavigationDashboardViewController()
    let interactor = NavigationDashboard.Interactor(presenter: NavigationDashboard.Presenter(view: dashboard),
                                                    router: ElevationRouter.self)
    dashboard.interactor = interactor
    dashboard.add(to: mapViewController)
    return (dashboard, interactor)
  }
}

final class VisibleAreaTests: XCTestCase {
  func testMinimumViewportSizeUsesTheMapContainer() {
    let container = UIView(frame: CGRect(x: 0, y: 0, width: 540, height: 600))
    let area = VisibleArea(frame: CGRect(x: 370, y: 0, width: 170, height: 300))
    container.addSubview(area)
    XCTAssertEqual(area.usableFrame, area.frame)

    area.frame.size.width = 134
    XCTAssertNil(area.usableFrame)

    area.frame.size = CGSize(width: 170, height: 149)
    XCTAssertNil(area.usableFrame)
  }
}

private final class MockDashboardManager: MWMNavigationDashboardManager {
  var dashboardRequests = 0

  @objc(navigationDashboardView)
  func dashboardView() -> AnyObject? {
    dashboardRequests += 1
    return nil
  }
}

private final class ElevationRouter: MWMRouter {
  static var selectedDistances: [Double] = []
  static var resetCount = 0

  override class func setRouteElevationActivePointDistance(_ distance: Double, keepInView _: Bool) {
    selectedDistances.append(distance)
  }

  override class func resetRouteElevationActivePoint() {
    resetCount += 1
  }

  override class func routeElevationProfileData() -> RouteElevationPreviewData? {
    RouteElevationPreviewData(trackInfo: TrackInfo.empty(), elevationInfo: nil)
  }
}
