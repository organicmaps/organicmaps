import CoreLocation
import UIKit

/// A playback cursor and the part already travelled. The renderer owns the remaining orange line.
@MainActor
final class DirtRoamPreviewMarker: UIView {
  private let trail = CAShapeLayer()
  private let dashes = CAShapeLayer()
  private let arrow = UIImageView()
  private var steps: DirtRoamRouteSteps?
  private var checkpoint = 0.0
  private var history = [Section]()
  private var lastStation = -1.0
  private var tail = [Section]()
  private var cachedViewport: [CGPoint]?
  private var cachedHistory: CGPath?

  var markerFrame: CGRect {
    guard !isHidden, !arrow.isHidden else { return .null }
    return CGRect(x: arrow.center.x - 32, y: arrow.center.y - 32, width: 64, height: 64)
  }

  override init(frame: CGRect) {
    super.init(frame: frame)
    styleName = TrailStyle.native
    isOpaque = false
    clipsToBounds = true
    isUserInteractionEnabled = false
    accessibilityElementsHidden = true
    isHidden = true
    for line in [trail, dashes] {
      line.fillColor = nil
      line.lineCap = .round
      line.lineJoin = .round
      line.contentsScale = UIScreen.main.scale
      layer.addSublayer(line)
    }
    trail.lineWidth = 7.4
    dashes.strokeColor = UIColor.white.cgColor
    dashes.lineWidth = 1.65
    dashes.lineDashPattern = [4, 9]
    arrow.image = Self.makeArrow()
    arrow.bounds.size = arrow.image?.size ?? .zero
    addSubview(arrow)
  }

  @available(*, unavailable)
  required init?(coder: NSCoder) { fatalError() }

  func configure(_ steps: DirtRoamRouteSteps?) {
    self.steps = steps
    checkpoint = 0
    cachedViewport = nil
    cachedHistory = nil
    lastStation = -1
    history.removeAll()
    tail.removeAll()
    isHidden = true
    trail.path = nil
    dashes.path = nil
  }

  func project(on owner: MapViewController, meters: Double) {
    guard let steps, meters.isFinite, !bounds.isEmpty else { isHidden = true; return }
    let station = min(steps.length, max(0, meters))
    let sample = steps.sample(at: station)
    let point = owner.dirtPoint(latitude: sample.coordinate.latitude, longitude: sample.coordinate.longitude)
    // Append completed pieces once. Seeking backwards rebuilds only up to the new position.
    if station != lastStation {
      let start = floor(station / 250) * 250
      if start < checkpoint {
        checkpoint = 0
        history.removeAll(keepingCapacity: true)
        cachedHistory = nil
      }
      if start > checkpoint {
        history.append(contentsOf: sections(steps.visiblePath(from: checkpoint, to: start)))
        checkpoint = start
        cachedHistory = nil
      }
      tail = sections(steps.visiblePath(from: start, to: station))
      lastStation = station
    }

    CATransaction.begin()
    CATransaction.setDisableActions(true)
    defer { CATransaction.commit() }
    isHidden = false
    // The player may pan back along the trail without the playback cursor in view.
    arrow.isHidden = !bounds.contains(point)
    if !arrow.isHidden {
      arrow.center = point
      arrow.transform = CGAffineTransform(rotationAngle: owner.dirtRoamNorthAngle + CGFloat(sample.heading * .pi / 180))
    }
    trail.frame = bounds
    dashes.frame = bounds
    trail.strokeColor = (traitCollection.userInterfaceStyle == .dark
      ? UIColor(red: 0.58, green: 0.73, blue: 0.65, alpha: 1)
      : UIColor(red: 0.13, green: 0.35, blue: 0.32, alpha: 1)).cgColor
    let path = travelledPath(on: owner)
    trail.path = path
    dashes.path = path
  }

  /// A chunk never spans two GPX segments. Adjacent chunks of one segment share their endpoint.
  private struct Section {
    let points: ArraySlice<CLLocationCoordinate2D>
    let extent: CGRect

    init(_ points: ArraySlice<CLLocationCoordinate2D>) {
      self.points = points
      var box = CGRect.null
      for coordinate in points {
        let point = CGPoint(x: coordinate.longitude, y: coordinate.latitude)
        box = box.union(CGRect(origin: point, size: .zero))
      }
      extent = box
    }
  }

  private func sections(_ lines: [[CLLocationCoordinate2D]]) -> [Section] {
    var result = [Section]()
    for line in lines where line.count > 1 {
      for start in stride(from: 0, to: line.count - 1, by: 96) {
        result.append(Section(line[start ... min(start + 96, line.count - 1)]))
      }
    }
    return result
  }

  private func travelledPath(on owner: MapViewController) -> CGPath {
    let screen = bounds.insetBy(dx: -10, dy: -10)
    let corners = [CGPoint(x: screen.minX, y: screen.minY), CGPoint(x: screen.maxX, y: screen.minY),
                   CGPoint(x: screen.maxX, y: screen.maxY), CGPoint(x: screen.minX, y: screen.maxY)]
    let ground = corners.compactMap { pixel -> CGPoint? in
      let coordinate = owner.dirtCoordinate(at: pixel)
      guard CLLocationCoordinate2DIsValid(coordinate) else { return nil }
      return CGPoint(x: coordinate.longitude, y: coordinate.latitude)
    }
    let area = ground.reduce(CGRect.null) { $0.union(CGRect(origin: $1, size: .zero)) }
    // If the viewport crosses the antimeridian or a corner is above the horizon, use exact projection.
    let bounded = ground.count == 4 && area.width < 180 && !area.isEmpty
    let tolerance = bounded ? min(area.width / screen.width, area.height / screen.height) * 0.22 : 0

    func append(_ sections: [Section], to result: CGMutablePath) {
      for section in sections {
        let box = section.extent
        // Explicit bounds comparisons include perfectly horizontal and vertical lines.
        if bounded && box.width < 180 &&
            (box.maxX < area.minX || box.minX > area.maxX || box.maxY < area.minY || box.minY > area.maxY) {
          continue
        }
        var previous: CLLocationCoordinate2D?
        for index in section.points.indices {
          let coordinate = section.points[index]
          if let previous, index != section.points.endIndex - 1,
             abs(previous.longitude - coordinate.longitude) < tolerance,
             abs(previous.latitude - coordinate.latitude) < tolerance { continue }
          let point = owner.dirtPoint(latitude: coordinate.latitude, longitude: coordinate.longitude)
          guard point.x.isFinite, point.y.isFinite, point != CGPoint(x: -1000, y: -1000) else {
            previous = nil
            continue
          }
          if previous == nil { result.move(to: point) } else { result.addLine(to: point) }
          previous = coordinate
        }
      }
    }

    // Reuse the entire projected history on playback ticks until the camera or the checkpoint changes.
    let viewport = corners + ground
    if cachedHistory == nil || !bounded || cachedViewport != viewport {
      let path = CGMutablePath()
      append(history, to: path)
      cachedHistory = path
      cachedViewport = viewport
    }
    let result = cachedHistory?.mutableCopy() ?? CGMutablePath()
    append(tail, to: result)
    return result
  }

  private static func makeArrow() -> UIImage {
    UIGraphicsImageRenderer(size: CGSize(width: 72, height: 72)).image { renderer in
      let context = renderer.cgContext
      context.translateBy(x: 36, y: 36)
      let pine = UIColor(red: 0.063, green: 0.18, blue: 0.16, alpha: 1)
      context.setFillColor(pine.withAlphaComponent(0.21).cgColor)
      context.fillEllipse(in: CGRect(x: -32, y: -32, width: 64, height: 64))
      context.setShadow(offset: CGSize(width: 0, height: 1), blur: 6, color: pine.cgColor)
      let arrow = UIBezierPath()
      arrow.move(to: CGPoint(x: 0, y: -24))
      arrow.addLine(to: CGPoint(x: 16, y: 17))
      arrow.addLine(to: CGPoint(x: 0, y: 11))
      arrow.addLine(to: CGPoint(x: -16, y: 17))
      arrow.close()
      arrow.lineJoinStyle = .round
      arrow.lineWidth = 3
      UIColor.white.setStroke()
      pine.setFill()
      context.addPath(arrow.cgPath)
      context.setLineWidth(arrow.lineWidth)
      context.setLineJoin(.round)
      context.drawPath(using: .fillStroke)
      context.setShadow(offset: .zero, blur: 0, color: nil)
      arrow.apply(CGAffineTransform(scaleX: 0.49, y: 0.49))
      TrailStyle.orange.setFill()
      arrow.fill()
    }.withRenderingMode(.alwaysOriginal)
  }
}
