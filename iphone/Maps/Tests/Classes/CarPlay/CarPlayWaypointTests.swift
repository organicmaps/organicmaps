import CoreLocation
@testable import Organic_Maps__Debug_
import UIKit
import XCTest

final class CarPlayWaypointTests: XCTestCase {
  private let now = Date(timeIntervalSince1970: 1_800_000_000)

  private func location(age: TimeInterval = 0, accuracy: Double = 5, latitude: Double = 17.1) -> CLLocation {
    CLLocation(coordinate: CLLocationCoordinate2D(latitude: latitude, longitude: -96.7),
               altitude: 2200,
               horizontalAccuracy: accuracy,
               verticalAccuracy: 10,
               timestamp: now.addingTimeInterval(-age))
  }

  func testRejectsMissingStaleFutureAndInvalidFixes() {
    XCTAssertNil(CarPlayWaypoint.Capture(nil, now: now))
    XCTAssertNil(CarPlayWaypoint.Capture(location(age: 5.01), now: now))
    XCTAssertNil(CarPlayWaypoint.Capture(location(age: -1), now: now))
    XCTAssertNil(CarPlayWaypoint.Capture(location(accuracy: -1), now: now))
    XCTAssertNil(CarPlayWaypoint.Capture(location(accuracy: 30.01), now: now))
    XCTAssertNil(CarPlayWaypoint.Capture(location(latitude: 91), now: now))
  }

  func testAcceptsThresholdAndConsumesTheFirstTapOnlyOnce() throws {
    var currentFix = location(age: 5, accuracy: 30)
    let capture = try XCTUnwrap(CarPlayWaypoint.Capture(currentFix, now: now))
    currentFix = location(latitude: 17.2)
    let saved = try XCTUnwrap(capture.take())
    XCTAssertEqual(saved.coordinate.latitude, 17.1, accuracy: 0.000001)
    XCTAssertNotEqual(saved.coordinate.latitude, currentFix.coordinate.latitude)
    XCTAssertEqual(saved.timestamp, now.addingTimeInterval(-5))
    XCTAssertNil(capture.take())
  }

  func testEachPointKindAppearsInExactlyOneGroup() {
    let grouped = PointKind.groups.flatMap { $0.kinds }
    XCTAssertEqual(Set(grouped), Set(PointKind.allCases))
    XCTAssertEqual(grouped.count, Set(grouped).count)
    XCTAssertTrue(PointKind.groups.allSatisfy { !$0.title.isEmpty && !$0.kinds.isEmpty })
  }

  func testCarPlayKeepsEightDistinctQuickChoicesFromThePhone() {
    let shortcuts = CarPlayWaypoint.quickKinds
    XCTAssertEqual(shortcuts.count, 8)
    XCTAssertEqual(Set(shortcuts), [.obstacle, .ford, .gate, .free, .mud, .rocks, .blocked, .crossing])
    XCTAssertEqual(PointKind.quick.count, 9)
    XCTAssertEqual(Set(PointKind.quick), Set(shortcuts).union([.lookout]))
  }

  @MainActor
  func testPointGlyphsHaveVisibleArtworkAndDistinctQuickIcons() throws {
    let rect = CGRect(x: 0, y: 0, width: 26, height: 26)
    let renderer = UIGraphicsImageRenderer(size: rect.size)
    let blank = try XCTUnwrap(renderer.image { _ in }.pngData())
    var quickIcons = Set<Data>()
    for kind in PointKind.allCases {
      let glyph = kind.glyph
      XCTAssertEqual(glyph.renderingMode, .alwaysTemplate, kind.rawValue)
      XCTAssertEqual(glyph.size, rect.size, kind.rawValue)
      let data = try XCTUnwrap(renderer.image { _ in
        glyph.withTintColor(.black, renderingMode: .alwaysOriginal).draw(in: rect)
      }.pngData())
      XCTAssertNotEqual(data, blank, kind.rawValue)
      if PointKind.quick.contains(kind) {
        XCTAssertTrue(quickIcons.insert(data).inserted, kind.rawValue)
      }
      XCTAssertEqual(PointKind.badges[kind]?.renderingMode, .alwaysOriginal, kind.rawValue)
    }
  }

  func testImportedOffRoadPointNamesTypesAndPrecedence() {
    let samples: [(String, PointKind)] = [
      ("Portón cerrado", .blocked), ("Road closed at river crossing", .blocked),
      ("VADO del Río", .ford), ("River ford", .ford), ("Cañón del SOCAVÓN", .washout),
      ("Washout near gate", .washout), ("Lodazal", .mud), ("Muddy ruts", .mud),
      ("Piedras", .rocks), ("Boulders", .rocks), ("Intersección", .crossing), ("Junction", .crossing),
      ("Reunión del convoy", .regroup), ("Winch", .recovery), ("Vulcanizadora", .repair),
      ("Señal celular", .signal), ("Sin señal celular", .free),
      ("Dunas", .sand), ("Punto de hidratación (pulque)", .water), ("Don Benito.", .free)
    ]
    for (name, expected) in samples {
      XCTAssertEqual(PointKind.inferred(name, type: nil, icon: ""), expected, name)
    }
    XCTAssertEqual(PointKind.inferred("Punto 1", type: "fuel", icon: ""), .fuel)
    XCTAssertEqual(PointKind.inferred("Mirador del río", type: "camp", icon: "ic_bm_mountain"), .summit)
  }

  @MainActor
  func testChangingLocalWaypointKindPreservesCaptureAndOverridesNameInference() throws {
    let manager = BookmarksManager.shared()
    try XCTSkipUnless(manager.areBookmarksLoaded(), "Wait for the bookmark store to be ready")
    try XCTSkipIf(manager.waypointCategories().contains { !$0.isVisible }, "Leave hidden collections untouched")
    let groupsBefore = Set(manager.sortedUserCategories().map(\.categoryId))
    let fix = location()
    let markId = try XCTUnwrap(manager.saveWaypoint(at: fix, title: "Test crossing", categoryName: "Test waypoints",
                                                    kind: PointKind.crossing.rawValue, note: "Test note")).uint64Value
    let groupId = manager.category(forBookmarkId: markId).categoryId
    defer {
      if manager.hasBookmark(markId) { manager.deleteBookmark(markId) }
      if !groupsBefore.contains(groupId), manager.isCategoryEmpty(groupId) { manager.deleteCategory(groupId) }
    }
    let title = "Vado de prueba"
    let note = "Lodo después del cruce"
    XCTAssertTrue(manager.updateWaypoint(markId, title: title, kind: PointKind.mud.rawValue, note: note))
    let point = try XCTUnwrap(DirtRoamPoints.pins(visibleOnly: false).first { $0.id == markId })
    XCTAssertEqual(point.name, title)
    XCTAssertEqual(point.kind, .mud)
    XCTAssertEqual(point.altitude, fix.altitude)
    XCTAssertEqual(point.coordinate.latitude, fix.coordinate.latitude, accuracy: 0.000001)
    XCTAssertEqual(point.coordinate.longitude, fix.coordinate.longitude, accuracy: 0.000001)
    XCTAssertEqual(manager.category(forBookmarkId: markId).categoryId, groupId)
    XCTAssertEqual(manager.description(forBookmarkId: markId), note)
    XCTAssertEqual(manager.waypointProperties(for: markId)["kind"], PointKind.mud.rawValue)
  }

  @MainActor
  private func withTestFord(_ check: @MainActor (UInt64) async throws -> Void) async throws {
    let manager = BookmarksManager.shared()
    try XCTSkipUnless(manager.areBookmarksLoaded(), "Wait for the bookmark store to be ready")
    try XCTSkipIf(manager.waypointCategories().contains { !$0.isVisible }, "Leave hidden collections untouched")
    let groupsBefore = Set(manager.sortedUserCategories().map(\.categoryId))
    let markId = try XCTUnwrap(manager.saveWaypoint(at: location(), title: "Vado", categoryName: "Test waypoints",
                                                    kind: "ford", note: "Nota", difficulty: "hard", depthCM: 35)).uint64Value
    let groupId = manager.category(forBookmarkId: markId).categoryId
    defer {
      if manager.hasBookmark(markId) { manager.deleteBookmark(markId) }
      if !groupsBefore.contains(groupId), manager.isCategoryEmpty(groupId) { manager.deleteCategory(groupId) }
    }
    try await check(markId)
  }

  @MainActor
  func testFordMeasurementSurvivesRenamingAndLegacyEdits() async throws {
    let manager = BookmarksManager.shared()
    try await withTestFord { id in
      let original = manager.waypointProperties(for: id)
      XCTAssertEqual(original["difficulty"], "hard")
      XCTAssertEqual(original["depthCM"], "35")
      let measured = try XCTUnwrap(original["depthObservedAt"].flatMap { Int($0) })
      XCTAssertGreaterThan(measured, 0)
      let pin = try XCTUnwrap(DirtRoamPoints.pins(visibleOnly: false).first { $0.id == id })
      XCTAssertEqual(pin.difficulty, .hard)
      XCTAssertEqual(pin.depthCM, 35)
      XCTAssertEqual(pin.conditions.observedAt, Date(timeIntervalSince1970: TimeInterval(measured)))
      // The store timestamps observations to a whole second. Cross a second boundary before editing.
      try await Task.sleep(nanoseconds: 1_010_000_000)
      XCTAssertTrue(manager.updateWaypoint(id, title: "Vado norte", kind: "ford", note: "Nota",
                                           difficulty: "hard", depthCM: 35))
      XCTAssertEqual(manager.waypointProperties(for: id), original)
      XCTAssertTrue(manager.updateWaypoint(id, title: "Vado norte", kind: "ford", note: "Piedras"))
      XCTAssertEqual(manager.description(forBookmarkId: id), "Piedras")
      XCTAssertEqual(manager.waypointProperties(for: id), original)
      XCTAssertTrue(manager.updateWaypoint(id, title: "Vado norte", kind: "ford", note: "Piedras",
                                           difficulty: "extreme", depthCM: 999))
      let updated = manager.waypointProperties(for: id)
      XCTAssertEqual(updated["difficulty"], "extreme")
      XCTAssertEqual(updated["depthCM"], "999")
      XCTAssertGreaterThan(try XCTUnwrap(updated["depthObservedAt"].flatMap { Int($0) }), measured)
      XCTAssertEqual(updated["altitude"], original["altitude"])
    }
  }

  @MainActor
  func testDryFordUnknownDepthAndChangingPointKind() async throws {
    let manager = BookmarksManager.shared()
    try await withTestFord { id in
      XCTAssertTrue(manager.updateWaypoint(id, title: "Vado", kind: "ford", note: "", difficulty: nil, depthCM: nil))
      let unknown = manager.waypointProperties(for: id)
      XCTAssertNil(unknown["difficulty"])
      XCTAssertNil(unknown["depthCM"])
      XCTAssertNil(unknown["depthObservedAt"])
      XCTAssertTrue(manager.updateWaypoint(id, title: "Vado", kind: "ford", note: "", difficulty: "easy", depthCM: 0))
      XCTAssertEqual(manager.waypointProperties(for: id)["depthCM"], "0")
      XCTAssertNotNil(manager.waypointProperties(for: id)["depthObservedAt"])
      XCTAssertEqual(TrailConditions(properties: manager.waypointProperties(for: id)).depthCM, 0)
      XCTAssertTrue(manager.updateWaypoint(id, title: "Lodo", kind: "mud", note: "", difficulty: "moderate", depthCM: nil))
      let mud = manager.waypointProperties(for: id)
      XCTAssertEqual(mud["difficulty"], "moderate")
      XCTAssertNil(mud["depthCM"])
      XCTAssertNil(mud["depthObservedAt"])
      XCTAssertTrue(manager.updateWaypoint(id, title: "Mirador", kind: "lookout", note: ""))
      XCTAssertNil(manager.waypointProperties(for: id)["difficulty"])
      XCTAssertTrue(manager.updateWaypoint(id, title: "Vado", kind: "ford", note: ""))
      XCTAssertEqual(manager.waypointProperties(for: id), unknown)
    }
  }

  @MainActor
  func testInvalidObservationsCannotCreateOrPartiallyEditWaypoints() async throws {
    let manager = BookmarksManager.shared()
    try await withTestFord { id in
      let original = manager.waypointProperties(for: id)
      let invalid: [(String, String?, NSNumber?)] = [
        ("ford", "hard", -1), ("ford", nil, 1000), ("ford", nil, 3.5), ("ford", nil, NSNumber(value: true)),
        ("ford", nil, NSNumber(value: Double.nan)), ("ford", "unknown", 10), ("mud", "easy", 0), ("camp", "hard", nil)
      ]
      for (kind, rating, depth) in invalid {
        let created = manager.saveWaypoint(at: self.location(), title: "Invalid", categoryName: "Test waypoints",
                                           kind: kind, note: "", difficulty: rating, depthCM: depth)
        XCTAssertNil(created)
        if let created { manager.deleteBookmark(created.uint64Value) }
        XCTAssertFalse(manager.updateWaypoint(id, title: "Invalid", kind: kind, note: "Invalid",
                                              difficulty: rating, depthCM: depth))
        XCTAssertEqual(manager.waypointProperties(for: id), original)
        XCTAssertEqual(manager.bookmark(withId: id).bookmarkName, "Vado")
        XCTAssertEqual(manager.description(forBookmarkId: id), "Nota")
      }
    }
  }

  private final class TrailLoadObserver: NSObject, BookmarksObserver {
    var finished: (() -> Void)?

    func onBookmarksLoadFinished() {
      finished?()
      finished = nil
    }
  }

  @MainActor
  private func importTestTrail(kmlAccess: String? = nil) throws -> BookmarkGroup {
    let manager = BookmarksManager.shared()
    try XCTSkipUnless(manager.areBookmarksLoaded(), "Wait for the bookmark store to be ready")
    let title = "TrailPointTests-\(UUID().uuidString)"
    let url = FileManager.default.temporaryDirectory.appendingPathComponent(title)
      .appendingPathExtension(kmlAccess == nil ? "gpx" : "kml")
    let fixture: String
    if let kmlAccess {
      fixture = """
      <kml xmlns="http://www.opengis.net/kml/2.2"><Document><name>\(title)</name>
        <ExtendedData xmlns:mwm="https://omaps.app"><mwm:accessRules>\(kmlAccess)</mwm:accessRules></ExtendedData>
        <Placemark><name>Paso</name><Point><coordinates>-99.61,21.04</coordinates></Point></Placemark>
        <Placemark><name>Ruta</name><LineString><coordinates>-99.61,21.04 -99.62,21.05</coordinates></LineString></Placemark>
      </Document></kml>
      """
    } else {
      fixture = """
      <gpx version="1.1" creator="DirtRoamTests" xmlns="http://www.topografix.com/GPX/1/1">
        <metadata><name>\(title)</name></metadata>
        <wpt lat="21.04" lon="-99.61"><name>Paso</name><desc>Nota original</desc></wpt>
        <trk><name>Ruta</name><trkseg>
          <trkpt lat="21.04" lon="-99.61"/><trkpt lat="21.05" lon="-99.62"/>
        </trkseg></trk>
      </gpx>
      """
    }
    try fixture.write(to: url, atomically: true, encoding: .utf8)
    defer { try? FileManager.default.removeItem(at: url) }
    let loaded = expectation(description: "Imported route and point")
    let observer = TrailLoadObserver()
    observer.finished = { loaded.fulfill() }
    manager.add(observer)
    defer { manager.remove(observer) }
    manager.loadBookmarkFile(url)
    wait(for: [loaded], timeout: 5)
    let group = try XCTUnwrap(manager.sortedUserCategories().first { $0.title == title })
    let groupId = group.categoryId
    addTeardownBlock {
      if manager.hasCategory(groupId) { manager.deleteCategory(groupId) }
      let trash = manager.getRecentlyDeletedCategories().filter { $0.fileURL.lastPathComponent.hasPrefix(title) }
      manager.deleteRecentlyDeletedCategory(at: trash.map(\.fileURL))
    }
    return group
  }

  @MainActor
  func testImportedPointRetainsItsRouteInAMixedCollectionAndDeletesIndividually() throws {
    let manager = BookmarksManager.shared()
    let first = try importTestTrail()
    let second = try importTestTrail()
    let point = try XCTUnwrap(first.bookmarks.first)
    let id = point.bookmarkId
    let firstTrack = try XCTUnwrap(first.tracks.first).trackId
    let otherPoint = try XCTUnwrap(second.bookmarks.first).bookmarkId
    let otherTrack = try XCTUnwrap(second.tracks.first).trackId
    let origin = try XCTUnwrap(manager.routeOrigin(for: firstTrack))
    XCTAssertTrue(manager.canEditTrailPoint(id))
    XCTAssertFalse(manager.updateWaypoint(id, title: "Personal", kind: "ford", note: ""))
    XCTAssertFalse(manager.updateTrailPoint(id, title: "Incorrecto", kind: "ford", note: "",
                                           difficulty: "hard", depthCM: -1))
    XCTAssertEqual(manager.description(forBookmarkId: id), "Nota original")
    manager.move(bookmarks: [NSNumber(value: otherPoint)], tracks: [NSNumber(value: otherTrack)], areas: [],
                 toGroupId: first.categoryId)
    XCTAssertTrue(manager.updateTrailPoint(id, title: "Vado sur", kind: "ford", note: "Fondo de roca",
                                          difficulty: "hard", depthCM: 45))
    XCTAssertEqual(manager.category(forBookmarkId: id).categoryId, first.categoryId)
    XCTAssertEqual(manager.bookmark(withId: id).bookmarkName, "Vado sur")
    XCTAssertEqual(manager.description(forBookmarkId: id), "Fondo de roca")
    XCTAssertEqual(manager.bookmark(withId: id).locationCoordinate.latitude, point.locationCoordinate.latitude)
    let properties = manager.waypointProperties(for: id)
    XCTAssertEqual(properties["kind"], "ford")
    XCTAssertEqual(properties["difficulty"], "hard")
    XCTAssertEqual(properties["depthCM"], "45")
    XCTAssertNotNil(properties["depthObservedAt"])
    XCTAssertEqual(manager.routeOrigin(for: firstTrack), origin)
    XCTAssertEqual(manager.routePointIds(for: firstTrack)["owned"], [NSNumber(value: id)])
    XCTAssertEqual(manager.routePointIds(for: otherTrack)["owned"], [NSNumber(value: otherPoint)])
    XCTAssertTrue(manager.deleteTrailPoint(id))
    XCTAssertFalse(manager.canEditTrailPoint(id))
    XCTAssertFalse(manager.deleteTrailPoint(id))
    XCTAssertTrue(manager.hasTrack(firstTrack))
    XCTAssertTrue(manager.hasTrack(otherTrack))
    XCTAssertTrue(manager.hasBookmark(otherPoint))
    XCTAssertEqual(manager.routePointIds(for: firstTrack)["owned"], [])
  }

  @MainActor
  func testEditedUnboundPointStillRequiresReviewAndPublicCollectionIsProtected() throws {
    let manager = BookmarksManager.shared()
    let local = try importTestTrail(kmlAccess: "Local")
    let id = try XCTUnwrap(local.bookmarks.first).bookmarkId
    let track = try XCTUnwrap(local.tracks.first).trackId
    XCTAssertEqual(manager.routePointIds(for: track)["unbound"], [NSNumber(value: id)])
    XCTAssertTrue(manager.updateTrailPoint(id, title: "Paso", kind: "mud", note: "", difficulty: "easy", depthCM: nil))
    XCTAssertEqual(manager.routePointIds(for: track)["unbound"], [NSNumber(value: id)])
    XCTAssertEqual(manager.routePointIds(for: track)["owned"], [])

    let restricted = try importTestTrail(kmlAccess: "Public")
    XCTAssertNotEqual(restricted.accessStatus, .local)
    let protectedId = try XCTUnwrap(restricted.bookmarks.first).bookmarkId
    XCTAssertFalse(manager.canEditTrailPoint(protectedId))
    XCTAssertFalse(manager.updateTrailPoint(protectedId, title: "Vado", kind: "ford", note: "",
                                           difficulty: nil, depthCM: 10))
    XCTAssertFalse(manager.deleteTrailPoint(protectedId))
    XCTAssertEqual(manager.bookmark(withId: protectedId).bookmarkName, "Paso")
  }

  func testWaypointSavesTheCapturedCoordinateInALocalGroupAndCanBeUndone() throws {
    let manager = BookmarksManager.shared()
    try XCTSkipUnless(manager.areBookmarksLoaded(), "Wait for the bookmark store to be ready")
    let groupsBefore = Set(manager.sortedUserCategories().map(\.categoryId))
    let fix = location()
    let markId = try XCTUnwrap(manager.saveWaypoint(at: fix, title: "Test crossing", categoryName: "Test waypoints")).uint64Value
    let group = manager.category(forBookmarkId: markId)
    defer {
      if manager.hasBookmark(markId) {
        manager.deleteBookmark(markId)
      }
      if !groupsBefore.contains(group.categoryId), manager.isCategoryEmpty(group.categoryId) {
        manager.deleteCategory(group.categoryId)
      }
    }
    XCTAssertEqual(group.accessStatus, .local)
    let bookmark = manager.bookmark(withId: markId)
    XCTAssertEqual(bookmark.bookmarkName, "Test crossing")
    XCTAssertEqual(bookmark.locationCoordinate.latitude, fix.coordinate.latitude, accuracy: 0.000001)
    XCTAssertEqual(bookmark.locationCoordinate.longitude, fix.coordinate.longitude, accuracy: 0.000001)
    manager.deleteBookmark(markId)
    XCTAssertFalse(manager.hasBookmark(markId))
  }
}
