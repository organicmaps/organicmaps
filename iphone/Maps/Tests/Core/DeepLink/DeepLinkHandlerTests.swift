@testable import Organic_Maps__Debug_
import UIKit
import XCTest

private final class RouteValidationObserver: NSObject, RoutingManagerListener {
  var onEvent: ((RouterResultCode) -> Void)?

  func processRouteBuilderEvent(with code: RouterResultCode, countries _: [String]) {
    onEvent?(code)
  }

  func didLocationUpdate() {}
  func updateCameraInfo(isCameraOnRoute _: Bool, speedLimitMps _: Double) {}
}

final class DeepLinkHandlerTests: XCTestCase {
  private let handler = DeepLinkHandler.shared

  override func setUp() {
    super.setUp()
    handler.reset()
  }

  override func tearDown() {
    handler.reset()
    super.tearDown()
  }

  func testMapDocumentsUseTheirOwnFileTypes() throws {
    let plist = try XCTUnwrap(Bundle.main.infoDictionary)
    let documents = try XCTUnwrap(plist["CFBundleDocumentTypes"] as? [[String: Any]])
    let types = try XCTUnwrap(plist["UTExportedTypeDeclarations"] as? [[String: Any]])
    let acceptedTypes = documents.compactMap { $0["LSItemContentTypes"] as? [String] }.flatMap { $0 }
    XCTAssertTrue(acceptedTypes.contains("com.topografix.gpx"))
    for ext in ["mwm", "twm"] {
      let id = "app.organicmaps.\(ext)"
      XCTAssertTrue(acceptedTypes.contains(id))
      let type = try XCTUnwrap(types.first { $0["UTTypeIdentifier"] as? String == id })
      let tags = try XCTUnwrap(type["UTTypeTagSpecification"] as? [String: Any])
      XCTAssertEqual(tags["public.filename-extension"] as? [String], [ext])
      XCTAssertEqual(tags["public.mime-type"] as? String, "application/x-organicmaps-\(ext)")
    }
  }

  func testOpeningMapFilesPreservesThePendingLinkAndReportsPartialResults() throws {
    let files = FileManager.default
    let folder = files.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    try files.createDirectory(at: folder, withIntermediateDirectories: false)
    defer { try? files.removeItem(at: folder) }
    let copy = folder.appendingPathComponent("My map (1).MWM")
    let missing = folder.appendingPathComponent("Missing.twm")
    let original = try XCTUnwrap(Bundle.main.url(forResource: "WorldCoasts", withExtension: "mwm"))
    try files.copyItem(at: original, to: copy)
    let pending = try XCTUnwrap(URL(string: "om://map?ll=1,2"))
    handler.prepareForColdLaunch(url: pending)
    handler.openFiles([(missing, true), (copy, true)])
    XCTAssertTrue(handler.hasPendingColdLaunchDeepLink)
    XCTAssertEqual(handler.url, pending)

    let alert = try waitForImportAlert(progress: false)
    defer { alert.dismiss(animated: false) }
    let message = try XCTUnwrap(alert.message)
    XCTAssertTrue(message.contains(String(format: L("map_import_summary"), "0", "1", "1")))
    XCTAssertTrue(message.contains(missing.lastPathComponent))
    XCTAssertTrue(message.contains(L("map_import_read_error")))
    XCTAssertTrue(message.contains("WorldCoasts"))
    XCTAssertTrue(message.contains(L("map_import_already_installed")))
    XCTAssertTrue(files.fileExists(atPath: copy.path))
  }

  func testMapImportRemovesOnlyTheDeliveredCopyOutsideDocumentsInbox() throws {
    let files = FileManager.default
    let folder = files.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    try files.createDirectory(at: folder, withIntermediateDirectories: false)
    defer { try? files.removeItem(at: folder) }
    let copy = folder.appendingPathComponent("Shared.mwm")
    let original = folder.appendingPathComponent("Original.twm")
    try Data("invalid".utf8).write(to: copy)
    try Data("invalid".utf8).write(to: original)

    handler.openFiles([(copy, false), (original, true)])
    let alert = try waitForImportAlert(progress: false)
    defer { alert.dismiss(animated: false) }
    XCTAssertFalse(files.fileExists(atPath: copy.path))
    XCTAssertTrue(files.fileExists(atPath: original.path))
  }

  func testBookmarkCleanupLeavesOtherIncomingFilesAlone() throws {
    let files = FileManager.default
    let inbox = files.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    try files.createDirectory(at: inbox, withIntermediateDirectories: false)
    defer { try? files.removeItem(at: inbox) }
    let bookmark = inbox.appendingPathComponent("Broken.kml")
    let map = inbox.appendingPathComponent("Pending.mwm")
    try Data("invalid".utf8).write(to: bookmark)
    try Data().write(to: map)

    handler.openFiles([(bookmark, false)])
    let cleaned = NSPredicate { _, _ in !files.fileExists(atPath: bookmark.path) }
    wait(for: [XCTNSPredicateExpectation(predicate: cleaned, object: nil)], timeout: 5)
    XCTAssertTrue(files.fileExists(atPath: map.path))
  }

  func testCancellingAMapImportBeforePublication() throws {
    let url = try XCTUnwrap(Bundle.main.url(forResource: "WorldCoasts", withExtension: "mwm"))
    let finished = expectation(description: "Import canceled")
    let cancel = Storage.shared().importMapFiles([MapImportFile(url: url, openInPlace: true)]) { results in
      XCTAssertTrue(Thread.isMainThread)
      XCTAssertEqual(results.map(\.messageKey), ["map_import_cancelled"])
      finished.fulfill()
    }
    cancel()
    wait(for: [finished], timeout: 10)
    XCTAssertTrue(FileManager.default.fileExists(atPath: url.path))
  }

  func testCancelReleasesAWaitingFileCoordinator() throws {
    try withBusyMapFile { url, _ in
      let finished = expectation(description: "Canceled without waiting for the writer")
      let cancel = Storage.shared().importMapFiles([MapImportFile(url: url, openInPlace: true)]) { results in
        XCTAssertEqual(results.map(\.messageKey), ["map_import_cancelled"])
        finished.fulfill()
      }
      DispatchQueue.main.asyncAfter(deadline: .now() + 0.2) { cancel() }
      wait(for: [finished], timeout: 3)
    }
  }

  func testLongImportShowsCancelAfterPreviousResultCloses() throws {
    let previous = FileManager.default.temporaryDirectory.appendingPathComponent("missing.mwm")
    handler.openFiles([(previous, true)])
    let first = try waitForImportAlert(progress: false)
    try withBusyMapFile { url, release in
      handler.openFiles([(url, true)])
      // Keep the first result open past the progress delay.
      DispatchQueue.main.asyncAfter(deadline: .now() + 0.8) { first.dismiss(animated: false) }
      let progress = try waitForImportAlert(progress: true)
      XCTAssertTrue(progress.actions.contains(where: { $0.style == .cancel }))
      release()
      let result = try waitForImportAlert(progress: false)
      XCTAssertTrue(try XCTUnwrap(result.message).contains(url.lastPathComponent))
      result.dismiss(animated: false)
    }
  }

  private func waitForImportAlert(progress: Bool) throws -> UIAlertController {
    let presented = NSPredicate { _, _ in
      guard let alert = UIViewController.topViewController() as? UIAlertController else { return false }
      return alert.title == (progress ? L("map_import_progress") : L("map_import_title"))
    }
    wait(for: [XCTNSPredicateExpectation(predicate: presented, object: nil)], timeout: 5)
    return try XCTUnwrap(UIViewController.topViewController() as? UIAlertController)
  }

  private func withBusyMapFile(_ test: (URL, () -> Void) throws -> Void) throws {
    let url = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString + ".mwm")
    try Data("invalid".utf8).write(to: url)
    let writing = expectation(description: "Exclusive write access")
    let done = expectation(description: "Writer released")
    let gate = DispatchSemaphore(value: 0)
    DispatchQueue.global().async {
      var error: NSError?
      NSFileCoordinator().coordinate(writingItemAt: url, options: .forReplacing, error: &error) { _ in
        writing.fulfill()
        _ = gate.wait(timeout: .now() + 15)
      }
      XCTAssertNil(error)
      done.fulfill()
    }
    defer {
      gate.signal()
      wait(for: [done], timeout: 2)
      try? FileManager.default.removeItem(at: url)
    }
    wait(for: [writing], timeout: 3)
    try test(url) { gate.signal() }
  }

  func testColdCustomSchemeLinkIsQueuedUntilMapIsReady() throws {
    let url = try XCTUnwrap(URL(string: "om://map?ll=52.52,13.405&n=Test"))
    handler.prepareForColdLaunch(url: url)

    XCTAssertTrue(handler.hasPendingColdLaunchDeepLink)
    XCTAssertEqual(handler.url, url)
    XCTAssertNil(handler.getInAppFeatureHighlightData())
  }

  func testColdUniversalLinkIsConvertedAndQueued() throws {
    try handler.prepareForColdLaunch(
      universalLink: XCTUnwrap(URL(string: "https://omaps.app/AbCd/Test"))
    )

    XCTAssertTrue(handler.hasPendingColdLaunchDeepLink)
    XCTAssertEqual(handler.url?.absoluteString, "om://AbCd/Test")
    XCTAssertNil(handler.getInAppFeatureHighlightData())
  }

  func testLastLinkReceivedBeforeMapIsReadyWins() throws {
    let coldURL = try XCTUnwrap(URL(string: "om://map?ll=1,2&n=First"))
    let laterURL = try XCTUnwrap(URL(string: "om://map?ll=3,4&n=Second"))
    handler.prepareForColdLaunch(url: coldURL)

    XCTAssertTrue(handler.applicationDidOpenUrl(laterURL))
    XCTAssertEqual(handler.url, laterURL)
    XCTAssertNil(handler.getInAppFeatureHighlightData())
  }

  func testUniversalLinkReceivedBeforeMapIsReadyIsNotHandledTwice() throws {
    try handler.prepareForColdLaunch(url: XCTUnwrap(URL(string: "om://map?ll=1,2&n=First")))

    let universalLink = try XCTUnwrap(URL(string: "https://omaps.app/AbCd/Test"))
    XCTAssertTrue(handler.applicationDidReceiveUniversalLink(universalLink))
    XCTAssertTrue(handler.hasPendingColdLaunchDeepLink)
    XCTAssertEqual(handler.url?.absoluteString, "om://AbCd/Test")
    XCTAssertNil(handler.getInAppFeatureHighlightData())
  }

  func testHandlingPendingLinkRetainsBackURL() throws {
    let url = try XCTUnwrap(URL(string: "om://invalid?backurl=testapp%3A%2F%2F"))
    handler.prepareForColdLaunch(url: url)

    XCTAssertFalse(handler.handlePendingDeepLink())
    XCTAssertFalse(handler.hasPendingColdLaunchDeepLink)
    XCTAssertEqual(handler.getBackUrl(), "testapp://")
    XCTAssertEqual(handler.url, url)
  }

  func testResetClearsColdLaunchState() throws {
    try handler.prepareForColdLaunch(url: XCTUnwrap(URL(string: "om://map?ll=1,2")))
    handler.reset()

    XCTAssertFalse(handler.hasPendingColdLaunchDeepLink)
    XCTAssertNil(handler.url)
    XCTAssertNil(handler.getInAppFeatureHighlightData())
  }

  func testRouteValidationIsDeliveredAfterReturningToTheMap() throws {
    let map = try prepareMapViewController()
    let navigation = try XCTUnwrap(map.navigationController)
    MWMRouter.subscribeToEvents()
    let previousRouter = MWMRouter.type()
    let routing = RoutingManager.routingManager
    let observer = RouteValidationObserver()
    var validations = 0
    observer.onEvent = { code in
      XCTAssertEqual(code, .cancelled)
      XCTAssertTrue(navigation.topViewController === map)
      validations += 1
    }
    routing.add(observer)
    defer {
      routing.remove(observer)
      MWMRouter.stopRouting()
      MWMRouter.setType(previousRouter)
      navigation.popToRootViewController(animated: false)
    }
    navigation.pushViewController(UIViewController(), animated: false)
    let url = try XCTUnwrap(URL(string: "om://route?sll=1,1&saddr=Start&dll=1,1&daddr=Finish&type=vehicle"))

    XCTAssertTrue(handler.applicationDidOpenUrl(url))

    XCTAssertTrue(navigation.topViewController === map)
    XCTAssertEqual(validations, 1)
    XCTAssertEqual(MWMNavigationDashboardManager.shared().state, .prepare)
    XCTAssertEqual(MWMRouter.points().map(\.title), ["Start", "Finish"])
  }

  func testColdSettingsHighlightSurvivesUntilPresentation() throws {
    let mapViewController = try XCTUnwrap(MapsAppDelegate.theApp().mapViewController)
    defer { mapViewController.navigationController?.popToRootViewController(animated: false) }
    let url = try XCTUnwrap(URL(string: "om://settings?highlight=icloud"))
    handler.prepareForColdLaunch(url: url)

    XCTAssertTrue(handler.handlePendingDeepLink())
    XCTAssertFalse(handler.hasPendingColdLaunchDeepLink)
    let highlight = try XCTUnwrap(handler.getInAppFeatureHighlightData())
    XCTAssertEqual(highlight.urlType, .settings)
    XCTAssertEqual(highlight.feature, .iCloud)
    XCTAssertNil(handler.getInAppFeatureHighlightData())
  }

  func testUnrelatedHotLinkLeavesNoHighlight() throws {
    let url = try XCTUnwrap(URL(string: "om://crosshair"))

    XCTAssertFalse(handler.applicationDidOpenUrl(url))
    XCTAssertNil(handler.getInAppFeatureHighlightData())
  }

  func testOpeningMapLinkWithPlacePageOpenKeepsNewPlacePageVisible() throws {
    let mapViewController = try prepareMapViewController()
    try openMapPoint(named: "First")
    waitForPlacePageAnimations()

    try openMapPoint(named: "Second")
    waitForPlacePageAnimations()

    assertSinglePlacePageIsVisible(in: mapViewController)
    let data = PlacePageData(localizationProvider: OpeinigHoursLocalization())
    XCTAssertEqual(data.previewData.title, "Second")
  }

  func testOpeningMapLinkAfterRepeatedDismissalKeepsNewPlacePageVisible() throws {
    let mapViewController = try prepareMapViewController()
    try openMapPoint(named: "First")
    waitForPlacePageAnimations()

    mapViewController.dismissPlacePage()
    mapViewController.dismissPlacePage()
    try openMapPoint(named: "Second")
    waitForPlacePageAnimations()

    assertSinglePlacePageIsVisible(in: mapViewController)
  }

  func testDismissingMapLinkPlacePageHidesIt() throws {
    let mapViewController = try prepareMapViewController()
    try openMapPoint(named: "First")
    waitForPlacePageAnimations()

    mapViewController.dismissPlacePage()
    waitForPlacePageAnimations()

    XCTAssertFalse(PlacePageData.hasData)
    XCTAssertTrue(mapViewController.placePageContainer.isHidden)
    XCTAssertTrue(placePages(in: mapViewController).isEmpty)
  }

  private func prepareMapViewController() throws -> MapViewController {
    let mapViewController = try XCTUnwrap(MapViewController.shared())
    mapViewController.loadViewIfNeeded()
    addTeardownBlock {
      mapViewController.dismissPlacePage()
      self.waitForPlacePageAnimations()
    }
    return mapViewController
  }

  private func placePages(in mapViewController: MapViewController) -> [PlacePageViewController] {
    mapViewController.children.compactMap { $0 as? PlacePageViewController }
  }

  private func assertSinglePlacePageIsVisible(in mapViewController: MapViewController,
                                              file: StaticString = #filePath,
                                              line: UInt = #line) {
    XCTAssertTrue(PlacePageData.hasData, "The API point should remain selected", file: file, line: line)
    XCTAssertFalse(mapViewController.placePageContainer.isHidden, file: file, line: line)
    let pages = placePages(in: mapViewController)
    XCTAssertEqual(pages.count, 1, file: file, line: line)
    XCTAssertNotNil(pages.first?.view.window, file: file, line: line)
    XCTAssertEqual(pages.first?.view.isUserInteractionEnabled, true, file: file, line: line)
  }

  private func openMapPoint(named name: String) throws {
    let url = try XCTUnwrap(URL(string: "om://map?ll=52.521,13.406&n=\(name)"))
    XCTAssertTrue(handler.applicationDidOpenUrl(url))
  }

  private func waitForPlacePageAnimations() {
    let settled = expectation(description: "Place Page animations finished")
    DispatchQueue.main.asyncAfter(deadline: .now() + AppConstants.defaultAnimationDuration * 2) {
      settled.fulfill()
    }
    wait(for: [settled], timeout: 2)
  }
}
