@testable import Organic_Maps__Debug_
import XCTest

final class SearchOnMapHeaderViewTests: XCTestCase {
  private var header: SearchOnMapHeaderView!
  private var searchBar: UISearchBar!
  private var actions: UIStackView!

  override func setUpWithError() throws {
    try super.setUpWithError()
    header = SearchOnMapHeaderView(frame: CGRect(x: 0, y: 0, width: 400, height: 60))
    searchBar = try XCTUnwrap(header.subviews.compactMap { $0 as? UISearchBar }.first)
    actions = try XCTUnwrap(header.subviews.compactMap { $0 as? UIStackView }.first)
  }

  override func tearDown() {
    header = nil
    searchBar = nil
    actions = nil
    super.tearDown()
  }

  func test_GivenRoutePointActions_WhenTypingAndClearing_ThenVisibilityFollowsActualText() {
    header.setRoutePointActions(.init(title: "Choose destination", canSelectCurrentLocation: true))
    assertActionsHidden(false)

    searchBar.text = "cafe"
    searchBar.searchTextField.sendActions(for: .editingChanged)
    assertActionsHidden(true)

    searchBar.text = ""
    searchBar.searchTextField.sendActions(for: .editingChanged)
    assertActionsHidden(false)
  }

  func test_GivenProgrammaticQuery_WhenLocationAvailabilityChanges_ThenActionsStayHiddenUntilCleared() {
    header.setRoutePointActions(.init(title: "Choose destination", canSelectCurrentLocation: true))
    header.setSearchText("cafe")
    assertActionsHidden(true)

    header.setRoutePointActions(.init(title: "Choose destination", canSelectCurrentLocation: false))
    assertActionsHidden(true)
    XCTAssertEqual(header.searchQuery.text, "cafe")

    header.setSearchText("")
    assertActionsHidden(false)
    XCTAssertTrue(actions.arrangedSubviews[0].isHidden)
    XCTAssertFalse(actions.arrangedSubviews[1].isHidden)
  }

  func test_GivenGrabber_WhenHitTestingItsCenter_ThenFindsTheTapTarget() throws {
    header.showsGrabber = true
    // The sheet sizes the header to fit its content.
    header.frame.size = header.systemLayoutSizeFitting(CGSize(width: 400, height: 0),
                                                       withHorizontalFittingPriority: .required,
                                                       verticalFittingPriority: .fittingSizeLevel)
    header.layoutIfNeeded()
    // The grabber is 5 pt high and 5 pt below the top. The search bar starts right below it.
    let hit = try XCTUnwrap(header.hitTest(CGPoint(x: header.bounds.midX, y: 7.5), with: nil))
    XCTAssertTrue(hit.gestureRecognizers?.contains { $0 is UITapGestureRecognizer } ?? false)
  }

  func test_GivenOrdinarySearch_WhenQueryIsCleared_ThenRoutePointActionsStayHidden() {
    header.setRoutePointActions(nil)
    header.setSearchText("cafe")
    header.setSearchText("")

    assertActionsHidden(true)
  }

  private func assertActionsHidden(_ hidden: Bool, file: StaticString = #filePath, line: UInt = #line) {
    let settled = XCTNSPredicateExpectation(predicate: NSPredicate { [actions] _, _ in
      actions?.isHidden == hidden && actions?.alpha == (hidden ? 0 : 1)
    }, object: nil)
    XCTAssertEqual(XCTWaiter.wait(for: [settled], timeout: 2), .completed, file: file, line: line)
  }
}

final class SearchOnMapManagerTests: XCTestCase {
  private enum RotationError: Error {
    case timedOut(UIInterfaceOrientationMask)
  }

  func testReopeningNavigationSearchDismissesPlacePageInNarrowWindow() throws {
    try checkReopeningNavigationSearch(width: 600, keepsPlacePage: false)
  }

  func testReopeningNavigationSearchKeepsPlacePageInWideWindow() throws {
    try checkReopeningNavigationSearch(width: 1000, keepsPlacePage: true)
  }

  private func checkReopeningNavigationSearch(width: CGFloat, keepsPlacePage: Bool) throws {
    let map = try XCTUnwrap(MapViewController.shared())
    let view = try XCTUnwrap(map.view)
    try XCTSkipUnless(isiPad && view.usesTabletLayout, "Requires iPad side panels")
    let originalFrame = view.frame
    let manager = map.searchManager
    let previousMode = Search.searchMode()
    defer {
      manager.close()
      FrameworkHelper.deactivateMapSelection()
      view.frame = originalFrame
      view.layoutIfNeeded()
      Search.setSearchMode(previousMode)
    }

    // Start with both panels visible so navigation hides Search independently of Place Page.
    view.frame.size.width = 1000
    view.layoutIfNeeded()
    manager.startSearching(isRouting: true)
    let search = try XCTUnwrap(manager.viewController)
    let url = try XCTUnwrap(URL(string: "om://map?ll=42.5063,1.5218&n=Viewport%20test"))
    XCTAssertEqual(DeepLinkParser.parseAndSetApiURL(url), .map)
    DeepLinkParser.executeMapApiRequest()
    let page = try XCTUnwrap(map.children.compactMap { $0 as? PlacePageViewController }.first)
    let panel = try XCTUnwrap(page.view.superview)
    XCTAssertGreaterThan(search.availableAreaView.frame.maxX, 0)
    manager.hide()
    view.frame.size.width = width
    view.layoutIfNeeded()
    XCTAssertLessThanOrEqual(search.availableAreaView.frame.maxX, 0)

    manager.startSearching(isRouting: true)

    let reopened = XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in
      if view.bounds.width != width {
        view.frame.size.width = width
        view.layoutIfNeeded()
        return false
      }
      let searchFrame = search.availableAreaView.convert(search.availableAreaView.bounds, to: view)
      guard searchFrame.minX == 0, searchFrame.width > 0 else { return false }
      if keepsPlacePage {
        return page.parent === map && !panel.isHidden && !panel.frame.intersects(searchFrame)
      }
      return page.parent == nil && panel.isHidden
    }, object: nil)
    XCTAssertEqual(XCTWaiter.wait(for: [reopened], timeout: 4), .completed)
    manager.close()
    waitUntilDetached(search)
  }

  func testIPadViewportReservesPlacePageWhileSearchFitsAndAfterItHides() throws {
    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    let mapView = try XCTUnwrap(map.view)
    try XCTSkipUnless(isiPad && mapView.usesTabletLayout, "Requires iPad side panels")
    let area = try XCTUnwrap(map.value(forKey: "visibleArea") as? VisibleArea)
    let originalFrame = mapView.frame
    let originalDirection = mapView.semanticContentAttribute
    let manager = map.searchManager
    let observer = PlacePageSearchObserver()
    manager.addObserver(observer)
    defer {
      manager.close()
      manager.removeObserver(observer)
      FrameworkHelper.deactivateMapSelection()
      mapView.semanticContentAttribute = originalDirection
      mapView.frame = originalFrame
      mapView.layoutIfNeeded()
    }

    func resize(_ width: CGFloat) {
      mapView.frame.size.width = width
      mapView.setNeedsLayout()
      mapView.layoutIfNeeded()
    }

    func atWidth(_ width: CGFloat) -> Bool {
      // Keyboard and trait transitions can restore the scene's real width during this simulated resize.
      guard mapView.bounds.width == width else {
        resize(width)
        return false
      }
      return true
    }

    let url = try XCTUnwrap(URL(string: "om://map?ll=42.5063,1.5218&n=Viewport%20test"))
    for direction in [UISemanticContentAttribute.forceLeftToRight, .forceRightToLeft] {
      mapView.semanticContentAttribute = direction
      resize(1000)
      manager.startSearching(isRouting: false)
      let search = try XCTUnwrap(manager.viewController)
      XCTAssertEqual(DeepLinkParser.parseAndSetApiURL(url), .map)
      DeepLinkParser.executeMapApiRequest()
      let page = try XCTUnwrap(map.children.compactMap { $0 as? PlacePageViewController }.first)
      let panel = try XCTUnwrap(page.view.superview)

      let sizes: [(CGFloat, Bool)] = [(1000, true), (960, true), (959, false), (951, false), (600, false), (375, false), (1000, true)]
      for (index, size) in sizes.enumerated() {
        let (width, searchVisible) = size
        resize(width)
        let laidOut = XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in
          guard atWidth(width), observer.state == (searchVisible ? .searching : .hidden),
                let frame = area.usableFrame else { return false }
          if direction == .forceRightToLeft {
            let searchRight = searchVisible ? search.availableAreaView.frame.maxX : 0
            return abs(frame.maxX - panel.frame.minX) < 1 && abs(frame.minX - searchRight) < 1
          }
          let searchRight = searchVisible ? search.availableAreaView.frame.maxX : 0
          return panel.frame.minX >= searchRight + 19.5 && abs(frame.minX - panel.frame.maxX) < 1 && abs(frame.maxX - width) < 1
        }, object: nil)
        let result = XCTWaiter.wait(for: [laidOut], timeout: 4)
        XCTAssertEqual(result, .completed, "Resize \(index) at \(width) pt in \(direction), map \(mapView.bounds), viewport \(area.frame), Place Page \(panel.frame), Search \(search.availableAreaView.frame), state \(String(describing: observer.state?.rawValue))")
      }

      // Resizing the map view alone leaves the window's size class unchanged.
      if #available(iOS 17, *) {
        let window = try XCTUnwrap(mapView.window)
        window.traitOverrides.horizontalSizeClass = .compact
        defer { window.traitOverrides.remove(UITraitHorizontalSizeClass.self) }
        resize(375)
        let sheet = XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in
          guard atWidth(375), let frame = area.usableFrame else { return false }
          return observer.state == .hidden && !panel.usesTabletLayout &&
            panel.frame.width == mapView.safeAreaLayoutGuide.layoutFrame.width &&
            frame.width == mapView.bounds.width && frame.height < mapView.bounds.height
        }, object: nil)
        XCTAssertEqual(XCTWaiter.wait(for: [sheet], timeout: 4), .completed,
                       "Sheet map \(mapView.bounds), viewport \(area.frame), panel \(panel.frame)")
      }

      resize(600)
      let hidden = XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in
        atWidth(600) && observer.state == .hidden && panel.usesTabletLayout && area.frame.width < mapView.bounds.width
      }, object: nil)
      XCTAssertEqual(XCTWaiter.wait(for: [hidden], timeout: 4), .completed,
                     "Map \(mapView.bounds), viewport \(area.frame), panel \(panel.frame)")
      manager.startSearching(isRouting: false)
      let closed = XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in
        guard atWidth(600), page.parent == nil, observer.state == .searching,
              let frame = area.usableFrame else { return false }
        return abs(frame.minX - search.availableAreaView.frame.maxX) < 1 && abs(frame.maxX - 600) < 1
      }, object: nil)
      XCTAssertEqual(XCTWaiter.wait(for: [closed], timeout: 4), .completed)
      manager.close()
      waitUntilDetached(search)
    }
  }

  @available(iOS 16.0, *)
  func test_GivenInitialLandscapeSearch_WhenAttached_ThenTabContentHasNoExtraLeadingInset() throws {
    // The test covers the phone landscape sheet. A full-screen iPad window uses the side panel and may reject rotation.
    try XCTSkipIf(isiPad, "The phone landscape sheet is not used on iPad")
    let mapViewController = try XCTUnwrap(MapViewController.shared())
    mapViewController.loadViewIfNeeded()
    let scene = try XCTUnwrap(mapViewController.view.window?.windowScene)
    let originalOrientation = scene.effectiveGeometry.interfaceOrientation
    if !originalOrientation.isLandscape {
      let rotated = try rotate(scene, to: .landscapeLeft) { $0.isLandscape }
      try XCTSkipUnless(rotated, "UIKit denied landscape rotation in this windowing mode")
    }
    defer {
      if !originalOrientation.isLandscape, scene.effectiveGeometry.interfaceOrientation.isLandscape {
        let portraitMask: UIInterfaceOrientationMask =
          originalOrientation == .portraitUpsideDown ? .portraitUpsideDown : .portrait
        // A window can reach landscape via autorotation and still deny a request to return to portrait.
        XCTAssertNoThrow(try rotate(scene, to: portraitMask) { $0.isPortrait })
      }
    }

    let expectedLeadingInset = mapViewController.view.safeAreaInsets.left
    guard expectedLeadingInset > 0 else {
      throw XCTSkip("This device has no leading safe area inset in landscape")
    }
    let manager = SearchOnMapManager()
    manager.startSearching(isRouting: false)
    let searchController = try XCTUnwrap(manager.viewController)
    defer {
      manager.close()
      waitUntilDetached(searchController)
    }
    searchController.view.layoutIfNeeded()
    guard !searchController.view.usesTabletLayout else {
      throw XCTSkip("Search uses the side panel instead of the phone landscape sheet")
    }
    let tabs = try XCTUnwrap(searchController.children.compactMap { $0 as? SearchTabViewController }.first)
    let contentCollection = try XCTUnwrap(tabs.view.subviews.compactMap { $0 as? UICollectionView }.first)
    XCTAssertEqual(searchController.view.safeAreaInsets.left, expectedLeadingInset, accuracy: 1)
    XCTAssertEqual(searchController.availableAreaView.frame.minX,
                   searchController.view.safeAreaInsets.left, accuracy: 1)
    XCTAssertEqual(tabs.view.safeAreaInsets.left, 0, accuracy: 1)
    XCTAssertEqual(contentCollection.adjustedContentInset.left, 0, accuracy: 1)
  }

  func test_GivenSearchModes_WhenStartedRepeatedly_ThenReusesOnlyMatchingMode() throws {
    let previousSearchMode = Search.searchMode()
    defer { Search.setSearchMode(previousSearchMode) }
    let mapViewController = try XCTUnwrap(MapViewController.shared())
    mapViewController.loadViewIfNeeded()
    let navigationManager = MWMNavigationDashboardManager.shared()
    let routePreviewDelegate = try XCTUnwrap(navigationManager as? MWMRoutePreviewDelegate)
    let manager = SearchOnMapManager()
    var controllers: [SearchOnMapViewController] = []
    defer {
      navigationManager.cancelRoutePointSelection()
      manager.close()
      controllers.forEach(waitUntilDetached)
    }

    manager.startSearching(isRouting: false)
    let normalController = try XCTUnwrap(manager.viewController)
    controllers.append(normalController)
    manager.startSearching(isRouting: false)
    XCTAssertTrue(manager.viewController === normalController)

    routePreviewDelegate.routePreviewDidSelect(
      MWMRoutePointSelection(point: nil, type: .finish, shouldAppend: false)
    )
    manager.startSearching(isRouting: true)
    let routePointController = try XCTUnwrap(manager.viewController)
    controllers.append(routePointController)
    XCTAssertFalse(routePointController === normalController)
    manager.startSearching(isRouting: true)
    XCTAssertTrue(manager.viewController === routePointController)

    navigationManager.cancelRoutePointSelection()
    manager.startSearching(isRouting: true)
    let routingController = try XCTUnwrap(manager.viewController)
    controllers.append(routingController)
    XCTAssertFalse(routingController === routePointController)
    manager.startSearching(isRouting: true)
    XCTAssertTrue(manager.viewController === routingController)

    waitUntilDetached(normalController)
    waitUntilDetached(routePointController)
    XCTAssertTrue(manager.viewController === routingController)
  }

  func test_GivenClosingSearch_WhenReopenedBeforeAnimationEnds_ThenCreatesANewController() throws {
    let previousSearchMode = Search.searchMode()
    defer { Search.setSearchMode(previousSearchMode) }
    let mapViewController = try XCTUnwrap(MapViewController.shared())
    mapViewController.loadViewIfNeeded()
    let manager = SearchOnMapManager()
    let observer = SearchClosureObserver(manager: manager)
    manager.addObserver(observer)
    manager.startSearching(isRouting: false)
    let closingController = try XCTUnwrap(manager.viewController)

    manager.close()

    XCTAssertFalse(manager.isSearching)
    XCTAssertEqual(observer.wasSearchingWhenClosed, false)
    manager.startSearching(isRouting: false)
    let reopenedController = try XCTUnwrap(manager.viewController)
    defer {
      manager.close()
      waitUntilDetached(reopenedController)
    }
    XCTAssertFalse(closingController === reopenedController)

    waitUntilDetached(closingController)
    XCTAssertTrue(manager.viewController === reopenedController)
    XCTAssertTrue(reopenedController.parent === mapViewController)
  }

  func test_GivenRoutePointSearch_WhenRouteStopsExternally_ThenClosesPickerAndSearch() throws {
    let mapViewController = try XCTUnwrap(MapViewController.shared())
    mapViewController.loadViewIfNeeded()
    let manager = mapViewController.searchManager
    let navigationManager = MWMNavigationDashboardManager.shared()
    let routePreviewDelegate = try XCTUnwrap(navigationManager as? MWMRoutePreviewDelegate)
    routePreviewDelegate.routePreviewDidSelect(
      MWMRoutePointSelection(point: nil, type: .finish, shouldAppend: false)
    )
    manager.startSearching(isRouting: true)
    let searchController = try XCTUnwrap(manager.viewController)
    searchController.interactor?.handle(.chooseOnMapButtonDidTap)
    let picker = try XCTUnwrap(mapViewController.children.compactMap { $0 as? MapPointPickerViewController }.first)

    MWMRouter.stopRouting()

    XCTAssertFalse(navigationManager.isRoutePointSelectionActive)
    XCTAssertFalse(manager.isSearching)
    waitUntilDetached(searchController)
    waitUntilDetached(picker)
  }

  func test_GivenOrdinarySearch_WhenRouteStopsExternally_ThenKeepsSearchOpen() throws {
    let mapViewController = try XCTUnwrap(MapViewController.shared())
    mapViewController.loadViewIfNeeded()
    let manager = mapViewController.searchManager
    manager.startSearching(isRouting: false)
    let searchController = try XCTUnwrap(manager.viewController)
    defer {
      manager.close()
      waitUntilDetached(searchController)
    }

    MWMRouter.stopRouting()

    XCTAssertTrue(manager.viewController === searchController)
  }

  @available(iOS 16.0, *)
  private func rotate(_ scene: UIWindowScene,
                      to orientations: UIInterfaceOrientationMask,
                      until isRotated: @escaping (UIInterfaceOrientation) -> Bool) throws -> Bool {
    var requestError: Error?
    let preferences = UIWindowScene.GeometryPreferences.iOS(interfaceOrientations: orientations)
    scene.requestGeometryUpdate(preferences) { requestError = $0 }
    let settled = XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in
      requestError != nil || isRotated(scene.effectiveGeometry.interfaceOrientation)
    }, object: nil)
    guard XCTWaiter.wait(for: [settled], timeout: 5) == .completed else {
      throw RotationError.timedOut(orientations)
    }
    guard let requestError else { return true }
    if (requestError as? UISceneError)?.code == .geometryRequestDenied { return false }
    throw requestError
  }

  private func waitUntilDetached(_ controller: UIViewController) {
    let detached = XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in
      controller.parent == nil
    }, object: nil)
    wait(for: [detached], timeout: 3)
  }
}

final class MapPointPickerViewControllerTests: XCTestCase {
  func test_GivenVisibleMapControls_WhenPickerIsPresentedAndClosed_ThenKeepsControlsVisible() throws {
    let mapViewController = try XCTUnwrap(MapViewController.shared())
    mapViewController.loadViewIfNeeded()
    let controlsManager = try XCTUnwrap(MWMMapViewControlsManager.manager())
    let previousHidden = controlsManager.hidden
    let previousSideButtonsHidden = controlsManager.sideButtonsHidden
    let previousZoomHidden = controlsManager.zoomHidden
    controlsManager.hidden = false
    controlsManager.sideButtonsHidden = false
    controlsManager.zoomHidden = false
    defer {
      controlsManager.hidden = previousHidden
      controlsManager.sideButtonsHidden = previousSideButtonsHidden
      controlsManager.zoomHidden = previousZoomHidden
    }
    let picker = MapPointPickerViewController(title: "Choose point",
                                              hint: "Move the map",
                                              enableBounds: false,
                                              initialMercatorPosition: nil,
                                              shouldChangeViewport: false)

    picker.present(in: mapViewController)

    XCTAssertTrue(picker.parent === mapViewController)
    XCTAssertFalse(controlsManager.hidden)
    XCTAssertFalse(controlsManager.sideButtonsHidden)
    XCTAssertFalse(controlsManager.zoomHidden)

    picker.close()
    let detached = XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in
      picker.parent == nil
    }, object: nil)
    wait(for: [detached], timeout: 3)
    XCTAssertFalse(controlsManager.hidden)
    XCTAssertFalse(controlsManager.sideButtonsHidden)
    XCTAssertFalse(controlsManager.zoomHidden)
  }

  func test_GivenButtonDismissalInProgress_WhenClosedExternally_ThenDoesNotDeliverResult() throws {
    let mapViewController = try XCTUnwrap(MapViewController.shared())
    mapViewController.loadViewIfNeeded()
    let picker = MapPointPickerViewController(title: "Choose point",
                                              hint: "Move the map",
                                              enableBounds: false,
                                              initialMercatorPosition: nil,
                                              shouldChangeViewport: false)
    var didCancel = false
    picker.cancelHandler = { didCancel = true }
    picker.present(in: mapViewController)
    let cancelButton = try XCTUnwrap(picker.view.firstDescendant {
      ($0 as? UIButton)?.title(for: .normal) == L("cancel")
    } as? UIButton)

    cancelButton.sendActions(for: .touchUpInside)
    picker.close()

    let detached = XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in
      picker.parent == nil
    }, object: nil)
    wait(for: [detached], timeout: 3)
    XCTAssertFalse(didCancel)
  }
}

extension UIView {
  func firstDescendant(where predicate: (UIView) -> Bool) -> UIView? {
    for subview in subviews {
      if predicate(subview) {
        return subview
      }
      if let descendant = subview.firstDescendant(where: predicate) {
        return descendant
      }
    }
    return nil
  }
}

private final class SearchClosureObserver: NSObject, SearchOnMapManagerObserver {
  private let manager: SearchOnMapManager
  var wasSearchingWhenClosed: Bool?

  init(manager: SearchOnMapManager) {
    self.manager = manager
  }

  func searchManager(didChangeState state: SearchOnMapState) {
    if state == .closed {
      wasSearchingWhenClosed = manager.isSearching
    }
  }
}

private final class PlacePageSearchObserver: NSObject, SearchOnMapManagerObserver {
  var state: SearchOnMapState?

  func searchManager(didChangeState state: SearchOnMapState) { self.state = state }
}
