import CoreLocation

/// Read-only positions on a saved track. No simulated GPS or changes to the navigation session.
@MainActor
struct DirtRoamRouteSteps {
  struct Step {
    let name: String
    let pointID: UInt64?
    let meters: Double
    let coordinate: CLLocationCoordinate2D
  }

  private static let maximumOffset = 100.0
  private let route: RouteReplay
  private let stops: [Step]
  var length: Double { route.length }
  var origin: CLLocationCoordinate2D { route.sample(at: 0).coordinate }

  init?(trackID: MWMTrackID) {
    let manager = BookmarksManager.shared()
    guard manager.areBookmarksLoaded(), manager.hasTrack(trackID) else { return nil }
    let visible = DirtRoamPointFilter.listFilter().ids
    let points = visible?.isEmpty == true ? [] : RouteDetailMap.waypoints(for: trackID)
    self.init(lines: MWMRouter.dirtRouteLines(trackID), points: points.compactMap { point in
      guard visible?.contains(point.id) != false else { return nil }
      return (point.id, point.name, point.coordinate)
    })
  }

  init?(lines: [[CLLocation]], points: [(id: UInt64, name: String, coordinate: CLLocationCoordinate2D)]) {
    guard let route = RouteReplay(lines: lines) else { return nil }
    self.route = route
    var steps = [Step]()
    for point in points {
      let projection = route.nearest(to: point.coordinate)
      guard projection.offset <= Self.maximumOffset else { continue }
      steps.append(Step(name: point.name, pointID: point.id, meters: projection.distance, coordinate: point.coordinate))
    }
    steps.sort {
      if $0.meters == $1.meters { return ($0.pointID ?? 0) < ($1.pointID ?? 0) }
      return $0.meters < $1.meters
    }
    // A named point at the end already represents the destination.
    if steps.last?.meters != route.length {
      let name = NSLocalizedString("dirtroam_route_finish", value: "Fin de ruta", comment: "")
      steps.append(Step(name: name, pointID: nil, meters: route.length, coordinate: route.sample(at: route.length).coordinate))
    }
    stops = steps
  }

  func next(after meters: Double) -> Step? {
    guard meters.isFinite else { return nil }
    let index = firstStopIndex { $0 > meters }
    return index < stops.count ? stops[index] : nil
  }

  /// Match only a saved waypoint at the cursor, never the synthetic end of a track.
  func waypoint(at meters: Double) -> Step? {
    guard meters.isFinite else { return nil }
    let tolerance = 0.001
    let start = firstStopIndex { $0 >= meters - tolerance }
    return stops[start...].lazy.prefix { $0.meters <= meters + tolerance }
      .filter { $0.pointID != nil }
      .min { abs($0.meters - meters) < abs($1.meters - meters) }
  }

  private func firstStopIndex(matching predicate: (Double) -> Bool) -> Int {
    var lower = 0, upper = stops.count
    while lower < upper {
      let middle = (lower + upper) / 2
      if predicate(stops[middle].meters) { upper = middle } else { lower = middle + 1 }
    }
    return lower
  }

  func progress(near fix: CLLocation) -> Double? {
    guard (0 ... Self.maximumOffset).contains(fix.horizontalAccuracy) else { return nil }
    let projection = route.nearest(to: fix.coordinate)
    return projection.offset <= Self.maximumOffset ? projection.distance : nil
  }

  func sample(at meters: Double) -> (coordinate: CLLocationCoordinate2D, heading: Double, altitude: Double?) {
    route.sample(at: meters)
  }

  func visiblePath(from: Double, to: Double) -> [[CLLocationCoordinate2D]] {
    route.visiblePath(from: from, to: to)
  }
}
