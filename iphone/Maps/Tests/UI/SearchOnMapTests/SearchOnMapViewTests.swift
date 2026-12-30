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

  func test_GivenShortHint_WhenPickerIsPresented_ThenShowsTheWholeHint() throws {
    let (_, hintScrollView) = try presentPicker(hint: "Move the map")

    XCTAssertEqual(hintScrollView.bounds.height, hintScrollView.contentSize.height, accuracy: 1)
  }

  func test_GivenLongHint_WhenPickerIsPresented_ThenScrollsItAboveTheCrosshair() throws {
    let hint = String(repeating: "Move the map to place the cross at the location of the place. ", count: 40)
    let (picker, hintScrollView) = try presentPicker(hint: hint)

    let crosshairCenterY = (picker.view.bounds.height - picker.view.safeAreaInsets.bottom) / 2
    XCTAssertLessThan(hintScrollView.superview?.frame.maxY ?? .infinity, crosshairCenterY - 20)
    XCTAssertGreaterThan(hintScrollView.bounds.height, 0)
    XCTAssertGreaterThan(hintScrollView.contentSize.height, hintScrollView.bounds.height)
  }

  private func presentPicker(hint: String) throws -> (MapPointPickerViewController, UIScrollView) {
    let mapViewController = try XCTUnwrap(MapViewController.shared())
    mapViewController.loadViewIfNeeded()
    let picker = MapPointPickerViewController(title: "Choose point",
                                              hint: hint,
                                              enableBounds: false,
                                              initialMercatorPosition: nil,
                                              shouldChangeViewport: false)
    picker.present(in: mapViewController)
    addTeardownBlock { @MainActor in picker.close() }
    picker.view.layoutIfNeeded()
    return try (picker, XCTUnwrap(picker.view.firstDescendant { $0 is UIScrollView } as? UIScrollView))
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
