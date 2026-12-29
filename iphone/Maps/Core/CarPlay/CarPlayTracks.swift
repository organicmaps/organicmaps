import CarPlay
import CoreLocation

/// A route and a road approach to one of its ends are distinct operations.
struct CarPlayTrackChoice: Equatable {
  let id: MWMTrackID
  let reverse: Bool

  private static let entryRadius: CLLocationDistance = 100

  enum Access: Equatable {
    case follow
    case approach
    case unavailable
  }

  static func access(from location: CLLocation?, to endpoint: CLLocation, now: Date = Date()) -> Access {
    guard let fix = CarPlayLocation.reliableFix(location, now: now),
          CLLocationCoordinate2DIsValid(endpoint.coordinate) else { return .unavailable }
    return fix.distance(from: endpoint) <= entryRadius ? .follow : .approach
  }

  var point: MWMRoutePoint? { MWMRouter.trackEndpoint(id, reverse: reverse) }

  func access(to point: MWMRoutePoint) -> Access {
    let end = CLLocation(latitude: point.latitude, longitude: point.longitude)
    return Self.access(from: LocationManager.lastLocation(), to: end)
  }

  var title: String { reverse ? L("dirtroam_reverse") : L("dirtroam_forward") }
  var approachTitle: String { reverse ? L("dirtroam_to_end") : L("dirtroam_to_start") }
}

enum CarPlayLocation {
  static func altitude(_ location: CLLocation?, now: Date = Date()) -> CLLocationDistance? {
    guard let fix = reliableFix(location, now: now),
          (0 ... 30).contains(fix.verticalAccuracy), fix.altitude.isFinite else { return nil }
    return fix.altitude
  }

  static func reliableFix(_ location: CLLocation?, now: Date = Date()) -> CLLocation? {
    guard let location,
          CLLocationCoordinate2DIsValid(location.coordinate),
          (0 ... 30).contains(location.horizontalAccuracy),
          (0 ... 5).contains(now.timeIntervalSince(location.timestamp)) else { return nil }
    return location
  }
}

/// Read-only iPhone display. An older sample is never used for navigation or waypoint capture.
struct PhoneAltitude {
  let meters: Double
  let age: Int?

  private init(meters: Double, elapsed: TimeInterval, cached: Bool = false) {
    self.meters = meters
    age = cached || elapsed > 5 ? max(1, Int(elapsed)) : nil
  }

  init?(_ location: CLLocation?, now: Date = Date()) {
    guard let location else { return nil }
    let elapsed = now.timeIntervalSince(location.timestamp)
    guard (0 ... 60).contains(elapsed),
          let height = CarPlayLocation.altitude(location, now: location.timestamp) else { return nil }
    self.init(meters: height, elapsed: elapsed)
  }

  /// Only the display retains a height and timestamp, never a position or a persisted fix.
  struct Display {
    private var last: (time: Date, height: Double)?
    mutating func read(_ location: CLLocation?, now: Date = Date(), prohibited: Bool = false) -> PhoneAltitude? {
      if prohibited { last = nil; return nil }
      if let location, let valid = PhoneAltitude(location, now: now), location.timestamp >= (last?.time ?? .distantPast) {
        last = (location.timestamp, valid.meters)
        return valid
      }
      guard let sample = last, (0 ... 60).contains(now.timeIntervalSince(sample.time)) else {
        last = nil
        return nil
      }
      // A fresher invalid reading must not make the previous altitude look live.
      return PhoneAltitude(meters: sample.height, elapsed: max(1, now.timeIntervalSince(sample.time)), cached: true)
    }
  }

  @MainActor private static var display = Display()
  @MainActor static func current() -> PhoneAltitude? {
    display.read(LocationManager.lastLocation(), prohibited: LocationManager.isLocationProhibited())
  }
}

enum CarPlayTracks {
  static func list() -> CPListTemplate {
    var rows = [CPListItem]()
    let limit = CPListTemplate.maximumItemCount
    for category in BookmarksManager.shared().sortedUserCategories() {
      guard rows.count < limit else { break }
      for track in category.tracks.prefix(limit - rows.count) {
        let id = track.trackId
        let title = track.trackName.isEmpty ? L("dirtroam_track") : track.trackName
        let distance = DistanceFormatter.distanceString(fromMeters: Double(track.trackLengthMeters))
        let duplicate = category.title.localizedCaseInsensitiveCompare(title) == .orderedSame
        let detail = duplicate || category.title.isEmpty ? distance : "\(distance) · \(category.title)"
        let row = CPListItem(text: title, detailText: detail)
        row.handler = { _, done in
          done()
          guard let actions = actions(for: id, title: title) else {
            CarPlayService.shared.showTrackAlert(L("dirtroam_track_failed"))
            return
          }
          CarPlayService.shared.pushTemplate(actions, animated: true)
        }
        rows.append(row)
      }
    }
    if rows.isEmpty {
      let empty = CPListItem(text: L("dirtroam_no_tracks"), detailText: L("dirtroam_import"))
      empty.isEnabled = false
      rows.append(empty)
    }
    return CPListTemplate(title: L("dirtroam_routes"), sections: [CPListSection(items: rows)])
  }

  private static func actions(for id: MWMTrackID, title: String) -> CPListTemplate? {
    guard let stats = MWMRouter.trackStatistics(id) else { return nil }
    var rows = [CPListItem]()
    for reverse in [false, true] {
      let choice = CarPlayTrackChoice(id: id, reverse: reverse)
      guard let point = choice.point else { return nil }
      let approach = choice.access(to: point) == .approach
      let ascent = reverse ? stats.descent : stats.ascent
      let descent = reverse ? stats.ascent : stats.descent
      let profile = stats.hasElevationInfo ? "\(stats.distance) · ↑ \(ascent) · ↓ \(descent)" : stats.distance
      let row = CPListItem(text: approach ? choice.approachTitle : choice.title,
                           detailText: approach ? choice.title : profile)
      row.handler = { _, done in
        done()
        CarPlayService.shared.selectTrack(choice, approach: approach)
      }
      rows.append(row)
    }
    return CPListTemplate(title: title, sections: [CPListSection(items: rows)])
  }
}
