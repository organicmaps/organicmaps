import QuartzCore
import CoreLocation
import ImageIO

/// Derived terrain is a preview only. Never write estimates back to recorded altitudes or GPX.
enum RouteTerrain {
  struct Profile {
    let points: [ElevationHeightPoint]
    let ascent: Int
    let descent: Int
    let fromTiles: Bool
    let hasGaps: Bool
  }

  private struct Sample {
    let coordinate: CLLocationCoordinate2D
    let distance: Double
    var height: Double?
  }

  // Bound the number of elevation queries, but keep cumulative distance along the original
  // geometry. A new segment begins at the previous distance, never across a GPS gap.
  private static func samples(_ lines: [[CLLocation]]) async throws -> [[Sample]] {
    var result = [[Sample]]()
    var total = 0.0
    let step = max(1, Int(ceil(Double(lines.reduce(0) { $0 + $1.count }) / 1024)))
    for line in lines where line.count > 1 {
      var segment = [Sample]()
      for (i, location) in line.enumerated() {
        if i.isMultiple(of: 512) { try Task.checkCancellation() }
        guard CLLocationCoordinate2DIsValid(location.coordinate) else { throw URLError(.badURL) }
        if i > 0 { total += location.distance(from: line[i - 1]) }
        if i.isMultiple(of: step) || i == line.count - 1 {
          let h = location.verticalAccuracy >= 0 && location.altitude.isFinite ? location.altitude : nil
          segment.append(Sample(coordinate: location.coordinate, distance: total, height: h))
        }
      }
      if let start = segment.first, total > start.distance { result.append(segment) }
    }
    guard !result.isEmpty, total.isFinite else { throw URLError(.cannotDecodeContentData) }
    return result
  }

  @MainActor
  static func profile(_ lines: [[CLLocation]]) async throws -> Profile {
    var segments = try await samples(lines)
    try Task.checkCancellation()
    guard let owner = MapViewController.shared(), !FrameworkHelper.isFrameworkDestroyed() else {
      throw CancellationError()
    }
    var missing = false
    var deadline = CACurrentMediaTime() + 0.004
    for i in segments.indices {
      for j in segments[i].indices where segments[i][j].height == nil {
        let coordinate = segments[i][j].coordinate
        if let h = owner.dirtElevation(at: coordinate)?.doubleValue, h.isFinite {
          segments[i][j].height = h
        } else {
          missing = true
        }
        if CACurrentMediaTime() > deadline {
          await Task.yield()
          try Task.checkCancellation()
          guard !FrameworkHelper.isFrameworkDestroyed() else { throw CancellationError() }
          deadline = CACurrentMediaTime() + 0.004
        }
      }
    }
    if missing {
      segments = try await fillMissing(segments, online: NetworkPolicy.shared().canUseNetwork)
    }
    try Task.checkCancellation()
    guard !FrameworkHelper.isFrameworkDestroyed() else { throw CancellationError() }
    var up = 0, down = 0
    var points = [ElevationHeightPoint]()
    for segment in segments {
      let heights = try segment.map { sample -> Double in
        guard let h = sample.height, h.isFinite else { throw URLError(.cannotDecodeContentData) }
        points.append(ElevationHeightPoint(distance: sample.distance, altitude: h))
        return h
      }
      let delta = totals(heights)
      up += delta.ascent
      down += delta.descent
    }
    return Profile(points: points, ascent: up, descent: down, fromTiles: missing, hasGaps: segments.count > 1)
  }

  // Only coarse tile IDs leave the device. Neither route coordinates nor waypoint metadata are sent.
  private static func fillMissing(_ segments: [[Sample]], online: Bool) async throws -> [[Sample]] {
    typealias Position = (segment: Int, sample: Int, x: Double, y: Double)
    var requests = [String: [Position]]()
    for zoom in stride(from: 12, through: 0, by: -1) {
      requests.removeAll(keepingCapacity: true)
      let n = Double(1 << zoom)
      for (i, line) in segments.enumerated() {
        for (j, point) in line.enumerated() where point.height == nil {
          let c = point.coordinate
          guard abs(c.latitude) <= 85.05112878 else { throw URLError(.dataNotAllowed) }
          let x = min(n.nextDown, max(0, (c.longitude + 180) / 360 * n))
          let y = min(n.nextDown, max(0, (1 - asinh(tan(c.latitude * .pi / 180)) / .pi) * n / 2))
          let tile = "\(zoom)/\(Int(x))/\(Int(y))"
          requests[tile, default: []].append((i, j, min(255, max(0, (x - floor(x)) * 256 - 0.5)),
                                                   min(255, max(0, (y - floor(y)) * 256 - 0.5))))
        }
      }
      if requests.count <= 12 { break }
    }
    var output = segments
    try await withThrowingTaskGroup(of: (String, [UInt8]).self) { group in
      for key in requests.keys {
        group.addTask { (key, try await tile(key, online: online)) }
      }
      for try await (key, pixels) in group {
        try Task.checkCancellation()
        for p in requests[key] ?? [] {
          output[p.segment][p.sample].height = try height(pixels, x: p.x, y: p.y)
        }
      }
    }
    return output
  }

  private static let cache = URLCache(memoryCapacity: 4 << 20, diskCapacity: 48 << 20, diskPath: "DirtRoamTerrain")
  private static let session: URLSession = {
    let config = URLSessionConfiguration.ephemeral
    config.httpMaximumConnectionsPerHost = 4
    config.timeoutIntervalForResource = 18
    config.urlCache = nil
    return URLSession(configuration: config)
  }()

  private static func tile(_ key: String, online: Bool) async throws -> [UInt8] {
    let url = URL(string: "https://s3.amazonaws.com/elevation-tiles-prod/terrarium/\(key).png")!
    let request = URLRequest(url: url, timeoutInterval: 10)
    if let saved = cache.cachedResponse(for: request), let values = try? decode(saved.data) { return values }
    guard online else { throw URLError(.notConnectedToInternet) }
    let (data, response) = try await session.data(for: request)
    try Task.checkCancellation()
    guard (response as? HTTPURLResponse)?.statusCode == 200 else { throw URLError(.badServerResponse) }
    let values = try decode(data)
    cache.storeCachedResponse(CachedURLResponse(response: response, data: data), for: request)
    return values
  }

  static func decode(_ data: Data) throws -> [UInt8] {
    guard data.count < 1 << 20, let source = CGImageSourceCreateWithData(data as CFData, nil),
          CGImageSourceGetType(source) as String? == "public.png",
          let image = CGImageSourceCreateImageAtIndex(source, 0, nil),
          image.width == 256, image.height == 256 else { throw URLError(.cannotDecodeContentData) }
    var rgba = [UInt8](repeating: 0, count: 256 * 256 * 4)
    try rgba.withUnsafeMutableBytes { buffer in
      guard let context = CGContext(data: buffer.baseAddress, width: 256, height: 256, bitsPerComponent: 8,
                                    bytesPerRow: 1024, space: CGColorSpaceCreateDeviceRGB(),
                                    bitmapInfo: CGBitmapInfo.byteOrder32Big.rawValue | CGImageAlphaInfo.premultipliedLast.rawValue)
      else { throw URLError(.cannotDecodeContentData) }
      context.setBlendMode(.copy)
      context.draw(image, in: CGRect(x: 0, y: 0, width: 256, height: 256))
    }
    return rgba
  }

  // Mapzen Terrarium rows run north to south. Interpolate decoded meters, not byte channels.
  static func height(_ pixels: [UInt8], x: Double, y: Double) throws -> Double {
    guard pixels.count == 256 * 256 * 4, (0...255).contains(x), (0...255).contains(y) else {
      throw URLError(.cannotDecodeContentData)
    }
    func read(_ x: Int, _ y: Int) throws -> Double {
      let i = (y * 256 + x) * 4
      let h = Double(pixels[i]) * 256 + Double(pixels[i + 1]) + Double(pixels[i + 2]) / 256 - 32768
      guard pixels[i + 3] == 255, (-11000...9000).contains(h) else { throw URLError(.cannotDecodeContentData) }
      return h
    }
    let left = Int(x), top = Int(y)
    func row(_ y: Int) throws -> Double {
      let a = try read(left, y)
      return left == 255 || x == Double(left) ? a : a + (try read(left + 1, y) - a) * (x - Double(left))
    }
    let a = try row(top)
    return top == 255 || y == Double(top) ? a : a + (try row(top + 1) - a) * (y - Double(top))
  }

  // Use the same 5 m noise threshold as mapped terrain. Resolve both totals together, including
  // the final residual, so ascent - descent always equals the height change within this segment.
  static func totals(_ heights: [Double]) -> (ascent: Int, descent: Int) {
    guard let first = heights.first else { return (0, 0) }
    var reference = Int(first.rounded())
    var up = 0, down = 0
    for i in heights.indices.dropFirst() {
      let h = Int(heights[i].rounded())
      let delta = h - reference
      if abs(delta) > 5 || i == heights.count - 1 {
        up += max(0, delta)
        down += max(0, -delta)
        reference = h
      }
    }
    return (up, down)
  }
}

/// Shared route geometry. Sampling never publishes a fix to Core Location or the navigation engine.
struct RouteReplay {
  // CLLocation can differ by a few micrometers between reads. Snap cuts within one millimeter.
  private static let tolerance = 0.001

  private struct Leg {
    let from: CLLocation
    let to: CLLocation
    let start: Double
    let end: Double
    let startsSegment: Bool
    let dLon: Double
    let dLat: Double
    let lonScale: Double

    func coordinate(at t: Double) -> CLLocationCoordinate2D {
      if t <= 0 { return from.coordinate }
      if t >= 1 { return to.coordinate }
      return CLLocationCoordinate2D(latitude: from.coordinate.latitude + t * dLat,
                                    longitude: RouteReplay.wrap(from.coordinate.longitude + t * dLon))
    }

    func height(at t: Double) -> Double? {
      let a = from.verticalAccuracy >= 0 && from.altitude.isFinite ? from.altitude : nil
      let b = to.verticalAccuracy >= 0 && to.altitude.isFinite ? to.altitude : nil
      if t <= 0 { return a }
      if t >= 1 { return b }
      guard let a, let b else { return nil }
      return a + (b - a) * t
    }
  }

  private let legs: [Leg]
  let length: Double

  private static func wrap(_ degrees: Double) -> Double {
    if degrees > 180 { return degrees - 360 }
    if degrees < -180 { return degrees + 360 }
    return degrees
  }

  init?(lines: [[CLLocation]]) {
    var segments = [Leg]()
    var total = 0.0
    for line in lines {
      var startsSegment = true
      for (a, b) in zip(line, line.dropFirst()) {
        let p = a.coordinate, q = b.coordinate
        guard CLLocationCoordinate2DIsValid(p), CLLocationCoordinate2DIsValid(q) else {
          startsSegment = true
          continue
        }
        let meters = b.distance(from: a)
        guard meters.isFinite, meters > Self.tolerance else { continue }
        segments.append(Leg(from: a, to: b, start: total, end: total + meters, startsSegment: startsSegment,
                            dLon: Self.wrap(q.longitude - p.longitude), dLat: q.latitude - p.latitude,
                            lonScale: cos((p.latitude + q.latitude) * .pi / 360)))
        total += meters
        startsSegment = false
      }
    }
    guard total > 0 else { return nil }
    legs = segments
    length = total
  }

  private func legIndex(at target: Double) -> Int {
    var lo = 0, hi = legs.count - 1
    // At a GPS gap show the last recorded position until the next leg actually begins.
    while lo < hi {
      let mid = (lo + hi) / 2
      if legs[mid].end + Self.tolerance < target { lo = mid + 1 } else { hi = mid }
    }
    return lo
  }

  func sample(at distance: Double) -> (coordinate: CLLocationCoordinate2D, heading: Double, altitude: Double?) {
    let target = distance.isNaN ? 0 : min(length, max(0, distance))
    let leg = legs[legIndex(at: target)]
    let t = leg.end - target <= Self.tolerance ? 1 : (target - leg.start) / (leg.end - leg.start)
    let degrees = atan2(leg.dLon * leg.lonScale, leg.dLat) * 180 / .pi
    return (leg.coordinate(at: t), degrees < 0 ? degrees + 360 : degrees, leg.height(at: t))
  }

  /// Clip at the exact distances, keeping GPX cuts separate even when two legs share a station.
  func visiblePath(from: Double, to: Double) -> [[CLLocationCoordinate2D]] {
    guard from.isFinite, to.isFinite else { return [] }
    let lower = max(0, min(from, to)), upper = min(length, max(from, to))
    guard lower < upper else { return [] }
    var path = [[CLLocationCoordinate2D]]()
    var line = [CLLocationCoordinate2D]()
    for leg in legs[legIndex(at: lower)...] {
      guard leg.start < upper else { break }
      guard leg.end > lower else { continue }
      if leg.startsSegment, !line.isEmpty {
        path.append(line)
        line = []
      }
      let span = leg.end - leg.start
      if line.isEmpty { line.append(leg.coordinate(at: (lower - leg.start) / span)) }
      line.append(leg.coordinate(at: (upper - leg.start) / span))
    }
    if !line.isEmpty { path.append(line) }
    return from <= to ? path : path.reversed().map { Array($0.reversed()) }
  }

  func nearest(to coordinate: CLLocationCoordinate2D) -> (distance: Double, offset: Double) {
    guard CLLocationCoordinate2DIsValid(coordinate) else { return (0, .infinity) }
    var best = Double.infinity, along = 0.0
    var closest = legs[0].from.coordinate
    // Project onto each short GPX leg in its local tangent plane. Measure the winning offset in meters.
    for leg in legs {
      let dx = leg.dLon * leg.lonScale, dy = leg.dLat
      let x = Self.wrap(coordinate.longitude - leg.from.coordinate.longitude) * leg.lonScale
      let y = coordinate.latitude - leg.from.coordinate.latitude
      let square = dx * dx + dy * dy
      guard square > 0 else { continue }
      let t = min(1, max(0, (x * dx + y * dy) / square))
      let ex = x - t * dx, ey = y - t * dy
      let error = ex * ex + ey * ey
      if error < best {
        best = error
        closest = leg.coordinate(at: t)
        along = leg.start + t * (leg.end - leg.start)
      }
    }
    let projection = CLLocation(latitude: closest.latitude, longitude: closest.longitude)
    return (along, projection.distance(from: CLLocation(latitude: coordinate.latitude, longitude: coordinate.longitude)))
  }
}
