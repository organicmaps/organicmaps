import CarPlay
@testable import Organic_Maps__Debug_
import XCTest

final class CarPlayServiceTests: XCTestCase {
  var carPlayService: CarPlayService!
  private var bookmarkListObserver: CarPlayBookmarkListObserver?

  override func setUp() {
    super.setUp()
    carPlayService = CarPlayService()
  }

  override func tearDown() {
    bookmarkListObserver?.invalidate()
    bookmarkListObserver = nil
    carPlayService = nil
    // The search engine is a process-wide singleton; reset its query and mode for the next test.
    Search.clear()
    Search.setSearchMode(.everywhere)
    super.tearDown()
  }

  func testDashboardUsesSessionMapStyleUntilMainSuppliesOne() throws {
    connectPhone()
    let phoneWindow = try XCTUnwrap(MapsAppDelegate.theApp().window)
    let originalStyle = phoneWindow.overrideUserInterfaceStyle
    let dashboard = DashboardStub()
    let main = try makeMainWindow()
    let interface = CarPlayInterfaceStub()
    defer {
      carPlayService.destroy(window: main)
      carPlayService.destroyDashboard(window: dashboard.window)
    }

    dashboard.window.style = .dark
    dashboard.connect(to: carPlayService)
    let configuration = CPSessionConfiguration(delegate: carPlayService)
    carPlayService.sessionConfiguration(configuration, contentStyleChanged: .light)
    XCTAssertEqual(carPlayService.interfaceStyle(), .light)
    XCTAssertEqual(phoneWindow.overrideUserInterfaceStyle, .light)

    dashboard.window.style = .light
    carPlayService.sessionConfiguration(configuration, contentStyleChanged: .dark)
    XCTAssertEqual(carPlayService.interfaceStyle(), .dark)
    XCTAssertEqual(phoneWindow.overrideUserInterfaceStyle, .dark)

    main.connect(to: carPlayService, interface: interface)
    let template = try XCTUnwrap(interface.rootTemplate as? CPMapTemplate)
    XCTAssertEqual(carPlayService.interfaceStyle(), .dark)
    dashboard.window.style = .dark
    carPlayService.sessionConfiguration(configuration, contentStyleChanged: .light)
    XCTAssertEqual(carPlayService.interfaceStyle(), .light)
    XCTAssertEqual(template.tripEstimateStyle, .light)
    carPlayService.sessionConfiguration(configuration, contentStyleChanged: .dark)
    XCTAssertEqual(carPlayService.interfaceStyle(), .dark)
    XCTAssertEqual(template.tripEstimateStyle, .dark)

    if #available(iOS 15.4, *) {
      let sceneDelegate = CarPlaySceneDelegate()
      sceneDelegate.contentStyleDidChange(.light)
      carPlayService.sessionConfiguration(configuration, contentStyleChanged: .dark)
      XCTAssertEqual(carPlayService.interfaceStyle(), .light)
      XCTAssertEqual(template.tripEstimateStyle, .light)
      sceneDelegate.contentStyleDidChange(.unspecified)
      XCTAssertEqual(carPlayService.interfaceStyle(), .dark)
      sceneDelegate.contentStyleDidChange(.light)
      carPlayService.templateWillAppear(template, animated: false)
      XCTAssertEqual(carPlayService.interfaceStyle(), .light)
    }

    carPlayService.destroy(window: main)
    XCTAssertEqual(carPlayService.interfaceStyle(), .dark)
    carPlayService.showOnPhone()
    XCTAssertEqual(carPlayService.interfaceStyle(), .unspecified)
    XCTAssertEqual(phoneWindow.overrideUserInterfaceStyle, originalStyle)
  }

  func testPhoneTrackWithoutCarDoesNotChangeTheNextMapSelection() throws {
    carPlayService.preservePhoneTrackSession()
    carPlayService.phoneTrackSessionDidEnd()
    let state = try XCTUnwrap(try Mirror(reflecting: XCTUnwrap(carPlayService)).children
      .first { $0.label == "mapState" }?.value as? CarPlayMapOwnershipState)
    let availability = CarPlayMapAvailability(isDeviceConnected: true, isDashboardConnected: true)
    XCTAssertEqual(state.desiredDisplay(for: availability), .dashboardCarPlay)
  }

  private func connectPhone() {
    carPlayService = .shared
    carPlayService.phoneSceneDidConnect()
  }

  private func makeMainWindow() throws -> CarPlayWindowStub {
    let main = CarPlayWindowStub(frame: CGRect(x: 0, y: 0, width: 800, height: 480))
    let controller = try XCTUnwrap(UIStoryboard.instance(.carPlay).instantiateInitialViewController())
    main.rootViewController = controller
    main.addSubview(controller.view)
    return main
  }

  func testCarPlayChangesRendererScaleOnlyWhenDisplayDensityChanges() throws {
    final class Window: UIWindow {
      var scale: CGFloat = 1
      override var traitCollection: UITraitCollection {
        UITraitCollection(traitsFrom: [super.traitCollection, UITraitCollection(displayScale: scale)])
      }
    }

    final class MapView: EAGLView {
      var ready = false
      var scales = [CGFloat]()
      override var graphicContextInitialized: Bool { ready }
      override func updateVisualScale(withContentScaleFactor scale: CGFloat) {
        scales.append(scale)
      }
    }

    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    let original = map.mapView
    let renderer = MapView(frame: .zero)
    map.mapView = renderer
    defer {
      CarPlayWindowScaleAdjuster.restorePhoneScale()
      map.mapView = original
    }

    let main = Window()
    let dashboard = Window()
    let phoneScale = UIScreen.main.nativeScale
    main.scale = phoneScale > 2.5 ? 2 : 3
    CarPlayWindowScaleAdjuster.applyCarPlayScale(main)
    CarPlayWindowScaleAdjuster.applyCarPlayScale(dashboard)
    XCTAssertTrue(renderer.scales.isEmpty)
    renderer.ready = true
    renderer.graphicContextDidInitializeHandler?()
    renderer.graphicContextDidInitializeHandler = nil
    XCTAssertEqual(renderer.scales, [1])

    CarPlayWindowScaleAdjuster.applyCarPlayScale(main)
    dashboard.scale = main.scale
    CarPlayWindowScaleAdjuster.applyCarPlayScale(dashboard)
    XCTAssertEqual(renderer.scales, [1, main.scale])
    CarPlayWindowScaleAdjuster.restorePhoneScale()
    XCTAssertEqual(renderer.scales, [1, main.scale, phoneScale])
  }

  private func followRequestsOnConnection(in mode: MWMMyPositionMode,
                                          then action: (DashboardStub) throws -> Void = { _ in }) throws -> Int {
    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    let previousMode = map.currentPositionMode
    let method = try XCTUnwrap(class_getClassMethod(FrameworkHelper.self, #selector(FrameworkHelper.switchMyPositionMode)))
    var switches = 0
    let block: @convention(block) (AnyObject) -> Void = { _ in switches += 1 }
    let replacement = imp_implementationWithBlock(block)
    let original = method_setImplementation(method, replacement)
    let dashboard = DashboardStub()
    connectPhone()
    defer {
      carPlayService.destroyDashboard(window: dashboard.window)
      method_setImplementation(method, original)
      imp_removeBlock(replacement)
      map.currentPositionMode = previousMode
    }

    map.currentPositionMode = mode
    dashboard.connect(to: carPlayService)
    try action(dashboard)
    return switches
  }

  func testCarPlayResumesFollowingOnlyOncePerConnection() throws {
    let count = try followRequestsOnConnection(in: .notFollow) { dashboard in
      carPlayService.processMyPositionStateModeEvent(.follow)
      carPlayService.processMyPositionStateModeEvent(.notFollow)
      dashboard.connect(to: carPlayService)
    }
    XCTAssertEqual(count, 1)
    XCTAssertEqual(try followRequestsOnConnection(in: .pendingPosition), 0)

    for mode in [MWMMyPositionMode.pendingPosition, .follow, .followAndRotate, .notFollowNoPosition] {
      let afterFix = try followRequestsOnConnection(in: mode) { _ in
        carPlayService.processMyPositionStateModeEvent(.notFollow)
      }
      XCTAssertEqual(afterFix, mode == .pendingPosition ? 1 : 0, "Initial mode: \(mode)")
    }
  }

  func testPendingColdLaunchLinkPreventsInitialFollow() throws {
    let url = try XCTUnwrap(URL(string: "om://map?ll=52.52,13.405"))
    DeepLinkHandler.shared.prepareForColdLaunch(url: url)
    defer { DeepLinkHandler.shared.reset() }
    XCTAssertEqual(try followRequestsOnConnection(in: .notFollow), 0)
  }

  func testActiveRoutePreventsInitialFollow() throws {
    let method = try XCTUnwrap(class_getClassMethod(MWMRouter.self, #selector(MWMRouter.isRoutingActive)))
    let active: @convention(block) (AnyObject) -> Bool = { _ in true }
    let replacement = imp_implementationWithBlock(active)
    let original = method_setImplementation(method, replacement)
    defer {
      method_setImplementation(method, original)
      imp_removeBlock(replacement)
    }
    XCTAssertEqual(try followRequestsOnConnection(in: .notFollow), 0)
  }

  func testManualMapChangesCancelPendingCarPlayFollow() throws {
    let map = try XCTUnwrap(MapViewController.shared())
    let template = CPMapTemplate()
    func check(_ action: () throws -> Void, line: UInt = #line) throws {
      let count = try followRequestsOnConnection(in: .pendingPosition) { _ in
        try action()
        carPlayService.processMyPositionStateModeEvent(.notFollow)
      }
      XCTAssertEqual(count, 0, line: line)
    }

    try check { carPlayService.mapTemplateDidShowPanningInterface(template) }
    try check {
      carPlayService.mapTemplate(template, didUpdatePanGestureWithTranslation: CGPoint(x: 10, y: 0), velocity: .zero)
    }
    for link in ["om://map?ll=52.52,13.405&n=Test", "om://search?query=cafe&cll=52.52,13.405&locale=en&map"] {
      defer {
        DeepLinkHandler.shared.reset()
        map.searchManager.close()
        map.dismissPlacePage()
      }
      let url = try XCTUnwrap(URL(string: link))
      try check { XCTAssertTrue(DeepLinkHandler.shared.applicationDidOpenUrl(url)) }
    }
  }

  func testCarPlayTakesRoutingOwnershipAfterStoppingAnEditedPhoneTrack() throws {
    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    MWMRouter.stopRouting()
    let previousType = MWMRouter.type()
    let category = try importBookmarkFixture(trackCount: 1)
    let trackId = try XCTUnwrap(BookmarksManager.shared().trackIds(forCategory: category.categoryId).first).uint64Value
    connectPhone()
    let window = try makeMainWindow()
    let interface = CarPlayInterfaceStub()
    defer {
      MWMRouter.stopRouting()
      carPlayService.destroy(window: window)
      BookmarksManager.shared().deleteCategory(category.categoryId)
      MWMRouter.setType(previousType)
    }
    window.connect(to: carPlayService, interface: interface)
    carPlayService.showOnPhone()
    carPlayService.processMyPositionStateModeEvent(.follow)
    let roadTemplate = try XCTUnwrap(interface.rootTemplate as? CPMapTemplate)
    XCTAssertFalse(roadTemplate.leadingNavigationBarButtons.isEmpty)
    FrameworkHelper.showTrack(trackId)
    XCTAssertEqual(MWMRouter.navigateTrack(trackId), .ok)
    waitForTrackPreview()
    carPlayService.openMainCarPlay()
    XCTAssertTrue(interface.rootTemplate === roadTemplate)
    XCTAssertTrue(roadTemplate.leadingNavigationBarButtons.isEmpty)
    XCTAssertFalse(carPlayService.isCarPlayRoutingActive)

    XCTAssertEqual(MWMRouter.updateFollowedTrackEntry(atDistance: 100), .ok)
    waitForTrackPreview()
    XCTAssertEqual(MWMRouter.setFollowTrackProfile(.pedestrian), .ok)
    waitForTrackPreview()
    XCTAssertFalse(carPlayService.isCarPlayRoutingActive)

    let router = CarPlayRouter()
    let start = MWMRoutePoint(cgPoint: .zero, title: "Start", subtitle: nil, type: .start, intermediateIndex: 0)
    let finish = MWMRoutePoint(cgPoint: CGPoint(x: 1, y: 1), title: "Finish", subtitle: nil, type: .finish, intermediateIndex: 0)
    let trip = router.createTrip(startPoint: start, endPoint: finish)
    let pushes = interface.pushes
    carPlayService.preparePreview(trips: [trip])
    XCTAssertEqual(interface.pushes, pushes)

    MWMRouter.stopRouting()
    XCTAssertTrue(carPlayService.isCarPlayRoutingActive)
    MWMRouter.stopRouting()
    XCTAssertTrue(carPlayService.isCarPlayRoutingActive)
    carPlayService.preparePreview(trips: [trip])
    XCTAssertEqual(interface.pushes, pushes + 1)
  }

  func testSavedTrackStartsAtEitherEndpointWithoutASelectionAndRejectsStaleRows() throws {
    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    MWMRouter.stopRouting()
    defer { MWMRouter.stopRouting() }
    let category = try importBookmarkFixture(bookmarkCount: 0, trackCount: 1)
    let id = try XCTUnwrap(category.tracks.first).trackId
    let start = try XCTUnwrap(MWMRouter.trackEndpoint(id, reverse: false))
    let finish = try XCTUnwrap(MWMRouter.trackEndpoint(id, reverse: true))
    XCTAssertEqual(start.latitude, 0, accuracy: 0.00001)
    XCTAssertEqual(finish.latitude, 0.01, accuracy: 0.00001)
    XCTAssertNotNil(MWMRouter.trackStatistics(id))
    for reverse in [false, true] {
      XCTAssertEqual(MWMRouter.navigateVehicleTrack(id, reverse: reverse), .ok)
      waitForTrackPreview()
      XCTAssertEqual(MWMRouter.renderType(), .vehicle)
      XCTAssertEqual(MWMRouter.followedTrackInfo()?.isReversed, reverse)
      XCTAssertEqual(MWMRouter.navigateVehicleTrack(id, reverse: !reverse), .busy)
      MWMRouter.stopRouting()
    }
    BookmarksManager.shared().deleteTrack(id)
    XCTAssertNil(MWMRouter.trackEndpoint(id, reverse: false))
    XCTAssertNil(MWMRouter.trackStatistics(id))
    XCTAssertEqual(MWMRouter.navigateVehicleTrack(id, reverse: true), .noTrack)
    XCTAssertFalse(MWMRouter.hasTrackNavigationSession())
  }

  func testCarPlayVehicleTrackKeepsContoursAcrossDayNightAndRestoresPhoneLayers() throws {
    let map = try XCTUnwrap(MapViewController.shared())
    map.loadViewIfNeeded()
    MWMRouter.stopRouting()
    let previousType = MWMRouter.type()
    let previousOutdoor = MapOverlayManager.outdoorEnabled()
    let previousTerrain = MapOverlayManager.isoLinesEnabled()
    let category = try importBookmarkFixture(trackCount: 1)
    let trackId = try XCTUnwrap(BookmarksManager.shared().trackIds(forCategory: category.categoryId).first).uint64Value
    connectPhone()
    let window = try makeMainWindow()
    let interface = CarPlayInterfaceStub()
    defer {
      MWMRouter.stopRouting()
      carPlayService.destroy(window: window)
      MWMRouter.setType(previousType)
      MapOverlayManager.setOutdoorEnabled(previousOutdoor)
      MapOverlayManager.setIsoLinesEnabled(previousTerrain)
    }

    window.connect(to: carPlayService, interface: interface)
    carPlayService.showOnPhone()
    MapOverlayManager.setOutdoorEnabled(true)
    MapOverlayManager.setIsoLinesEnabled(false)
    FrameworkHelper.showTrack(trackId)
    XCTAssertEqual(MWMRouter.navigateTrack(trackId), .ok)
    waitForTrackPreview()
    XCTAssertEqual(MWMRouter.setFollowTrackProfile(.vehicle), .ok)
    waitForTrackPreview()

    carPlayService.openMainCarPlay()
    for style in [UIUserInterfaceStyle.dark, .light] {
      carPlayService.mainMapStyleDidChange(style)
      XCTAssertEqual(MWMRouter.renderType(), .vehicle)
      XCTAssertTrue(MapOverlayManager.outdoorEnabled())
      XCTAssertTrue(MapOverlayManager.isoLinesEnabled())
    }
    carPlayService.showOnPhone()
    XCTAssertFalse(MapOverlayManager.isoLinesEnabled())
    XCTAssertTrue(MapOverlayManager.outdoorEnabled())
    carPlayService.openMainCarPlay()
    XCTAssertTrue(MapOverlayManager.isoLinesEnabled())
    MWMRouter.stopRouting()
    XCTAssertFalse(MapOverlayManager.isoLinesEnabled())
    XCTAssertTrue(MapOverlayManager.outdoorEnabled())
  }

  func testCarPlayTerrainOverrideKeepsAnEnabledPreference() {
    let previousTerrain = MapOverlayManager.isoLinesEnabled()
    defer { MapOverlayManager.setIsoLinesEnabled(previousTerrain) }
    MapOverlayManager.setIsoLinesEnabled(true)
    MapOverlayManager.setCarPlayTrackTerrainActive(true)
    MapOverlayManager.setCarPlayTrackTerrainActive(false)
    XCTAssertTrue(MapOverlayManager.isoLinesEnabled())
  }

  private func waitForTrackPreview() {
    let ready = XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in
      MWMRouter.hasTrackNavigationSession() && MWMRouter.isRouteBuilt()
    }, object: nil)
    wait(for: [ready], timeout: 5)
  }

  func testPhoneOwnedTrackNeverShowsACarSpeedSnapshot() throws {
    let onRoute = try XCTUnwrap(class_getClassMethod(MWMRouter.self, #selector(MWMRouter.isOnRoute)))
    let routeInfo = try XCTUnwrap(class_getInstanceMethod(RoutingManager.self, NSSelectorFromString("routeInfo")))
    let info = RouteInfo(timeToTarget: 60, targetDistance: 100, targetUnitsIndex: 0,
                         distanceToTurn: 100, turnUnitsIndex: 0, currentStreetName: "", streetName: "",
                         nextStreetName: "", turnDirection: .none, nextTurnDirection: .none,
                         turnImageName: nil, nextTurnImageName: nil, speedMps: 15, speedLimitMps: 20,
                         roundExitNumber: 0, isLeftHandTraffic: false)
    let onRouteBlock: @convention(block) (AnyObject) -> Bool = { _ in true }
    let infoBlock: @convention(block) (AnyObject) -> RouteInfo? = { _ in info }
    let replacementOnRoute = imp_implementationWithBlock(onRouteBlock)
    let replacementInfo = imp_implementationWithBlock(infoBlock)
    let originalOnRoute = method_setImplementation(onRoute, replacementOnRoute)
    let originalInfo = method_setImplementation(routeInfo, replacementInfo)
    defer {
      method_setImplementation(onRoute, originalOnRoute)
      method_setImplementation(routeInfo, originalInfo)
      imp_removeBlock(replacementOnRoute)
      imp_removeBlock(replacementInfo)
    }
    try withPhoneTrackSession { _, _ in
      let window = try XCTUnwrap(Mirror(reflecting: carPlayService!).children
        .first { $0.label == "window" }?.value as? CPWindow)
      let controller = try XCTUnwrap(window.rootViewController as? CarPlayMapViewController)
      let speed = try XCTUnwrap(controller.value(forKey: "speedInfoView") as? UIView)
      XCTAssertTrue(speed.isHidden)
      carPlayService.showOnPhone()
      carPlayService.openMainCarPlay()
      XCTAssertTrue(speed.isHidden)
    }
  }

  func testTripEstimatesPreserveRawSeconds() {
    let cases: [TimeInterval] = [0, 20.75, 1665, 94485, 2_147_483_647]
    for seconds in cases {
      let routeInfo = RouteInfo(timeToTarget: seconds,
                                targetDistance: 25.2,
                                targetUnitsIndex: 1, // km
                                distanceToTurn: 0.5,
                                turnUnitsIndex: 0, // m
                                currentStreetName: "Bahdanoviča Street",
                                streetName: "Niamiha",
                                nextStreetName: "Internacyjanalnaja Street",
                                turnDirection: .left,
                                nextTurnDirection: .right,
                                turnImageName: nil,
                                nextTurnImageName: nil,
                                speedMps: 40.5,
                                speedLimitMps: 60,
                                roundExitNumber: 0,
                                isLeftHandTraffic: false)
      let estimates = routeInfo.tripTravelEstimates

      XCTAssertEqual(estimates.distanceRemaining, Measurement<UnitLength>(value: 25.2, unit: .kilometers))
      XCTAssertEqual(estimates.timeRemaining, seconds, "\(seconds) seconds")
      XCTAssertEqual(routeInfo.timeToTarget, seconds)
    }
  }

  func testStaleBookmarkSelectionCompletesOnce() throws {
    let category = try importBookmarkFixture()
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarks(category: category))
    let item = try XCTUnwrap(template.sections.first?.items.first as? CPListItem)
    let info = try XCTUnwrap(item.userInfo as? ListItemInfo)
    let metadata = try XCTUnwrap(info.metadata as? BookmarkInfo)
    let bookmarkManager = BookmarksManager.shared()
    XCTAssertTrue(bookmarkManager.hasBookmark(metadata.bookmarkId))

    bookmarkManager.deleteCategory(category.categoryId)
    XCTAssertFalse(bookmarkManager.hasBookmark(metadata.bookmarkId))
    var completionCount = 0

    carPlayService.handleListItemSelection(item) { completionCount += 1 }

    XCTAssertEqual(completionCount, 1)
  }

  func testStaleCategorySelectionCompletesOnce() throws {
    let category = try importBookmarkFixture()
    let item = try categoryListItem(for: category)
    let bookmarkManager = BookmarksManager.shared()
    XCTAssertTrue(bookmarkManager.hasCategory(category.categoryId))

    bookmarkManager.deleteCategory(category.categoryId)
    XCTAssertFalse(bookmarkManager.hasCategory(category.categoryId))
    var completionCount = 0

    carPlayService.handleListItemSelection(item) { completionCount += 1 }

    XCTAssertEqual(completionCount, 1)
  }

  func testLiveBookmarkSelectionCompletesOnce() throws {
    let category = try importBookmarkFixture()
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarks(category: category))
    let item = try XCTUnwrap(template.sections.first?.items.first as? CPListItem)
    var completionCount = 0

    carPlayService.handleListItemSelection(item) { completionCount += 1 }

    XCTAssertEqual(completionCount, 1)
  }

  func testLiveCategorySelectionReadsTheCategoryBeforeCompleting() throws {
    let fixture = try importBookmarkFixture()
    let category = BookmarkGroupSpy(categoryId: fixture.categoryId, bookmarksManager: BookmarksManager.shared())
    let item = try categoryListItem(for: fixture)
    item.userInfo = ListItemInfo(type: CPConstants.ListItemType.bookmarkLists,
                                 metadata: CategoryInfo(category: category))
    var completionCount = 0

    carPlayService.handleListItemSelection(item) {
      completionCount += 1
      XCTAssertEqual(category.titleReadCount, 1)
    }

    XCTAssertEqual(completionCount, 1)
  }

  func testBookmarkSnapshotsRespectTheDisplayLimit() throws {
    let category = try importBookmarkFixture(bookmarkCount: 3)
    let manager = BookmarksManager.shared()
    let bookmarkIds = manager.bookmarkIds(forCategory: category.categoryId).map(\.uint64Value)
    XCTAssertEqual(bookmarkIds.count, 3)
    for limit in [0, 2, 3, 4] {
      let snapshots = manager.bookmarks(forCategory: category.categoryId, limit: limit)
      let expectedIds = Array(bookmarkIds.prefix(limit))
      XCTAssertEqual(snapshots.map(\.bookmarkId), expectedIds, "limit=\(limit)")
    }
    manager.deleteCategory(category.categoryId)
    XCTAssertTrue(manager.bookmarks(forCategory: category.categoryId, limit: 2).isEmpty)
  }

  func testBookmarkImportRefreshesCategoryRows() throws {
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarkLists)
    bookmarkListObserver = CarPlayBookmarkListObserver(templates: { [template] }, popTo: { _ in
      XCTFail("Importing bookmarks must not request a return to a parent template.")
    })

    let category = try importBookmarkFixture()
    waitForBookmarkRefresh()

    let item = try categoryListItem(for: category, in: template)
    XCTAssertEqual(item.text, category.title)
    XCTAssertEqual(item.detailText, category.placesCountTitle())
  }

  func testBookmarkDeletionsRefreshRowsAndCategoryCountOncePerBatch() throws {
    let category = try importBookmarkFixture(bookmarkCount: 3)
    let parent = ListTemplateBuilder.buildListTemplate(for: .bookmarkLists)
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarks(category: category))
    let previousCount = try categoryListItem(for: category, in: parent).detailText
    var refreshCount = 0
    bookmarkListObserver = CarPlayBookmarkListObserver(templates: {
      refreshCount += 1
      return [parent, template]
    }, popTo: { _ in
      XCTFail("Deleting bookmarks from an existing category must not request a return to its parent.")
    })
    let manager = BookmarksManager.shared()
    let ids = manager.bookmarkIds(forCategory: category.categoryId)

    manager.deleteBookmark(ids[0].uint64Value)
    manager.deleteBookmark(ids[1].uint64Value)
    waitForBookmarkRefresh()

    let rows = template.sections.flatMap(\.items).compactMap { $0 as? CPListItem }
    let metadata = try XCTUnwrap((rows.first?.userInfo as? ListItemInfo)?.metadata as? BookmarkInfo)
    XCTAssertEqual(refreshCount, 1)
    XCTAssertEqual(rows.count, 1)
    XCTAssertEqual(metadata.bookmarkId, ids[2].uint64Value)
    let count = try categoryListItem(for: category, in: parent).detailText
    XCTAssertNotEqual(count, previousCount)
    XCTAssertEqual(count, category.placesCountTitle())

    manager.deleteBookmark(ids[2].uint64Value)
    waitForBookmarkRefresh()

    XCTAssertEqual(refreshCount, 2)
    XCTAssertTrue(template.sections.flatMap(\.items).isEmpty)
    XCTAssertFalse(parent.sections.flatMap(\.items).contains { $0.text == category.title })
  }

  func testDeletedBookmarkCategoryRequestsReturnToParentAndRefreshesIt() throws {
    let category = try importBookmarkFixture()
    let parent = ListTemplateBuilder.buildListTemplate(for: .bookmarkLists)
    let item = try categoryListItem(for: category, in: parent)
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarks(category: category))
    var popTarget: CPTemplate?
    bookmarkListObserver = CarPlayBookmarkListObserver(templates: { [parent, template] }, popTo: { popTarget = $0 })

    BookmarksManager.shared().deleteCategory(category.categoryId)
    waitForBookmarkRefresh()

    XCTAssertTrue(popTarget === parent)
    XCTAssertFalse(parent.sections.flatMap(\.items).contains { $0.text == item.text })
    XCTAssertTrue(template.sections.flatMap(\.items).isEmpty)
  }

  func testBookmarkReloadRefreshesExistingRowsCategoryNameAndCount() throws {
    let category = try importBookmarkFixture(bookmarkCount: 3)
    let renamed = "Renamed \(category.title)"
    let parent = ListTemplateBuilder.buildListTemplate(for: .bookmarkLists)
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarks(category: category))
    let staleItem = try XCTUnwrap(template.sections.first?.items.first as? CPListItem)
    let staleInfo = try XCTUnwrap(staleItem.userInfo as? ListItemInfo)
    let staleMetadata = try XCTUnwrap(staleInfo.metadata as? BookmarkInfo)
    let previousCount = try categoryListItem(for: category, in: parent).detailText
    bookmarkListObserver = CarPlayBookmarkListObserver(templates: { [parent, template] }, popTo: { _ in
      XCTFail("Reloading an existing category must not request a return to its parent.")
    })
    let directory = FileManager.default.urls(for: .documentDirectory, in: .userDomainMask)[0]
      .appendingPathComponent("bookmarks", isDirectory: true)
    let url = try XCTUnwrap(FileManager.default.contentsOfDirectory(at: directory, includingPropertiesForKeys: nil)
      .first { $0.deletingPathExtension().lastPathComponent == category.title })
    let kml = """
    <?xml version="1.0" encoding="UTF-8"?>
    <kml xmlns="http://www.opengis.net/kml/2.2"><Document><name>\(renamed)</name>
      <Placemark><name>Replacement 0</name><Point><coordinates>1,1</coordinates></Point></Placemark>
      <Placemark><name>Replacement 1</name><Point><coordinates>2,2</coordinates></Point></Placemark>
    </Document></kml>
    """
    try kml.write(to: url, atomically: true, encoding: .utf8)
    let manager = BookmarksManager.shared()
    waitForBookmarkLoad { manager.reloadCategory(atFilePath: url.path) }
    waitForBookmarkRefresh()

    XCTAssertTrue(manager.hasCategory(category.categoryId))
    XCTAssertEqual(category.title, renamed)
    XCTAssertEqual(template.sections.flatMap(\.items).compactMap(\.text).sorted(), ["Replacement 0", "Replacement 1"])
    XCTAssertEqual(manager.getCategoryMarksCount(category.categoryId), 2)
    let count = try categoryListItem(for: category, in: parent).detailText
    XCTAssertNotEqual(count, previousCount)
    XCTAssertEqual(count, category.placesCountTitle())
    XCTAssertFalse(manager.hasBookmark(staleMetadata.bookmarkId))
    var completionCount = 0
    carPlayService.handleListItemSelection(staleItem) { completionCount += 1 }
    XCTAssertEqual(completionCount, 1)
  }

  func testEndingBookmarkObservationCancelsQueuedRefresh() throws {
    let category = try importBookmarkFixture(bookmarkCount: 3)
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarks(category: category))
    var refreshCount = 0
    bookmarkListObserver = CarPlayBookmarkListObserver(templates: {
      refreshCount += 1
      return [template]
    }, popTo: { _ in
      XCTFail("An invalidated observer must not request a return to a parent template.")
    })
    let manager = BookmarksManager.shared()
    let ids = manager.bookmarkIds(forCategory: category.categoryId)

    manager.deleteBookmark(ids[0].uint64Value)
    bookmarkListObserver?.invalidate()
    manager.deleteBookmark(ids[1].uint64Value)
    waitForBookmarkRefresh()

    XCTAssertEqual(refreshCount, 0)
    XCTAssertEqual(template.sections.flatMap(\.items).count, 3)
  }

  func testBookmarkRefreshUsesTheCurrentTemplateStack() throws {
    let category = try importBookmarkFixture(bookmarkCount: 2)
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarks(category: category))
    let replacement = ListTemplateBuilder.buildListTemplate(for: .bookmarks(category: category))
    var templates: [CPTemplate] = [template]
    bookmarkListObserver = CarPlayBookmarkListObserver(templates: { templates }, popTo: { _ in
      XCTFail("Deleting a bookmark from an existing category must not request a return to its parent.")
    })
    let manager = BookmarksManager.shared()
    let ids = manager.bookmarkIds(forCategory: category.categoryId)

    manager.deleteBookmark(ids[0].uint64Value)
    templates = [replacement]
    waitForBookmarkRefresh()

    XCTAssertEqual(template.sections.flatMap(\.items).count, 2)
    XCTAssertEqual(replacement.sections.flatMap(\.items).count, 1)
  }

  private func waitForBookmarkRefresh() {
    let refreshed = expectation(description: "Queued bookmark refresh finished")
    DispatchQueue.main.async { refreshed.fulfill() }
    wait(for: [refreshed], timeout: 5)
  }

  private func waitForBookmarkLoad(_ startLoading: () -> Void) {
    let loaded = expectation(description: "Bookmark file loaded")
    let observer = BookmarksLoadObserver()
    observer.onFinished = { loaded.fulfill() }
    let manager = BookmarksManager.shared()
    manager.add(observer)
    defer { manager.remove(observer) }
    startLoading()
    wait(for: [loaded], timeout: 5)
  }

  func testCategoryRenameRefreshesTheOpenListInPlace() throws {
    let category = try importBookmarkFixture()
    let parent = ListTemplateBuilder.buildListTemplate(for: .bookmarkLists)
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarks(category: category))
    var refreshCount = 0
    bookmarkListObserver = CarPlayBookmarkListObserver(templates: {
      refreshCount += 1
      return [parent, template]
    }, popTo: { _ in
      XCTFail("Renaming a category must not request a return to a parent template.")
    })
    let renamed = "Renamed \(category.title)"

    BookmarksManager.shared().setCategory(category.categoryId, name: renamed)
    waitForBookmarkRefresh()

    XCTAssertEqual(refreshCount, 1)
    XCTAssertEqual(category.title, renamed)
  }

  func testBookmarkRenameRefreshesTheOpenList() throws {
    let category = try importBookmarkFixture()
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarks(category: category))
    var refreshCount = 0
    bookmarkListObserver = CarPlayBookmarkListObserver(templates: {
      refreshCount += 1
      return [template]
    }, popTo: { _ in
      XCTFail("Renaming a bookmark must not request a return to a parent template.")
    })
    let manager = BookmarksManager.shared()
    let bookmark = manager.bookmark(withId: manager.bookmarkIds(forCategory: category.categoryId)[0].uint64Value)

    // Keep the color: a changed one becomes the default for new bookmarks.
    manager.updateBookmark(bookmark.bookmarkId, setGroupId: category.categoryId, title: "Renamed bookmark",
                           color: bookmark.bookmarkColor, description: "")
    waitForBookmarkRefresh()

    XCTAssertEqual(refreshCount, 1)
    XCTAssertEqual(manager.bookmark(withId: bookmark.bookmarkId).bookmarkName, "Renamed bookmark")
  }

  func testMovingBookmarkRefreshesBothCategoryCounts() throws {
    let source = try importBookmarkFixture(bookmarkCount: 2)
    let destination = try importBookmarkFixture()
    let parent = ListTemplateBuilder.buildListTemplate(for: .bookmarkLists)
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarks(category: source))
    var refreshCount = 0
    bookmarkListObserver = CarPlayBookmarkListObserver(templates: {
      refreshCount += 1
      return [parent, template]
    }, popTo: { _ in
      XCTFail("Moving a bookmark between existing categories must not request a return to a parent template.")
    })
    let manager = BookmarksManager.shared()
    let bookmarkId = manager.bookmarkIds(forCategory: source.categoryId)[0]

    manager.move(bookmarks: [bookmarkId], tracks: [], areas: [], toGroupId: destination.categoryId)
    waitForBookmarkRefresh()

    XCTAssertEqual(refreshCount, 1)
    XCTAssertEqual(source.bookmarksCount, 1)
    XCTAssertEqual(destination.bookmarksCount, 2)
  }

  func testTrackDeletionRefreshesCategoryCounts() throws {
    let category = try importBookmarkFixture(trackCount: 1)
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarkLists)
    var refreshCount = 0
    bookmarkListObserver = CarPlayBookmarkListObserver(templates: {
      refreshCount += 1
      return [template]
    }, popTo: { _ in
      XCTFail("Deleting a track from an existing category must not request a return to its parent.")
    })
    let manager = BookmarksManager.shared()
    let trackId = try XCTUnwrap(manager.trackIds(forCategory: category.categoryId).first)
    XCTAssertEqual(category.trackCount, 1)

    manager.deleteTrack(trackId.uint64Value)
    waitForBookmarkRefresh()

    XCTAssertEqual(refreshCount, 1)
    XCTAssertEqual(category.trackCount, 0)
  }

  func testBookmarkImportBatchRefreshesOnce() throws {
    let manager = BookmarksManager.shared()
    let prefix = "CarPlayBatch-\(UUID().uuidString)"
    let urls = try (0 ..< 2).map { index -> URL in
      let name = "\(prefix)-\(index)"
      let url = FileManager.default.temporaryDirectory.appendingPathComponent(name).appendingPathExtension("kml")
      let kml = """
      <?xml version="1.0"?><kml xmlns="http://www.opengis.net/kml/2.2"><Document>
      <name>\(name)</name><Placemark><Point><coordinates>0,0</coordinates></Point></Placemark>
      </Document></kml>
      """
      try kml.write(to: url, atomically: true, encoding: .utf8)
      return url
    }
    addTeardownBlock {
      for category in manager.sortedUserCategories() where category.title.hasPrefix(prefix) {
        manager.deleteCategory(category.categoryId)
      }
      manager.deleteRecentlyDeletedCategory(at: manager.getRecentlyDeletedCategories()
        .filter { $0.fileURL.lastPathComponent.hasPrefix(prefix) }.map(\.fileURL))
      for url in urls {
        try FileManager.default.removeItem(at: url)
      }
    }
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarkLists)
    var refreshCount = 0
    bookmarkListObserver = CarPlayBookmarkListObserver(templates: {
      refreshCount += 1
      return [template]
    }, popTo: { _ in
      XCTFail("Importing bookmarks must not request a return to a parent template.")
    })
    let imported = expectation(description: "Both bookmark files imported")
    let observer = BookmarksLoadObserver()
    var queuedSecondFile = false
    // File success arrives while loading is active, so the next file joins the same batch.
    observer.onFileLoaded = {
      guard !queuedSecondFile else { return }
      queuedSecondFile = true
      manager.loadBookmarkFile(urls[1])
    }
    observer.onFinished = { imported.fulfill() }
    manager.add(observer)
    defer { manager.remove(observer) }

    manager.loadBookmarkFile(urls[0])
    wait(for: [imported], timeout: 5)
    waitForBookmarkRefresh()

    XCTAssertEqual(refreshCount, 1)
    XCTAssertEqual(manager.sortedUserCategories().filter { $0.title.hasPrefix(prefix) }.count, 2)
  }

  private func importBookmarkFixture(bookmarkCount: Int = 1, trackCount: Int = 0) throws -> BookmarkGroup {
    let bookmarkManager = BookmarksManager.shared()
    let name = "CarPlayTests-\(UUID().uuidString)"
    let url = FileManager.default.temporaryDirectory.appendingPathComponent(name).appendingPathExtension("kml")
    let placemarks = (0 ..< bookmarkCount).map { index in
      """
      <Placemark>
        <name>CarPlay bookmark \(index)</name>
        <Point><coordinates>0,0</coordinates></Point>
      </Placemark>
      """
    }.joined(separator: "\n")
    let tracks = (0 ..< trackCount).map { index in
      """
      <Placemark><name>CarPlay track \(index)</name>
        <LineString><coordinates>0,0 0.01,0.01</coordinates></LineString>
      </Placemark>
      """
    }.joined(separator: "\n")
    let kml = """
    <?xml version="1.0" encoding="UTF-8"?>
    <kml xmlns="http://www.opengis.net/kml/2.2">
      <Document>
        <name>\(name)</name>
        \(placemarks)
        \(tracks)
      </Document>
    </kml>
    """
    try kml.write(to: url, atomically: true, encoding: .utf8)
    addTeardownBlock { try FileManager.default.removeItem(at: url) }

    waitForBookmarkLoad { bookmarkManager.loadBookmarkFile(url) }

    let category = try XCTUnwrap(bookmarkManager.sortedUserCategories().first { $0.title == name })
    let categoryId = category.categoryId
    addTeardownBlock {
      if bookmarkManager.hasCategory(categoryId) {
        bookmarkManager.deleteCategory(categoryId)
      }
      let trashedURLs = bookmarkManager.getRecentlyDeletedCategories()
        .filter { $0.fileURL.lastPathComponent.hasPrefix(name) }
        .map(\.fileURL)
      bookmarkManager.deleteRecentlyDeletedCategory(at: trashedURLs)
    }
    return category
  }

  private func categoryListItem(for category: BookmarkGroup) throws -> CPListItem {
    let template = ListTemplateBuilder.buildListTemplate(for: .bookmarkLists)
    return try categoryListItem(for: category, in: template)
  }

  private func categoryListItem(for category: BookmarkGroup, in template: CPListTemplate) throws -> CPListItem {
    try XCTUnwrap(template.sections.flatMap(\.items).compactMap { $0 as? CPListItem }.first { item in
      guard let info = item.userInfo as? ListItemInfo,
            let metadata = info.metadata as? CategoryInfo else { return false }
      return metadata.category.categoryId == category.categoryId
    })
  }

  private final class BookmarksLoadObserver: NSObject, BookmarksObserver {
    var onFinished: (() -> Void)?
    var onFileLoaded: (() -> Void)?

    func onBookmarksLoadFinished() { onFinished?() }
    func onBookmarksFileLoadSuccess() { onFileLoaded?() }
  }

  private final class BookmarkGroupSpy: BookmarkGroup {
    var titleReadCount = 0

    override var title: String {
      titleReadCount += 1
      return super.title
    }
  }

  func testEmptySearchCompletesImmediately() {
    let searchService = CarPlaySearchService()
    var completionCount = 0

    searchService.searchText("", forInputLocale: "en") { results in
      XCTAssertEqual(results?.isEmpty, true)
      completionCount += 1
    }

    XCTAssertEqual(completionCount, 1)
  }

  func testSupersededSearchIsCompletedWithoutResults() {
    let searchService = CarPlaySearchService()
    var completionCount = 0

    searchService.searchText("query", forInputLocale: "en") { results in
      XCTAssertNil(results, "A superseded request must be distinguishable from an empty result set.")
      completionCount += 1
    }
    searchService.searchText("", forInputLocale: "en") { _ in }

    XCTAssertEqual(completionCount, 1, "A superseded request must still be completed.")
  }

  /// MWMSearch is shared with the phone UI: its newer query cancels a CarPlay request and completes with
  /// results of its own.
  func testSearchReplacedByAnotherQueryIsCompletedWithoutResults() {
    let searchService = CarPlaySearchService()
    var completionCount = 0

    searchService.searchText("query", forInputLocale: "en") { results in
      XCTAssertNil(results, "Results of another query must not be reported.")
      completionCount += 1
    }
    Search.searchQuery(SearchQuery("another query", source: .typedText))
    (searchService as? MWMSearchObserver)?.onSearchCompleted?()

    XCTAssertEqual(completionCount, 1)
  }

  /// `MWMSearch` reports completion only for everywhere-searches, so a CarPlay request must switch
  /// the shared mode; the phone UI leaves it at viewport, where the handler would never run.
  func testSearchSwitchesSharedModeToEverywhere() {
    Search.setSearchMode(.viewport)
    let searchService = CarPlaySearchService()

    searchService.searchText("query", forInputLocale: "en") { _ in }

    XCTAssertEqual(Search.searchMode(), .everywhere)
  }

  /// A debug command starts no search, even when it reports results. Counting it as a running search would
  /// either leave it running forever or finish a search that never started, and completion of every later
  /// search, CarPlay requests included, depends on that count.
  func testDebugCommandsAreNotCountedAsRunningSearches() {
    let observer = SearchObserverSpy()
    Search.add(observer)
    defer { Search.remove(observer) }

    var reportedBatches = 0
    let statusReported = expectation(description: "The status command reports its result with an end marker")
    observer.onResultsUpdated = {
      guard Search.resultsCount() > 0 else { return }
      reportedBatches += 1
      if reportedBatches == 2 {
        statusReported.fulfill()
      }
    }

    // Reports the map download server twice, the second time with an end marker.
    XCTAssertFalse(Search.searchQuery(SearchQuery("?map-download-server", source: .typedText)))
    wait(for: [statusReported], timeout: 5)

    XCTAssertEqual(observer.startedCount, 0)
    XCTAssertEqual(observer.completedCount, 0)
  }

  /// Nothing reports the completion of a debug command, which starts no search, so CarPlay completes it at once.
  func testDebugCommandSearchCompletesImmediately() {
    let searchService = CarPlaySearchService()
    var completionCount = 0

    searchService.searchText("?map-download-server", forInputLocale: "en") { results in
      XCTAssertEqual(results?.isEmpty, true, "A debug command is not a superseded request.")
      completionCount += 1
    }

    XCTAssertEqual(completionCount, 1)
  }

  private final class SearchObserverSpy: NSObject, MWMSearchObserver {
    var startedCount = 0
    var completedCount = 0
    var onResultsUpdated: (() -> Void)?

    func onSearchStarted() { startedCount += 1 }
    func onSearchCompleted() { completedCount += 1 }
    func onSearchResultsUpdated() { onResultsUpdated?() }
  }

  func testCarPlayCameraDefaultsToHeadingUpAndRemembersNorthUpAcrossDisconnects() throws {
    let key = "DirtRoam.CarPlay.northUp"
    let previous = UserDefaults.standard.object(forKey: key)
    var calls: [(northUp: Bool, recenter: Bool)] = []
    let method = try XCTUnwrap(class_getClassMethod(FrameworkHelper.self, #selector(FrameworkHelper.setCarPlayNorthUp(_:recenter:))))
    let block: @convention(block) (AnyObject, Bool, Bool) -> Void = { _, north, recenter in
      calls.append((north, recenter))
    }
    let replacement = imp_implementationWithBlock(block)
    let original = method_setImplementation(method, replacement)
    defer {
      method_setImplementation(method, original)
      imp_removeBlock(replacement)
      UserDefaults.standard.set(previous, forKey: key)
    }
    UserDefaults.standard.removeObject(forKey: key)
    XCTAssertFalse(CarPlayMapOrientation.isNorthUp)
    CarPlayMapOrientation.apply()
    CarPlayMapOrientation.toggle()
    CarPlayMapOrientation.clear()
    XCTAssertTrue(CarPlayMapOrientation.isNorthUp)
    CarPlayMapOrientation.apply()
    CarPlayMapOrientation.recenter()
    CarPlayMapOrientation.toggle()
    XCTAssertFalse(CarPlayMapOrientation.isNorthUp)
    XCTAssertEqual(calls.map { $0.northUp }, [false, true, true, true, false])
    XCTAssertEqual(calls.map { $0.recenter }, [false, true, false, true, true])
  }

  func testEveryMapButtonHasAFocusedImage() {
    let template = CPMapTemplate()

    func assertMapButtonsAreComplete(_ context: String) {
      XCTAssertFalse(template.mapButtons.isEmpty, context)
      for button in template.mapButtons {
        XCTAssertNotNil(button.image, context)
        XCTAssertNotNil(button.focusedImage, context)
      }
    }

    for positionMode in [MWMMyPositionMode.follow, .followAndRotate, .notFollow, .pendingPosition, .notFollowNoPosition] {
      MapTemplateBuilder.setupMapButtons(template, positionMode: positionMode)
      XCTAssertEqual(template.mapButtons.count, 4)
      assertMapButtonsAreComplete("position mode \(positionMode.rawValue)")
    }
    MapTemplateBuilder.configurePanUI(template)
    XCTAssertEqual(template.mapButtons.count, 2)
    assertMapButtonsAreComplete("panning interface")
  }

  /// CarPlay sends a focused image only in the variant it is given, so it must be resolved for the car's traits.
  func testFocusedImageFollowsTheCarTraits() {
    /// The traits of a CarPlay window, whose idiom the universal artwork must still match.
    func carTraits(_ style: UIUserInterfaceStyle) -> UITraitCollection {
      UITraitCollection(traitsFrom: [.current,
                                     UITraitCollection(userInterfaceIdiom: .carPlay),
                                     UITraitCollection(userInterfaceStyle: style)])
    }
    let light = MapTemplateBuilder.resolveFocusedImage(.btnCarplayZoomInFocused, for: carTraits(.light))
    let dark = MapTemplateBuilder.resolveFocusedImage(.btnCarplayZoomInFocused, for: carTraits(.dark))

    XCTAssertEqual(light.traitCollection.userInterfaceStyle, .light)
    XCTAssertEqual(dark.traitCollection.userInterfaceStyle, .dark)
    XCTAssertNotEqual(light.pngData(), dark.pngData())
    XCTAssertEqual(dark.renderingMode, .alwaysOriginal)
  }

  /// A pan button moves the viewport, so the map moves the opposite way.
  /// FrameworkHelper.moveMap uses an upward-positive vertical axis, unlike UIKit.
  func testPanDirectionOffset() {
    let step: CGFloat = 0.25
    // Direction, and the expected offset in `step` units.
    let expected: [(CPMapTemplate.PanDirection, CGFloat, CGFloat)] = [
      ([], 0, 0),
      ([.left], 1, 0),
      ([.right], -1, 0),
      ([.up], 0, -1),
      ([.down], 0, 1),
      ([.left, .right], 0, 0),
      ([.up, .down], 0, 0),
      ([.left, .up], 1, -1),
      ([.left, .down], 1, 1),
      ([.right, .up], -1, -1),
      ([.right, .down], -1, 1),
      ([.left, .right, .up], 0, -1),
      ([.left, .right, .down], 0, 1),
      ([.left, .up, .down], 1, 0),
      ([.right, .up, .down], -1, 0),
      ([.left, .right, .up, .down], 0, 0),
    ]

    for (direction, horizontal, vertical) in expected {
      XCTAssertEqual(direction.offset(step: step),
                     UIOffset(horizontal: horizontal * step, vertical: vertical * step),
                     "direction \(direction.rawValue)")
    }
  }
}

/// A message-level stand-in for the connected CarPlay interface controller.
private final class CarPlayInterfaceStub: NSObject {
  @objc weak var delegate: CPInterfaceControllerDelegate?
  @objc var templates: [CPTemplate] = []
  @objc var rootTemplate: CPTemplate? { templates.first }
  @objc var topTemplate: CPTemplate? { templates.last }
  @objc var presentedTemplate: CPTemplate?
  var rootChanges = 0
  var pushes = 0

  @objc func setRootTemplate(_ template: CPTemplate, animated _: Bool, completion: ((Bool, Error?) -> Void)?) {
    rootChanges += 1
    templates = [template]
    completion?(true, nil)
  }

  @objc func pushTemplate(_ template: CPTemplate, animated _: Bool, completion: ((Bool, Error?) -> Void)?) {
    pushes += 1
    templates.append(template)
    completion?(true, nil)
  }

  @objc(popToRootTemplateAnimated:completion:)
  func popToRootTemplate(animated _: Bool, completion: ((Bool, Error?) -> Void)?) {
    templates = Array(templates.prefix(1))
    completion?(true, nil)
  }

  @objc func presentTemplate(_ template: CPTemplate, animated _: Bool, completion: ((Bool, Error?) -> Void)?) {
    presentedTemplate = template
    completion?(true, nil)
  }

  @objc(dismissTemplateAnimated:completion:)
  func dismissTemplate(animated _: Bool, completion: ((Bool, Error?) -> Void)?) {
    presentedTemplate = nil
    completion?(true, nil)
  }
}

private final class CarPlayWindowStub: CPWindow {
  override var mapButtonSafeAreaLayoutGuide: UILayoutGuide { safeAreaLayoutGuide }

  func connect(to service: CarPlayService, interface: CarPlayInterfaceStub) {
    service.setup(window: self, interfaceController: unsafeBitCast(interface, to: CPInterfaceController.self))
  }
}

private final class DashboardStub: NSObject {
  final class Window: UIWindow {
    var style: UIUserInterfaceStyle = .dark

    override var traitCollection: UITraitCollection {
      UITraitCollection(traitsFrom: [super.traitCollection,
                                     UITraitCollection(userInterfaceIdiom: .carPlay),
                                     UITraitCollection(userInterfaceStyle: style)])
    }
  }

  let window = Window(frame: CGRect(x: 0, y: 0, width: 400, height: 360))
  @objc var shortcutButtons = [CPDashboardButton]()

  func connect(to service: CarPlayService) {
    // Both objects are normally created by CarPlay, which only sends shortcut updates here.
    service.setupDashboard(scene: unsafeBitCast(self, to: CPTemplateApplicationDashboardScene.self),
                           window: window,
                           dashboardController: unsafeBitCast(self, to: CPDashboardController.self))
  }
}

extension CarPlayServiceTests {
  private final class TrackState {
    var active = true
  }

  private func withPhoneTrackSession(_ body: (CarPlayInterfaceStub, TrackState) throws -> Void) throws {
    let state = TrackState()
    let method = try XCTUnwrap(class_getClassMethod(MWMRouter.self, #selector(MWMRouter.hasTrackNavigationSession)))
    let block: @convention(block) (AnyObject) -> Bool = { _ in state.active }
    let replacement = imp_implementationWithBlock(block)
    let original = method_setImplementation(method, replacement)
    defer {
      method_setImplementation(method, original)
      imp_removeBlock(replacement)
    }
    connectPhone()
    let window = try makeMainWindow()
    let interface = CarPlayInterfaceStub()
    defer { carPlayService.destroy(window: window) }
    window.connect(to: carPlayService, interface: interface)
    try body(interface, state)
  }

  func testTrackEndRestoresCarPreviewsWithoutMovingTheMap() throws {
    try withPhoneTrackSession { interface, state in
      state.active = false
      carPlayService.phoneTrackSessionDidEnd()
      carPlayService.pushTemplate(CPListTemplate(title: "Search", sections: []), animated: false)
      let pushes = interface.pushes
      carPlayService.preparePreview(trips: [])
      XCTAssertEqual(interface.pushes, pushes + 1)
    }
  }

  func testCancelledRouteBehindSettingsIsRebuiltByStart() throws {
    let method = try XCTUnwrap(class_getInstanceMethod(RoutingManager.self, NSSelectorFromString("buildRouteWithDidFailError:")))
    var builds = 0
    let block: @convention(block) (AnyObject, UnsafeMutableRawPointer?) -> Void = { _, _ in builds += 1 }
    let replacement = imp_implementationWithBlock(block)
    let original = method_setImplementation(method, replacement)
    defer {
      method_setImplementation(method, original)
      imp_removeBlock(replacement)
    }
    try withPhoneTrackSession { interface, state in
      state.active = false
      carPlayService.phoneTrackSessionDidEnd()
      let router = try XCTUnwrap(Mirror(reflecting: XCTUnwrap(carPlayService)).children
        .first { $0.label == "router" }?.value as? CarPlayRouter)
      let start = MWMRoutePoint(cgPoint: .zero, title: "Start", subtitle: nil, type: .start, intermediateIndex: 0)
      let finish = MWMRoutePoint(cgPoint: CGPoint(x: 1, y: 1), title: "Finish", subtitle: nil, type: .finish, intermediateIndex: 0)
      let trip = router.createTrip(startPoint: start, endPoint: finish)
      router.previewTrip = trip
      defer { router.previewTrip = nil }
      let choice = try XCTUnwrap(trip.routeChoices.first)
      choice.userInfo = "Discarded route"
      interface.templates.append(CPGridTemplate(title: "Settings", gridButtons: []))

      carPlayService.didFailureBuildRoute(forTrip: trip, code: .cancelled, countries: [])
      XCTAssertEqual((choice.userInfo as? [String: Any])?[CPConstants.Trip.errorCode] as? RouterResultCode, .cancelled)

      interface.templates.removeLast()
      let map = try XCTUnwrap(interface.rootTemplate as? CPMapTemplate)
      carPlayService.mapTemplate(map, startedTrip: trip, using: choice)
      XCTAssertEqual(builds, 1)
      XCTAssertNil(router.currentTrip)
      XCTAssertNil(interface.presentedTemplate)
    }
  }

  func testTrackStopKeepsDoneUntilTheCarPanningInterfaceCloses() throws {
    try withPhoneTrackSession { interface, state in
      let template = PanningMapTemplate()
      template.userInfo = MapInfo(type: CPConstants.TemplateType.main)
      interface.templates = [template]
      MapTemplateBuilder.configurePanUI(template)
      XCTAssertEqual(template.trailingNavigationBarButtons.first?.title, L("done"))
      state.active = false
      carPlayService.phoneTrackSessionDidEnd()
      XCTAssertTrue(template.isPanningInterfaceVisible)
      XCTAssertEqual(template.trailingNavigationBarButtons.first?.title, L("done"))
      carPlayService.processMyPositionStateModeEvent(.follow)
      XCTAssertEqual(template.mapButtons.count, 2)
      XCTAssertTrue(template.leadingNavigationBarButtons.isEmpty)
      XCTAssertEqual(template.trailingNavigationBarButtons.first?.title, L("done"))
      template.panning = false
      carPlayService.mapTemplateDidDismissPanningInterface(template)
      XCTAssertEqual(template.trailingNavigationBarButtons.first?.image, UIImage.icCarplaySettings)
    }
  }

  func testPhoneMuteUpdatesTheCarSoundButton() throws {
    try XCTUnwrap(MapViewController.shared()).loadViewIfNeeded()
    let tts = try XCTUnwrap(MWMTextToSpeech.tts())
    let wasEnabled = MWMTextToSpeech.isTTSEnabled()
    let wasActive = tts.active
    let onRoute = try XCTUnwrap(class_getClassMethod(MWMRouter.self, #selector(MWMRouter.isOnRoute)))
    let block: @convention(block) (AnyObject) -> Bool = { _ in true }
    let replacement = imp_implementationWithBlock(block)
    let original = method_setImplementation(onRoute, replacement)
    defer {
      method_setImplementation(onRoute, original)
      imp_removeBlock(replacement)
      MWMTextToSpeech.setTTSEnabled(wasEnabled)
      tts.active = wasActive
    }
    MWMTextToSpeech.setTTSEnabled(true)
    tts.active = true
    try withPhoneTrackSession { interface, _ in
      carPlayService.processMyPositionStateModeEvent(.follow)
      let template = try XCTUnwrap(interface.rootTemplate as? CPMapTemplate)
      XCTAssertEqual(template.leadingNavigationBarButtons.count, 1)
      XCTAssertEqual(template.leadingNavigationBarButtons.first?.image, UIImage.icCarplayUnmuted)
      let phone = try XCTUnwrap(MWMNavigationDashboardManager.shared() as? RouteNavigationControlsDelegate)
      phone.ttsButtonDidTap()
      waitForSpeechStatusUpdate()
      XCTAssertTrue(MWMTextToSpeech.isTTSEnabled())
      XCTAssertFalse(tts.active)
      XCTAssertEqual(template.leadingNavigationBarButtons.first?.image, UIImage.icCarplayMuted)

      carPlayService.toggleNavigationSpeech()
      waitForSpeechStatusUpdate()
      XCTAssertTrue(tts.active, "One car action must unmute the phone-owned track")
      XCTAssertTrue(MWMTextToSpeech.isTTSEnabled())
      XCTAssertEqual(template.leadingNavigationBarButtons.first?.image, UIImage.icCarplayUnmuted)

      carPlayService.toggleNavigationSpeech()
      waitForSpeechStatusUpdate()
      XCTAssertFalse(tts.active)
      XCTAssertTrue(MWMTextToSpeech.isTTSEnabled(), "Session mute must not hide the phone sound control")
      phone.ttsButtonDidTap()
      waitForSpeechStatusUpdate()
      XCTAssertTrue(tts.active)
      XCTAssertEqual(template.leadingNavigationBarButtons.first?.image, UIImage.icCarplayUnmuted)

      // The action reads live state even before the queued icon update has run.
      phone.ttsButtonDidTap()
      carPlayService.toggleNavigationSpeech()
      waitForSpeechStatusUpdate()
      XCTAssertTrue(tts.active)
      XCTAssertEqual(template.leadingNavigationBarButtons.first?.image, UIImage.icCarplayUnmuted)

      MWMTextToSpeech.setTTSEnabled(false)
      waitForSpeechStatusUpdate()
      XCTAssertEqual(template.leadingNavigationBarButtons.first?.image, UIImage.icCarplayMuted)
      carPlayService.toggleNavigationSpeech()
      waitForSpeechStatusUpdate()
      XCTAssertTrue(MWMTextToSpeech.isTTSEnabled())
      XCTAssertTrue(tts.active)
      XCTAssertEqual(template.leadingNavigationBarButtons.first?.image, UIImage.icCarplayUnmuted)

      let pan = PanningMapTemplate()
      pan.userInfo = MapInfo(type: CPConstants.TemplateType.main)
      interface.templates = [pan]
      MapTemplateBuilder.configurePanUI(pan)
      phone.ttsButtonDidTap()
      waitForSpeechStatusUpdate()
      XCTAssertTrue(pan.leadingNavigationBarButtons.isEmpty)
      XCTAssertEqual(pan.trailingNavigationBarButtons.first?.title, L("done"))
      pan.panning = false
      carPlayService.mapTemplateDidDismissPanningInterface(pan)
      XCTAssertEqual(pan.leadingNavigationBarButtons.first?.image, UIImage.icCarplayMuted)
    }
  }

  private func waitForSpeechStatusUpdate() {
    let updated = expectation(description: "Shared speech status reaches the car")
    DispatchQueue.main.async { updated.fulfill() }
    wait(for: [updated], timeout: 2)
  }

  func testRepeatedPhoneTrackHandoffPreservesBearingAndTemplates() throws {
    try withPhoneTrackSession { interface, _ in
      carPlayService.preservePhoneTrackSession()
      let roots = interface.rootChanges
      let method = try XCTUnwrap(class_getClassMethod(FrameworkHelper.self, NSSelectorFromString("rotateMap:animated:")))
      var rotations = 0
      let block: @convention(block) (AnyObject, Double, Bool) -> Void = { _, _, _ in rotations += 1 }
      let replacement = imp_implementationWithBlock(block)
      let original = method_setImplementation(method, replacement)
      defer {
        method_setImplementation(method, original)
        imp_removeBlock(replacement)
      }
      carPlayService.preservePhoneTrackSession()
      XCTAssertEqual(interface.rootChanges, roots)
      XCTAssertEqual(rotations, 0)
    }
  }
}

private final class PanningMapTemplate: CPMapTemplate {
  var panning = true
  override var isPanningInterfaceVisible: Bool { panning }
}
