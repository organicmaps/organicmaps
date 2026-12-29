import UIKit

/// The outline controls use the same 24-point grid as the map's add-pin button.
enum DirtRoamMapIcons {
  private static func outline(_ draw: (CGContext) -> Void) -> UIImage {
    UIGraphicsImageRenderer(size: CGSize(width: 24, height: 24)).image { renderer in
      let c = renderer.cgContext
      c.setLineWidth(2)
      c.setLineCap(.round)
      c.setLineJoin(.round)
      draw(c)
      c.strokePath()
    }.withRenderingMode(.alwaysTemplate)
  }

  static let layers = outline { c in
    c.move(to: CGPoint(x: 2, y: 7))
    c.addLine(to: CGPoint(x: 12, y: 2))
    c.addLine(to: CGPoint(x: 22, y: 7))
    c.addLine(to: CGPoint(x: 12, y: 12))
    c.closePath()
    for y: CGFloat in [12, 17] {
      c.move(to: CGPoint(x: 2, y: y))
      c.addLine(to: CGPoint(x: 12, y: y + 5))
      c.addLine(to: CGPoint(x: 22, y: y))
    }
  }

  static let inclination = outline { c in
    c.addArc(center: CGPoint(x: 12, y: 14), radius: 10, startAngle: .pi * 5 / 6, endAngle: .pi * 13 / 6, clockwise: false)
    c.move(to: CGPoint(x: 12, y: 14))
    c.addLine(to: CGPoint(x: 16, y: 10))
  }

  static let recenter = outline { c in
    c.move(to: CGPoint(x: 3, y: 11))
    c.addLine(to: CGPoint(x: 22, y: 2))
    c.addLine(to: CGPoint(x: 13, y: 21))
    c.addLine(to: CGPoint(x: 11, y: 13))
    c.closePath()
  }

  static let mountain = outline { c in
    c.move(to: CGPoint(x: 2, y: 20))
    c.addLine(to: CGPoint(x: 8, y: 4))
    c.addLine(to: CGPoint(x: 13, y: 12))
    c.addLine(to: CGPoint(x: 18, y: 7))
    c.addLine(to: CGPoint(x: 22, y: 20))
    c.closePath()
    c.move(to: CGPoint(x: 5, y: 13))
    c.addLine(to: CGPoint(x: 9, y: 13))
    c.addLine(to: CGPoint(x: 14, y: 16))
    c.addLine(to: CGPoint(x: 20, y: 16))
  }

  static let play = outline { c in
    c.move(to: CGPoint(x: 6, y: 4))
    c.addLine(to: CGPoint(x: 20, y: 12))
    c.addLine(to: CGPoint(x: 6, y: 20))
    c.closePath()
  }

  static let pause = outline { c in
    c.setLineWidth(3)
    for x: CGFloat in [8, 16] {
      c.move(to: CGPoint(x: x, y: 5))
      c.addLine(to: CGPoint(x: x, y: 19))
    }
  }

  static let map = outline { c in
    c.move(to: CGPoint(x: 3, y: 6))
    for p in [CGPoint(x: 9, y: 3), CGPoint(x: 15, y: 6), CGPoint(x: 21, y: 3),
              CGPoint(x: 21, y: 18), CGPoint(x: 15, y: 21), CGPoint(x: 9, y: 18), CGPoint(x: 3, y: 21)] {
      c.addLine(to: p)
    }
    c.closePath()
    c.move(to: CGPoint(x: 9, y: 3))
    c.addLine(to: CGPoint(x: 9, y: 18))
    c.move(to: CGPoint(x: 15, y: 6))
    c.addLine(to: CGPoint(x: 15, y: 21))
  }
}

/// Rotate the needle with the projected viewport, including when the user rotates the map by hand.
final class DirtRoamCompass: UIView {
  private let needle = UIView()
  private let letter = UILabel()
  private var lastAngle: CGFloat?

  init() {
    super.init(frame: CGRect(x: 0, y: 0, width: 46, height: 46))
    isUserInteractionEnabled = false
    accessibilityElementsHidden = true
    needle.frame = bounds
    addSubview(needle)
    for (tip, color) in [(CGFloat(11), TrailStyle.orange), (CGFloat(36), TrailStyle.pageInk)] {
      let shape = CAShapeLayer()
      let path = UIBezierPath()
      path.move(to: CGPoint(x: 23, y: tip))
      path.addLine(to: CGPoint(x: 17.5, y: 24))
      path.addLine(to: CGPoint(x: 28.5, y: 24))
      path.close()
      shape.path = path.cgPath
      shape.fillColor = color.resolvedColor(with: traitCollection).cgColor
      needle.layer.addSublayer(shape)
    }
    letter.styleName = TrailStyle.native
    letter.text = "N"
    letter.textAlignment = .center
    letter.font = .systemFont(ofSize: 9, weight: .bold)
    letter.textColor = TrailStyle.pageInk
    letter.bounds.size = CGSize(width: 12, height: 11)
    addSubview(letter)
    rotate(to: 0)
  }

  @available(*, unavailable)
  required init?(coder: NSCoder) { fatalError() }

  override func traitCollectionDidChange(_ previous: UITraitCollection?) {
    super.traitCollectionDidChange(previous)
    (needle.layer.sublayers?.last as? CAShapeLayer)?.fillColor = TrailStyle.pageInk.resolvedColor(with: traitCollection).cgColor
  }

  func rotate(to angle: CGFloat) {
    guard angle.isFinite, lastAngle != angle else { return }
    lastAngle = angle
    needle.transform = CGAffineTransform(rotationAngle: angle)
    letter.center = CGPoint(x: 23 + 16.5 * sin(angle), y: 23 - 16.5 * cos(angle))
  }
}
