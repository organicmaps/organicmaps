@testable import Chart
@testable import Organic_Maps__Debug_
import XCTest

final class MapViewControllerTests: XCTestCase {
  func testPlacePageEscapeClosesThroughTheInteractor() {
    let placePage = PlacePageViewController()
    let interactor = PlacePageCloseRecorder()

    XCTAssertFalse(placePage.accessibilityPerformEscape())
    placePage.interactor = interactor
    XCTAssertTrue(placePage.accessibilityPerformEscape())
    XCTAssertEqual(interactor.closeCount, 1)
  }

  @MainActor
  func test_SynchronousSavedTrackSelectionHidesRecordingButton() throws {
    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    let sideButtons = try XCTUnwrap(MWMSideButtons.buttons())
    let trackId = try importTrack()

    MockTrackRecorder.reset()
    let recordingManager = TrackRecordingManager(trackRecorder: MockTrackRecorder.self,
                                                 locationService: MockLocationService.self,
                                                 activityManager: nil)
    let originalManager = map.value(forKey: "trackRecordingManager")
    map.setValue(recordingManager, forKey: "trackRecordingManager")
    defer {
      map.dismissPlacePage()
      map.controlsManager.setTrackRecordingButtonVisible(false)
      map.setValue(originalManager, forKey: "trackRecordingManager")
      MockTrackRecorder.reset()
    }

    MockTrackRecorder.trackRecordingIsEnabled = true
    MockTrackRecorder.saveResult = true
    map.controlsManager.setTrackRecordingButtonVisible(true)
    XCTAssertGreaterThan(sideButtons.visibleTrackRecordingButtonHeight, 0)
    map.showTrackRecordingPlacePage()
    XCTAssertTrue(recordingManager.contains(map))
    XCTAssertEqual(sideButtons.visibleTrackRecordingButtonHeight, 0)

    MockTrackRecorder.onSave = { FrameworkHelper.showTrack(trackId) }
    recordingManager.stopAndSave()

    XCTAssertEqual(PlacePageData(localizationProvider: OpeinigHoursLocalization()).trackData?.trackId, trackId)
    XCTAssertFalse(recordingManager.contains(map))
    XCTAssertEqual(sideButtons.visibleTrackRecordingButtonHeight, 0)
  }

  func testTrackReverseAfterClosingSearch() throws {
    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    let track = try importTrack(lines: ["19,0 19.001,0", "20,0 20.001,0"])
    MWMRouter.stopRouting()
    defer { MWMRouter.stopRouting() }
    MWMRouter.subscribeToEvents()
    BookmarksManager.shared().setElevationActivePointDistance(0, trackId: track)
    XCTAssertEqual(MWMRouter.navigateTrack(track), .ok)

    waitForPreview()
    let dashboard = try XCTUnwrap(map.children.compactMap { $0 as? NavigationDashboardViewController }.last)
    let reverse = try reverseButton(in: dashboard)
    XCTAssertFalse(reverse.isEnabled)
    XCTAssertEqual(reverse.accessibilityValue, L("navigate_track_section_finish"))

    XCTAssertEqual(MWMRouter.updateFollowedTrackEntry(atDistance: 40), .ok)
    waitForPreview()
    map.searchManager.startSearching(isRouting: false)
    map.searchManager.close()
    XCTAssertTrue(reverse.isEnabled)
    reverse.sendActions(for: .touchUpInside)
    waitForPreview()
    XCTAssertEqual(MWMRouter.followedTrackInfo()?.isReversed, true)
    XCTAssertEqual(reverse.accessibilityValue, L("navigate_track_start"))
  }

  func testLoopReverseMovesTheChartMarkerToTheOtherTrailheadOccurrence() throws {
    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    let track = try importTrack(lines: ["19,0,100 19.001,0,125 19.001,0.001,150 19,0,100"])
    MWMRouter.stopRouting()
    defer { MWMRouter.stopRouting() }
    MWMRouter.subscribeToEvents()
    BookmarksManager.shared().setElevationActivePointDistance(0, trackId: track)
    XCTAssertEqual(MWMRouter.navigateTrack(track), .ok)
    waitForPreview()

    let dashboard = try XCTUnwrap(map.children.compactMap { $0 as? NavigationDashboardViewController }.last)
    func markerFraction() throws -> CGFloat {
      let chart = try XCTUnwrap(dashboard.view.firstDescendant { $0 is ChartView } as? ChartView)
      return chart.chartInfoView.infoX
    }
    XCTAssertEqual(try markerFraction(), 0, accuracy: 0.001)
    let reverse = try reverseButton(in: dashboard)
    XCTAssertTrue(reverse.isEnabled)
    reverse.sendActions(for: .touchUpInside)
    waitForPreview()
    XCTAssertEqual(MWMRouter.followedTrackInfo()?.isReversed, true)
    XCTAssertEqual(try markerFraction(), 1, accuracy: 0.001)
  }

  func test_GivenBookmarkSheet_WhenItGetsShorter_ThenKeepsTheOpeningAndTheFullStop() throws {
    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    try XCTSkipIf(map.view.usesTabletLayout, "The side panel has no sheet stops")
    try FrameworkHelper.showBookmark(importBookmark())
    defer { map.dismissPlacePage() }
    let placePage = try XCTUnwrap(map.value(forKey: "placePageVC") as? PlacePageViewController)
    let scrollView = try XCTUnwrap(placePage.value(forKey: "scrollView") as? UIScrollView)
    // Moving the place page's top edge down changes only the sheet height, as resizing an iPad window does.
    let top = try XCTUnwrap(map.placePageContainer.constraints.first {
      $0.firstItem === placePage.view && $0.firstAttribute == .top
    })
    func resize(by inset: CGFloat) {
      top.constant = inset
      map.view.layoutIfNeeded()
    }
    defer { resize(by: 0) }
    waitForScrollToSettle(scrollView)

    // bounds.maxY is the visible height of the sheet content.
    let openingHeight = scrollView.bounds.maxY
    XCTAssertGreaterThan(openingHeight, 0)
    for inset: CGFloat in [200, 300] {
      resize(by: inset)
      XCTAssertEqual(scrollView.bounds.maxY, openingHeight, accuracy: 1)
    }

    placePage.showNextStop()
    waitForScrollToSettle(scrollView)
    resize(by: 100)
    XCTAssertEqual(scrollView.contentOffset.y, min(0, scrollView.contentSize.height - scrollView.height), accuracy: 1)
  }

  @available(iOS 17, *)
  func testChosenExtendedPreviewSurvivesCompactHeight() throws {
    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    try XCTSkipIf(map.view.usesTabletLayout || map.traitCollection.verticalSizeClass != .regular,
                  "Requires a regular-height sheet")
    let plainBookmark = try importBookmark()
    try FrameworkHelper.showBookmark(importBookmark(description: "Bookmark with an extended preview"))
    defer { map.dismissPlacePage() }
    let page = try XCTUnwrap(map.value(forKey: "placePageVC") as? PlacePageViewController)
    let scroll = try XCTUnwrap(page.value(forKey: "scrollView") as? UIScrollView)
    waitForScrollToSettle(scroll)

    // End a drag at the extended preview so the sheet has an explicit user choice.
    let steps = page.layout.calculateSteps(inScrollView: scroll, compact: false)
    guard case .previewPlus(let extended)? = steps.dropLast().last else {
      return XCTFail("Missing extended preview")
    }
    scroll.contentOffset.y = extended
    var target = scroll.contentOffset
    page.scrollViewWillEndDragging(scroll, withVelocity: .zero, targetContentOffset: &target)
    XCTAssertEqual(target.y, extended, accuracy: 1)

    func setHeightClass(_ sizeClass: UIUserInterfaceSizeClass) {
      page.traitOverrides.verticalSizeClass = sizeClass
      page.view.setNeedsLayout()
      page.view.layoutIfNeeded()
    }
    setHeightClass(.compact)
    XCTAssertEqual(scroll.contentOffset.y, steps[1].offset, accuracy: 1)
    setHeightClass(.regular)
    XCTAssertEqual(scroll.contentOffset.y, extended, accuracy: 1)

    FrameworkHelper.showBookmark(plainBookmark)
    waitForScrollToSettle(scroll)
    XCTAssertFalse(page.isPreviewPlus)
    let preview = page.layout.calculateSteps(inScrollView: scroll, compact: false)[1]
    XCTAssertEqual(scroll.contentOffset.y, preview.offset, accuracy: 1)
  }

  private func waitForScrollToSettle(_ scrollView: UIScrollView) {
    let settled = NSPredicate { _, _ in
      scrollView.bounds.maxY > 0 && (scrollView.layer.animationKeys() ?? []).isEmpty
    }
    wait(for: [XCTNSPredicateExpectation(predicate: settled, object: nil)], timeout: 5)
  }

  func testVoiceOverCanExpandRouteDetailsAndCommitTrackEntry() throws {
    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    let track = try importTrack(lines: ["19,0,100 19.001,0,125 19.002,0.001,150"])
    MWMRouter.stopRouting()
    defer { MWMRouter.stopRouting() }
    MWMRouter.subscribeToEvents()
    BookmarksManager.shared().setElevationActivePointDistance(0, trackId: track)
    XCTAssertEqual(MWMRouter.navigateTrack(track), .ok)
    waitForPreview()

    let dashboard = try XCTUnwrap(map.children.compactMap { $0 as? NavigationDashboardViewController }.last)
    let expandLabel = L("routing_accessibility_expand_details")
    let collapseLabel = L("routing_accessibility_collapse_details")
    let grabber = try XCTUnwrap(dashboard.view.firstDescendant {
      $0.accessibilityLabel == expandLabel || $0.accessibilityLabel == collapseLabel
    } as? UIButton)
    XCTAssertTrue(grabber.isAccessibilityElement)
    if grabber.accessibilityLabel == collapseLabel {
      grabber.sendActions(for: .touchUpInside)
      XCTAssertEqual(grabber.accessibilityLabel, expandLabel)
    }
    grabber.sendActions(for: .touchUpInside)
    XCTAssertEqual(grabber.accessibilityLabel, collapseLabel)

    let chart = try XCTUnwrap(dashboard.view.firstDescendant { $0 is ChartView } as? ChartView)
    let originalEntry = try XCTUnwrap(MWMRouter.routeElevationActivePointDistance())
    let originalValue = chart.accessibilityValue
    chart.accessibilityIncrement()
    XCTAssertNotEqual(chart.accessibilityValue, originalValue)
    XCTAssertEqual(MWMRouter.routeElevationActivePointDistance(), originalEntry)

    let setEntry = try XCTUnwrap(chart.accessibilityCustomActions?.first {
      $0.name == L("routing_accessibility_set_track_entry")
    })
    XCTAssertTrue(setEntry.actionHandler?(setEntry) ?? false)
    waitForPreview()
    let newEntry = try XCTUnwrap(MWMRouter.routeElevationActivePointDistance())
    XCTAssertGreaterThan(newEntry.doubleValue, originalEntry.doubleValue)
  }

  private func reverseButton(in dashboard: NavigationDashboardViewController) throws -> UIButton {
    try XCTUnwrap(dashboard.view.firstDescendant { $0 is UIButton && $0.accessibilityLabel == L("reverse_route") } as? UIButton)
  }

  private func waitForPreview() {
    wait(for: [XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in MWMRouter.isRouteBuilt() }, object: nil)], timeout: 5)
  }

  private func importTrack(lines: [String] = ["19,0 19.001,0"]) throws -> UInt64 {
    let geometry = lines.map { "<LineString><coordinates>\($0)</coordinates></LineString>" }.joined()
    let category = try importCategory(placemark: "<name>Saved track</name><MultiGeometry>\(geometry)</MultiGeometry>")
    return try XCTUnwrap(BookmarksManager.shared().trackIds(forCategory: category).first).uint64Value
  }

  private func importBookmark(description: String = "") throws -> UInt64 {
    let category = try importCategory(placemark: """
    <name>Saved place</name><description>\(description)</description><Point><coordinates>19,0</coordinates></Point>
    """)
    return try XCTUnwrap(BookmarksManager.shared().bookmarkIds(forCategory: category).first).uint64Value
  }

  private func importCategory(placemark: String) throws -> MWMMarkGroupID {
    let bookmarks = BookmarksManager.shared()
    let name = "RecordingTest-\(UUID().uuidString)"
    let url = FileManager.default.temporaryDirectory.appendingPathComponent(name).appendingPathExtension("kml")
    let kml = """
    <kml xmlns="http://www.opengis.net/kml/2.2"><Document><name>\(name)</name>
      <Placemark>\(placemark)</Placemark>
    </Document></kml>
    """
    try kml.write(to: url, atomically: true, encoding: .utf8)
    defer { try? FileManager.default.removeItem(at: url) }

    let loaded = expectation(description: "Category loaded")
    let observer = CategoryImportObserver(loaded)
    bookmarks.add(observer)
    defer { bookmarks.remove(observer) }
    bookmarks.loadBookmarkFile(url)
    wait(for: [loaded], timeout: 5)

    let group = try XCTUnwrap(bookmarks.sortedUserCategories().first { $0.title == name })
    let groupId = group.categoryId
    addTeardownBlock {
      bookmarks.deleteCategory(groupId)
      let trashed = bookmarks.getRecentlyDeletedCategories().filter { $0.fileURL.lastPathComponent.hasPrefix(name) }
      bookmarks.deleteRecentlyDeletedCategory(at: trashed.map(\.fileURL))
    }
    return groupId
  }
}

private final class CategoryImportObserver: NSObject, BookmarksObserver {
  private let loaded: XCTestExpectation

  init(_ loaded: XCTestExpectation) { self.loaded = loaded }

  func onBookmarksLoadFinished() { loaded.fulfill() }
}

private final class PlacePageCloseRecorder: PlacePageInteractorProtocol {
  var closeCount = 0

  func didClose() {}

  func updateVisibleAreaInsets(_: UIEdgeInsets, updatingViewport _: Bool) {}

  func close() {
    closeCount += 1
  }
}
