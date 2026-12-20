import UIKit

/// Draws lane arrows for the phone and CarPlay. Lanes are physical, so they are never mirrored for RTL.
enum LanesRenderer {
  private static let notRecommendedAlpha: CGFloat = 0.38
  /// The preferred lane is a dark arrow on a bright tile to stand out on the phone panel in both themes and on CarPlay.
  private static let preferredTileColor = UIColor(red: 1, green: 0.84, blue: 0.04, alpha: 1)
  private static let preferredArrowColor = UIColor(white: 0.1, alpha: 1)
  /// Arrows are designed on a square canvas of this size.
  private static let canvasSize: CGFloat = 24
  private static let lineWidth: CGFloat = 3

  /// Draws lanes in a row of square cells, shrunk to fit and centered in `rect`.
  /// Template images keep only the opacity, so they can't have tiles.
  static func draw(_ lanes: [RouteLane], in rect: CGRect, color: UIColor, showsPreferred: Bool = true, context: CGContext) {
    guard !lanes.isEmpty else { return }
    let side = min(rect.height, rect.width / CGFloat(lanes.count))
    var origin = CGPoint(x: rect.midX - side * CGFloat(lanes.count) / 2, y: rect.midY - side / 2)
    for lane in lanes {
      context.saveGState()
      context.translateBy(x: origin.x, y: origin.y)
      context.scaleBy(x: side / canvasSize, y: side / canvasSize)
      draw(lane, color: color, showsPreferred: showsPreferred, context: context)
      context.restoreGState()
      origin.x += side
    }
  }

  static func image(for lanes: [RouteLane], size: CGSize, color: UIColor, showsPreferred: Bool = true) -> UIImage {
    UIGraphicsImageRenderer(size: size).image {
      draw(lanes, in: CGRect(origin: .zero, size: size), color: color, showsPreferred: showsPreferred,
           context: $0.cgContext)
    }
  }

  private static func draw(_ lane: RouteLane, color: UIColor, showsPreferred: Bool, context: CGContext) {
    var color = color
    if lane.isPreferred, showsPreferred {
      color = preferredArrowColor
      let tile = CGRect(x: 0, y: 0, width: canvasSize, height: canvasSize).insetBy(dx: 0.5, dy: 0.5)
      context.setFillColor(preferredTileColor.cgColor)
      context.addPath(CGPath(roundedRect: tile, cornerWidth: 5, cornerHeight: 5, transform: nil))
      context.fillPath()
    }
    context.setStrokeColor(color.cgColor)
    context.setFillColor(color.cgColor)
    context.setLineWidth(lineWidth)
    context.setLineJoin(.round)

    let others = lane.directions.filter { $0 != lane.recommendedDirection }
    if !others.isEmpty {
      // The layer keeps overlapping stems from adding up to a brighter color.
      context.setAlpha(notRecommendedAlpha)
      context.beginTransparencyLayer(auxiliaryInfo: nil)
      others.forEach { drawArrow($0, context: context) }
      context.endTransparencyLayer()
      context.setAlpha(1)
    }
    if lane.isRecommended {
      drawArrow(lane.recommendedDirection, context: context)
    }
  }

  private static func drawArrow(_ direction: RouteLaneDirection, context: CGContext) {
    let angle = direction.angle
    context.saveGState()
    defer { context.restoreGState() }
    if angle < 0 {
      context.translateBy(x: canvasSize, y: 0)
      context.scaleBy(x: -1, y: 1)
    }

    // The right-hand shape, ending at the base of the arrowhead.
    let path = CGMutablePath()
    path.move(to: CGPoint(x: 12, y: 22))
    let end: CGPoint
    switch abs(angle) {
    case 0:
      end = CGPoint(x: 12, y: 8)
      path.addLine(to: end)
    case 45:
      end = CGPoint(x: 16, y: 9.5)
      path.addLine(to: CGPoint(x: 12, y: 16))
      path.addQuadCurve(to: end, control: CGPoint(x: 12, y: 13.5))
    case 90:
      end = CGPoint(x: 16.5, y: 10)
      path.addLine(to: CGPoint(x: 12, y: 14))
      path.addQuadCurve(to: end, control: CGPoint(x: 12, y: 10))
    case 135:
      end = CGPoint(x: 17, y: 12)
      path.addLine(to: CGPoint(x: 12, y: 10))
      path.addQuadCurve(to: end, control: CGPoint(x: 12, y: 7))
    default:
      end = CGPoint(x: 18.5, y: 13)
      path.addLine(to: CGPoint(x: 12, y: 8.25))
      path.addArc(center: CGPoint(x: 15.25, y: 8.25), radius: 3.25, startAngle: .pi, endAngle: 0, clockwise: false)
      path.addLine(to: end)
    }
    context.addPath(path)
    context.strokePath()

    context.translateBy(x: end.x, y: end.y)
    context.rotate(by: abs(angle) * .pi / 180)
    context.move(to: CGPoint(x: -4.5, y: 0.5))
    context.addLine(to: CGPoint(x: 0, y: -5.5))
    context.addLine(to: CGPoint(x: 4.5, y: 0.5))
    context.closePath()
    context.fillPath()
  }
}
