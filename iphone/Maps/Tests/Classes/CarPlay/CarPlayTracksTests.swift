import CarPlay
import CoreApi
import CoreLocation
import ImageIO
@testable import Organic_Maps__Debug_
import XCTest

final class CarPlayTracksTests: XCTestCase {
  private let now = Date(timeIntervalSince1970: 5000)
  private let start = CLLocation(latitude: 19, longitude: -99)

  private func fix(_ latitude: Double = 19, accuracy: Double = 10, age: Double = 1) -> CLLocation {
    CLLocation(coordinate: CLLocationCoordinate2D(latitude: latitude, longitude: -99),
               altitude: 0, horizontalAccuracy: accuracy, verticalAccuracy: -1,
               timestamp: now.addingTimeInterval(-age))
  }

  func testCloseToChosenEndpointUsesGPX() {
    XCTAssertEqual(CarPlayTrackChoice.access(from: fix(19.0008), to: start, now: now), .follow)
    XCTAssertEqual(CarPlayTrackChoice.access(from: fix(19.001), to: start, now: now), .approach)
  }

  func testAnApproachIsNeverAssumedToBePartOfTheTrack() {
    let finish = CLLocation(latitude: 19.01, longitude: -99)
    XCTAssertEqual(CarPlayTrackChoice.access(from: fix(), to: start, now: now), .follow)
    XCTAssertEqual(CarPlayTrackChoice.access(from: fix(), to: finish, now: now), .approach)
    XCTAssertEqual(CarPlayTrackChoice.access(from: fix(19.01), to: finish, now: now), .follow)
  }

  func testInvalidGPSCannotStartOrRouteToTheTrack() {
    let samples: [CLLocation?] = [nil, fix(91), fix(accuracy: -1), fix(accuracy: 31), fix(age: 6), fix(age: -1)]
    for sample in samples {
      XCTAssertEqual(CarPlayTrackChoice.access(from: sample, to: start, now: now), .unavailable)
    }
    XCTAssertEqual(CarPlayTrackChoice.access(from: fix(accuracy: 30, age: 5), to: start, now: now), .follow)
  }

  func testGPSAltitudeRequiresAVerticalFixAndSupportsBelowSeaLevel() {
    func sample(_ meters: Double, accuracy: Double) -> CLLocation {
      CLLocation(coordinate: start.coordinate, altitude: meters, horizontalAccuracy: 4,
                 verticalAccuracy: accuracy, timestamp: now)
    }
    XCTAssertNil(CarPlayLocation.altitude(nil, now: now))
    XCTAssertNil(CarPlayLocation.altitude(sample(0, accuracy: -1), now: now))
    XCTAssertNil(CarPlayLocation.altitude(sample(2400, accuracy: 31), now: now))
    XCTAssertEqual(CarPlayLocation.altitude(sample(-2, accuracy: 5), now: now), -2)
    XCTAssertEqual(CarPlayLocation.altitude(sample(0, accuracy: 30), now: now), 0)
  }

  func testPhoneDisplaysAgeWithoutAllowingAnOldFixForGuidance() {
    func sample(age: Double, accuracy: Double = 10) -> CLLocation {
      CLLocation(coordinate: start.coordinate, altitude: 2321, horizontalAccuracy: 3,
                 verticalAccuracy: accuracy, timestamp: now.addingTimeInterval(-age))
    }
    XCTAssertNil(PhoneAltitude(sample(age: 5), now: now)?.age)
    XCTAssertEqual(PhoneAltitude(sample(age: 5), now: now)?.meters, 2321)
    XCTAssertEqual(PhoneAltitude(sample(age: 6), now: now)?.age, 6)
    XCTAssertEqual(PhoneAltitude(sample(age: 60), now: now)?.age, 60)
    XCTAssertNil(PhoneAltitude(sample(age: 61), now: now))
    XCTAssertNil(PhoneAltitude(sample(age: -1), now: now))
    XCTAssertNil(PhoneAltitude(sample(age: 15, accuracy: -1), now: now))
    XCTAssertNil(CarPlayLocation.altitude(sample(age: 6), now: now))
    XCTAssertNil(CarPlayLocation.reliableFix(sample(age: 6), now: now))
  }

  func testPhoneAltitudeIgnoresBadUpdatesAndExpiresWithoutReusingACoordinate() {
    var display = PhoneAltitude.Display()
    let sample = CLLocation(coordinate: start.coordinate, altitude: 2321, horizontalAccuracy: 3,
                            verticalAccuracy: 5, timestamp: now)
    XCTAssertNil(display.read(sample, now: now)?.age)
    XCTAssertEqual(display.read(fix(), now: now.addingTimeInterval(3))?.age, 3)
    XCTAssertEqual(display.read(nil, now: now.addingTimeInterval(60))?.meters, 2321)
    XCTAssertNil(display.read(nil, now: now.addingTimeInterval(61)))
    XCTAssertNotNil(display.read(sample, now: now))
    XCTAssertNil(display.read(sample, now: now, prohibited: true))
    XCTAssertNil(display.read(nil, now: now))
  }

  func testRoutesAndMarkRemainReachableEvenWhileWaitingForGPS() {
    guard !MWMRouter.hasTrackNavigationSession() else { return XCTFail("Unexpected existing track") }
    let map = MapTemplateBuilder.buildBaseTemplate(positionMode: .pendingPosition, isOnRoute: false)
    XCTAssertEqual(map.leadingNavigationBarButtons.first?.title, L("dirtroam_routes"))
    XCTAssertEqual(map.trailingNavigationBarButtons.last?.title, L("dirtroam_mark"))
    MapTemplateBuilder.configureNavigationUI(map, positionMode: .followAndRotate)
    XCTAssertEqual(map.trailingNavigationBarButtons.first?.title, L("dirtroam_mark"))
    XCTAssertEqual(map.trailingNavigationBarButtons.count, 2)
  }
}

final class DirtRoamDraftTests: XCTestCase {
  private func point(_ step: Double) -> CLLocation {
    CLLocation(latitude: 19 + step * 0.0002, longitude: -99)
  }

  private func draft(_ count: Int, roads: Bool = false) -> DirtRoamDraft {
    var result = DirtRoamDraft()
    for index in 0..<count { result.insert(point(Double(index)), roads: roads) }
    return result
  }

  func testRejectsInvalidAndOverlappingAnchors() {
    var route = draft(1)
    XCTAssertFalse(route.canSave)
    route.insert(CLLocation(latitude: 91, longitude: 0), roads: false)
    route.insert(point(0.01), roads: false)
    route.insert(point(1), before: -1, roads: false)
    XCTAssertEqual(route.count, 1)
    route.insert(point(2), roads: false)
    route.insert(point(2), before: 1, roads: false)
    route.move(1, to: point(0))
    route.name(-1, "No existe")
    route.name(2, "No existe")
    XCTAssertEqual(route.count, 2)
    XCTAssertEqual(route.anchors.last?.location.coordinate.latitude, point(2).coordinate.latitude)
    XCTAssertTrue(route.canSave)
  }

  func testRoadLegsRequireGeometryBeforeSaving() {
    var route = draft(2, roads: true)
    XCTAssertEqual(route.pending, 1)
    let invalid = CLLocation(latitude: 91, longitude: -99)
    for path in [[], [point(0)], [point(0), invalid, point(1)]] {
      route.setLeg(1, to: .road(path))
      XCTAssertEqual(route.pending, 1)
      XCTAssertFalse(route.canSave)
    }
    // Snap only the interior of a road leg. The user's chosen coordinates stay exact.
    let bend = CLLocation(latitude: 19.0001, longitude: -99.0001)
    route.setLeg(1, to: .road([point(0.01), bend, point(0.99)]))
    XCTAssertNil(route.pending)
    XCTAssertTrue(route.canSave)
    let geometry = route.geometry { _ in nil }
    XCTAssertEqual(geometry.points.map(\.coordinate.latitude), [19, 19.0001, point(1).coordinate.latitude])
    XCTAssertEqual(geometry.points.dropFirst().first?.coordinate.longitude, bend.coordinate.longitude)
    XCTAssertEqual(geometry.meters, point(0).distance(from: bend) + bend.distance(from: point(1)), accuracy: 0.1)
  }

  func testEditsInvalidateOnlyAffectedRoadLegs() {
    var route = draft(4, roads: true)
    for i in 1...3 {
      route.setLeg(i, to: .road([point(Double(i - 1)), point(Double(i))]))
    }
    route.move(1, to: point(1.5))
    XCTAssertEqual(route.anchors.map(\.incoming.isPending), [false, true, true, false])
    route.setLeg(1, to: .direct)
    route.setLeg(2, to: .road([point(1.5), point(2)]))
    route.insert(point(1.75), before: 2, roads: false)
    XCTAssertEqual(route.anchors.map(\.incoming.isPending), [false, false, true, true, false])
    route.remove(2)
    XCTAssertEqual(route.anchors.map(\.incoming.isPending), [false, false, true, false])
    route.reverse()
    XCTAssertEqual(route.anchors.map(\.incoming.isPending), [false, true, true, false])
    route.remove(0)
    XCTAssertEqual(route.anchors.map(\.incoming.isPending), [false, true, false])
  }

  func testLoopKeepsOneNamedStartThroughMovementAndReversal() {
    var route = draft(3)
    route.name(0, "  Campamento\n")
    route.name(1, "Río")
    route.toggleLoop(roads: false)
    route.insert(point(-1), before: 0, roads: false)
    XCTAssertTrue(route.closed)
    XCTAssertEqual(route.count, 3)
    route.move(0, to: point(-0.5))
    route.reverse()
    let result = route.geometry { _ in 100 }
    XCTAssertEqual(result.points.first?.coordinate.latitude, point(-0.5).coordinate.latitude)
    XCTAssertEqual(result.points.last?.coordinate.latitude, result.points.first?.coordinate.latitude)
    XCTAssertEqual(result.names, [0: "Campamento", 2: "Río"])
    route.remove(1)
    XCTAssertFalse(route.closed)
    XCTAssertEqual(route.anchors.count, 2)
    XCTAssertTrue(route.canSave)
  }

  func testClosingRoadMustBeRecalculatedAfterMovingStart() {
    var route = draft(3)
    route.toggleLoop(roads: true)
    XCTAssertFalse(route.canSave)
    route.setLeg(3, to: .road([point(2), point(0)]))
    XCTAssertTrue(route.canSave)
    route.move(0, to: point(-1))
    XCTAssertEqual(route.pending, 3)
    route.toggleLoop(roads: false)
    XCTAssertTrue(route.canSave)
    XCTAssertEqual(route.count, 3)
  }

  func testElevationSamplesPreserveWaypointIndicesAndUnknownHeights() {
    var route = draft(1)
    route.insert(point(5), roads: false)
    route.name(0, "  ")
    route.name(1, "Mirador")
    var heights = [-5.0, 12.0, 0.0].makeIterator()
    let result = route.geometry { _ in heights.next() }
    XCTAssertEqual(result.points.map(\.altitude), [-5, 12, 0])
    XCTAssertEqual(result.names, [2: "Mirador"])
    XCTAssertEqual(result.gain, 17)
    XCTAssertEqual(result.meters, point(0).distance(from: point(5)), accuracy: 0.1)
    for unknown in [nil, Double.nan, Double.infinity, 99999.0] {
      var samples = [0, unknown, 10].makeIterator()
      let incomplete = route.geometry { _ in samples.next() ?? nil }
      XCTAssertNil(incomplete.gain)
      XCTAssertLessThan(incomplete.points.dropFirst().first?.verticalAccuracy ?? 0, 0)
    }
  }

  func testRemovingTurnaroundCannotMergeTwoNamedStops() {
    var route = draft(2)
    route.insert(point(0), roads: false)
    route.insert(point(3), roads: false)
    route.name(0, "Salida")
    route.name(2, "Regreso")
    route.remove(1)
    XCTAssertEqual(route.count, 4)
    let result = route.geometry { _ in nil }
    XCTAssertEqual(result.names[0], "Salida")
    XCTAssertEqual(result.names[2], "Regreso")
  }

  func testAntimeridianSamplingTakesShortCrossing() {
    var route = DirtRoamDraft()
    route.insert(CLLocation(latitude: 0, longitude: 179.999), roads: false)
    route.insert(CLLocation(latitude: 0, longitude: -179.999), roads: false)
    let result = route.geometry { _ in nil }
    XCTAssertEqual(result.meters, 223, accuracy: 2)
    XCTAssertTrue(result.points.allSatisfy { abs($0.coordinate.longitude) >= 179.999 })
  }
}

final class RoutePlotTests: XCTestCase {
  @MainActor
  func testElevationProfilePreservesGPXBreaksAndInitialHint() throws {
    let samples = [ElevationHeightPoint(distance: 0, altitude: 2200),
                   ElevationHeightPoint(distance: 500, altitude: 2400),
                   ElevationHeightPoint(distance: 500, altitude: 1800),
                   ElevationHeightPoint(distance: 1000, altitude: 1900)]
    let line = try XCTUnwrap(RoutePlot.profilePath(samples: samples))
    var types = [CGPathElementType]()
    line.cgPath.applyWithBlock { types.append($0.pointee.type) }
    XCTAssertEqual(types, [.moveToPoint, .addLineToPoint, .moveToPoint, .addLineToPoint])

    let scroll = UIScrollView()
    let hint = UILabel()
    hint.text = "Toca o desliza"
    let panel = try XCTUnwrap(RoutePlot.interactiveProfile(samples: samples, in: scroll, reading: hint) { _ in })
    let chart = try XCTUnwrap(panel.subviews.compactMap { $0 as? RoutePlot }.first)
    XCTAssertFalse(chart.isOpaque)
    XCTAssertEqual(hint.text, "Toca o desliza")
    let cursor = try XCTUnwrap(chart.subviews.first { $0.accessibilityTraits.contains(.adjustable) })
    cursor.accessibilityIncrement()
    XCTAssertNotEqual(hint.text, "Toca o desliza")
    XCTAssertTrue(hint.text?.contains(AltitudeFormatter.altitudeString(fromMeters: 2204)) == true)
  }

  @MainActor
  func testProfileCanOpenAndAdvanceWithVoiceOver() throws {
    let samples = [ElevationHeightPoint(distance: 0, altitude: 2200),
                   ElevationHeightPoint(distance: 1000, altitude: 2300)]
    var progress: CGFloat = 0
    let scroll = UIScrollView()
    let panel = try XCTUnwrap(RoutePlot.interactiveProfile(samples: samples, in: scroll) { progress = $0 })
    let chart = try XCTUnwrap(panel.subviews.compactMap { $0 as? RoutePlot }.first)
    let cursor = try XCTUnwrap(chart.subviews.first { $0.accessibilityTraits.contains(.adjustable) })
    XCTAssertFalse(cursor.accessibilityValue?.isEmpty ?? true)
    cursor.accessibilityIncrement()
    XCTAssertEqual(progress, 0.01, accuracy: 0.00001)
    cursor.accessibilityDecrement()
    XCTAssertEqual(progress, 0)
  }
}

final class RouteTerrainTests: XCTestCase {
  func testLoopClosesAndShortFinalLegCounts() {
    let loop = RouteTerrain.totals([2239, 2231, 2257, 2241, 2239])
    XCTAssertEqual(loop.ascent, 26)
    XCTAssertEqual(loop.descent, loop.ascent)
    let open = RouteTerrain.totals([100, 103, 100, 109, 113])
    XCTAssertEqual(open.ascent, 13)
    XCTAssertEqual(open.descent, 0)
    XCTAssertEqual(RouteTerrain.totals([120, 117]).descent, 3)
  }

  private func tile() -> [UInt8] {
    var rgba = [UInt8](repeating: 0, count: 256 * 256 * 4)
    for i in stride(from: 0, to: rgba.count, by: 4) {
      rgba[i] = 128 // Opaque sea level in Terrarium.
      rgba[i + 3] = 255
    }
    return rgba
  }

  private func png(_ pixels: [UInt8], width: Int = 256, height: Int = 256) throws -> Data {
    let provider = try XCTUnwrap(CGDataProvider(data: Data(pixels) as CFData))
    let image = try XCTUnwrap(CGImage(width: width, height: height, bitsPerComponent: 8, bitsPerPixel: 32,
                                     bytesPerRow: width * 4, space: CGColorSpaceCreateDeviceRGB(),
                                     bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.last.rawValue),
                                     provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent))
    let data = NSMutableData()
    let destination = try XCTUnwrap(CGImageDestinationCreateWithData(data, "public.png" as CFString, 1, nil))
    CGImageDestinationAddImage(destination, image, nil)
    XCTAssertTrue(CGImageDestinationFinalize(destination))
    return data as Data
  }

  func testPNGPreservesNorthAtTopAndTerrariumChannels() throws {
    var rgba = tile()
    rgba[0..<4] = [127, 254, 128, 255]
    rgba[1020..<1024] = [128, 0, 1, 255]
    let south = 255 * 256 * 4
    rgba[south..<(south + 4)] = [137, 16, 64, 255]
    rgba[(south + 1020)..<(south + 1024)] = [130, 1, 255, 255]
    let decoded = try RouteTerrain.decode(png(rgba))
    XCTAssertEqual(decoded.count, rgba.count)
    XCTAssertEqual(try RouteTerrain.height(decoded, x: 0, y: 0), -1.5)
    XCTAssertEqual(try RouteTerrain.height(decoded, x: 255, y: 0), 1.0 / 256)
    XCTAssertEqual(try RouteTerrain.height(decoded, x: 0, y: 255), 2320.25)
    XCTAssertEqual(try RouteTerrain.height(decoded, x: 255, y: 255), 513 + 255.0 / 256)
  }

  func testBilinearSamplingUsesBothAxesAndClosesAtLastPixel() throws {
    var rgba = tile()
    let nw = (17 * 256 + 52) * 4
    rgba[nw + 5] = 8
    rgba[nw + 1025] = 20
    rgba[nw + 1029] = 80
    XCTAssertEqual(try RouteTerrain.height(rgba, x: 52.25, y: 17.75), 26.75)
    rgba[rgba.count - 3] = 32
    XCTAssertEqual(try RouteTerrain.height(rgba, x: 254.75, y: 255), 24)
    XCTAssertEqual(try RouteTerrain.height(rgba, x: 255, y: 254.25), 8)
  }

  func testMissingOrInvalidSamplesCannotBecomeValidByInterpolation() {
    for alpha: UInt8 in [0, 254] {
      var rgba = tile()
      rgba[1024 + 7] = alpha
      XCTAssertThrowsError(try RouteTerrain.height(rgba, x: 0.5, y: 0.5))
    }
    for red: UInt8 in [0, 255] {
      var rgba = tile()
      rgba[0] = red
      XCTAssertThrowsError(try RouteTerrain.height(rgba, x: 0, y: 0))
    }
  }

  func testInvalidTileOrCoordinatesAreRejectedBeforeIndexing() throws {
    XCTAssertThrowsError(try RouteTerrain.decode(Data([1, 2, 3])))
    let wrongSize = try png([128, 0, 0, 255], width: 1, height: 1)
    XCTAssertThrowsError(try RouteTerrain.decode(wrongSize))
    XCTAssertThrowsError(try RouteTerrain.height([], x: 0, y: 0))
    let rgba = tile()
    for invalid in [-0.01, 255.01, Double.nan, .infinity, -.infinity] {
      XCTAssertThrowsError(try RouteTerrain.height(rgba, x: invalid, y: 0))
      XCTAssertThrowsError(try RouteTerrain.height(rgba, x: 0, y: invalid))
    }
  }
}

#if DEBUG
final class RouteReplayTests: XCTestCase {
  private func point(_ lat: Double, _ lon: Double, _ height: Double? = nil) -> CLLocation {
    CLLocation(coordinate: CLLocationCoordinate2D(latitude: lat, longitude: lon), altitude: height ?? 0,
               horizontalAccuracy: 1, verticalAccuracy: height == nil ? -1 : 1, timestamp: Date())
  }

  func testDistanceInterpolationAndHeading() throws {
    let a = point(21, -99.61, 2700), b = point(21.001, -99.61, 2600)
    let route = try XCTUnwrap(RouteReplay(lines: [[a, a, b]]))
    XCTAssertEqual(route.length, a.distance(from: b), accuracy: 0.01)
    let sample = route.sample(at: route.length / 4)
    XCTAssertEqual(sample.coordinate.latitude, 21.00025, accuracy: 0.000001)
    XCTAssertEqual(sample.heading, 0, accuracy: 0.001)
    XCTAssertEqual(sample.altitude, 2675)
    XCTAssertEqual(route.sample(at: -.infinity).altitude, 2700)
    XCTAssertEqual(route.sample(at: .infinity).altitude, 2600)
  }

  func testGapHasNoDistanceOrPhantomWaypointProjection() throws {
    let a = point(21, -99.61), b = point(21.001, -99.61)
    let c = point(21.051, -99.61), d = point(21.051, -99.611)
    let route = try XCTUnwrap(RouteReplay(lines: [[a, b, b], [], [c, d]]))
    let cut = b.distance(from: a)
    XCTAssertEqual(route.length, cut + d.distance(from: c), accuracy: 0.01)
    XCTAssertEqual(route.sample(at: cut).coordinate.latitude, b.coordinate.latitude)
    let after = route.sample(at: cut + 1)
    XCTAssertEqual(after.coordinate.latitude, c.coordinate.latitude)
    XCTAssertEqual(after.heading, 270, accuracy: 0.001)
    XCTAssertGreaterThan(route.nearest(to: point(21.026, -99.61).coordinate).offset, 2500)
  }

  func testWaypointProjectsBetweenVerticesAndRespectsEndpoints() throws {
    let route = try XCTUnwrap(RouteReplay(lines: [[point(21, -99.61), point(21, -99.60)]]))
    let middle = route.nearest(to: point(21.0001, -99.605).coordinate)
    XCTAssertEqual(middle.distance, route.length / 2, accuracy: 0.01)
    XCTAssertEqual(middle.offset, 11.07, accuracy: 0.1)
    XCTAssertEqual(route.nearest(to: point(21, -99.63).coordinate).distance, 0)
    XCTAssertEqual(route.nearest(to: point(21, -99.59).coordinate).distance, route.length)
    XCTAssertEqual(route.sample(at: middle.distance).heading, 90, accuracy: 0.001)
  }

  func testMissingHeightsDoNotTurnIntoSeaLevel() throws {
    let a = point(21, -99.61, 2600), b = point(21.001, -99.611)
    let route = try XCTUnwrap(RouteReplay(lines: [[a, b]]))
    XCTAssertEqual(route.sample(at: .nan).altitude, 2600)
    XCTAssertNil(route.sample(at: route.length / 2).altitude)
    XCTAssertNil(route.sample(at: route.length).altitude)
    XCTAssertNil(RouteReplay(lines: [[], [a, a], [b]]))
  }

  func testDatelineTakesShortDirection() throws {
    let route = try XCTUnwrap(RouteReplay(lines: [[point(0, 179.99), point(0, -179.99)]]))
    let middle = route.sample(at: route.length / 2)
    XCTAssertEqual(abs(middle.coordinate.longitude), 180, accuracy: 0.000001)
    XCTAssertEqual(middle.heading, 90, accuracy: 0.001)
    XCTAssertEqual(route.nearest(to: point(0, -180).coordinate).distance, route.length / 2, accuracy: 0.01)
  }
}
#endif

final class DirtRoamRouteStepsTests: XCTestCase {
  private func fix(_ lat: Double, _ lon: Double, accuracy: Double = 4) -> CLLocation {
    CLLocation(coordinate: .init(latitude: lat, longitude: lon), altitude: 2400,
               horizontalAccuracy: accuracy, verticalAccuracy: 5, timestamp: Date())
  }

  @MainActor
  func testStopsUseAlongTrackDistanceAndSkipDistantPoints() throws {
    let a = fix(21, -99.61), bend = fix(21, -99.60), b = fix(21.01, -99.60)
    let trail = try XCTUnwrap(DirtRoamRouteSteps(lines: [[a, bend, b]], points: [
      (3, "Vado", fix(21.005, -99.60).coordinate), (2, "Portón", fix(21.0001, -99.605).coordinate),
      (1, "Inicio", a.coordinate), (4, "Fuera del trazo", fix(21.006, -99.609).coordinate)
    ]))
    let first = try XCTUnwrap(trail.next(after: 0))
    XCTAssertEqual(first.pointID, 2)
    XCTAssertEqual(first.meters, bend.distance(from: a) / 2, accuracy: 0.01)
    let second = try XCTUnwrap(trail.next(after: first.meters))
    XCTAssertEqual(second.pointID, 3)
    XCTAssertEqual(second.meters, bend.distance(from: a) + b.distance(from: bend) / 2, accuracy: 0.01)
    let end = try XCTUnwrap(trail.next(after: second.meters))
    XCTAssertNil(end.pointID)
    XCTAssertEqual(end.meters, trail.length)
    XCTAssertEqual(end.coordinate.latitude, b.coordinate.latitude)
    XCTAssertNil(trail.next(after: end.meters))
    XCTAssertNil(trail.next(after: .nan))
    XCTAssertNil(trail.progress(near: fix(21.006, -99.609)))
    XCTAssertNil(trail.progress(near: fix(21, -99.605, accuracy: -1)))
    XCTAssertEqual(try XCTUnwrap(trail.progress(near: fix(21.0008, -99.605))), first.meters, accuracy: 0.01)
    XCTAssertNil(trail.progress(near: fix(21.001, -99.605)))
  }

  @MainActor
  func testNamedDestinationAppearsOnceAndLoopStartsAtZero() throws {
    let a = fix(21, -99.61), b = fix(21, -99.60)
    let trail = try XCTUnwrap(DirtRoamRouteSteps(lines: [[a, b]], points: [(7, "Mirador", b.coordinate)]))
    let end = try XCTUnwrap(trail.next(after: 0))
    XCTAssertEqual(end.pointID, 7)
    XCTAssertEqual(end.meters, trail.length)
    XCTAssertNil(trail.next(after: end.meters))
    let loop = try XCTUnwrap(DirtRoamRouteSteps(lines: [[a, b, a]], points: []))
    XCTAssertEqual(try XCTUnwrap(loop.progress(near: a)), 0)
    XCTAssertEqual(loop.origin.longitude, a.coordinate.longitude)
    XCTAssertEqual(loop.next(after: 0)?.meters, loop.length)
    XCTAssertNil(DirtRoamRouteSteps(lines: [[a], [b, b]], points: []))
  }

  @MainActor
  func testArrivalMatchesOnlySavedStopsWithinOneMillimeter() throws {
    let a = fix(21, -99.61), b = fix(21, -99.60), c = fix(21.01, -99.60)
    let trail = try XCTUnwrap(DirtRoamRouteSteps(lines: [[a, b, c]], points: [
      (2, "Portón", b.coordinate), (1, "Inicio", a.coordinate), (3, "Mirador", c.coordinate)
    ]))
    XCTAssertEqual(trail.waypoint(at: 0)?.pointID, 1)
    XCTAssertEqual(trail.waypoint(at: 0.001)?.pointID, 1)
    XCTAssertNil(trail.waypoint(at: 0.0011))
    let arrival = try XCTUnwrap(trail.next(after: 0))
    XCTAssertEqual(trail.waypoint(at: arrival.meters)?.pointID, arrival.pointID)
    XCTAssertEqual(trail.waypoint(at: arrival.meters - 0.001)?.pointID, 2)
    XCTAssertNil(trail.waypoint(at: arrival.meters + 0.0011))
    XCTAssertEqual(trail.waypoint(at: trail.length)?.pointID, 3)
    XCTAssertNil(trail.waypoint(at: trail.length + 1))
    XCTAssertNil(trail.waypoint(at: .nan))
    XCTAssertNil(trail.waypoint(at: .infinity))
    let unnamed = try XCTUnwrap(DirtRoamRouteSteps(lines: [[a, b]], points: []))
    XCTAssertNil(unnamed.waypoint(at: unnamed.length))
  }

  @MainActor
  func testPathClipsWithoutJoiningSeparateGPXSegments() throws {
    let a = fix(21, -99.61), b = fix(21, -99.60), c = fix(20, -99.60), d = fix(20, -99.59)
    let trail = try XCTUnwrap(DirtRoamRouteSteps(lines: [[a, b], [], [c, d]], points: []))
    let cut = b.distance(from: a)
    let from = cut / 2, to = cut + d.distance(from: c) / 2
    let path = trail.visiblePath(from: from, to: to)
    XCTAssertEqual(path.map(\.count), [2, 2])
    XCTAssertEqual(path.first?.last?.latitude, b.coordinate.latitude)
    XCTAssertEqual(path.last?.first?.latitude, c.coordinate.latitude)
    XCTAssertEqual(try XCTUnwrap(path.first?.first?.longitude), -99.605, accuracy: 0.000001)
    XCTAssertEqual(try XCTUnwrap(path.last?.last?.longitude), -99.595, accuracy: 0.000001)
    XCTAssertEqual(trail.visiblePath(from: to, to: from).first?.first?.longitude, path.last?.last?.longitude)
    XCTAssertNil(trail.progress(near: fix(20.5, -99.6)))
    XCTAssertTrue(trail.visiblePath(from: 10, to: 10).isEmpty)
    XCTAssertEqual(trail.sample(at: to).altitude, 2400)
  }
}
