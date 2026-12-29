import CoreMotion
import UIKit
import simd

// Sensor axes are fixed to the device even when iOS rotates its interface.
struct DirtRoamMount {
  typealias Vector = SIMD3<Double>
  let flat: Bool
  let topEdge: Int
  var zero: Vector?

  private var right: Vector {
    switch topEdge {
    case 1: return Vector(0, -1, 0)
    case 2: return Vector(0, 1, 0)
    case 3: return Vector(-1, 0, 0)
    default: return Vector(1, 0, 0)
    }
  }

  var nominalUp: Vector {
    flat ? Vector(0, 0, 1) : simd_cross(Vector(0, 0, 1), right)
  }

  static func normalizedUp(_ raw: Vector) -> Vector? {
    guard (0.9 ... 1.1).contains(simd_length(raw)) else { return nil }
    return simd_normalize(raw)
  }

  func angles(up: Vector) -> (pitch: Double, roll: Double)? {
    let vertical = zero ?? nominalUp
    // Resolve pitch and roll in the reference plane, including tilted mounts. When
    // the phone's right edge is vertical its projection cannot define a direction.
    let z = simd_dot(up, vertical)
    guard z > 0.25 else { return nil }
    let lateral = right - simd_dot(right, vertical) * vertical
    let side = simd_length(lateral) > 0.1 ? simd_normalize(lateral)
      : simd_normalize(simd_cross(simd_cross(nominalUp, right), vertical))
    let ahead = simd_cross(vertical, side)
    let x = simd_dot(up, side)
    let y = simd_dot(up, ahead)
    return (atan2(y, hypot(x, z)) * 180 / .pi, atan2(-x, z) * 180 / .pi)
  }
}

// Start sampling after the tap. Discard a window interrupted by a bump, a
// gradual change in attitude, or a gap in the Core Motion sample stream.
struct DirtRoamZeroCapture {
  typealias Vector = DirtRoamMount.Vector
  let started: TimeInterval
  private var first: TimeInterval?
  private var last: TimeInterval?
  private var sum = Vector.zero

  init(started: TimeInterval) { self.started = started }

  mutating func sample(up: Vector, acceleration: Double, rotation: Double, at time: TimeInterval) -> Vector? {
    guard time >= started, time > (last ?? -.infinity) else { return nil }
    let stable = acceleration < 0.05 && rotation < 0.08
    if !stable || time - (last ?? time) > 0.3 ||
        (first != nil && simd_dot(up, simd_normalize(sum)) < cos(.pi / 360)) {
      first = nil
      sum = .zero
    }
    last = time
    guard stable else { return nil }
    if first == nil { first = time }
    sum += up
    guard let first, time - first >= 0.65 else { return nil }
    return simd_normalize(sum)
  }
}

private enum MotionPalette {
  static let graphite = UIColor(white: 0.105, alpha: 1)
  static let background = UIColor { $0.userInterfaceStyle == .dark ? graphite : .white }
  static let ink = UIColor { $0.userInterfaceStyle == .dark ? .white : graphite }
  static let panel = UIColor { UIColor(white: $0.userInterfaceStyle == .dark ? 0.17 : 0.95, alpha: 1) }
}

@objc(DirtRoamMotion)
final class DirtRoamMotion: DirtRoamPage {
  static func presentCard(from host: UIViewController) {
    DirtRoamPanels.presentCard(DirtRoamMotion(), from: host)
  }

  private let motion = CMMotionManager()
  private let pitch = InclinationDial(rear: false)
  private let roll = InclinationDial(rear: true)
  private let position = UISegmentedControl(items: ["En el tablero", "En plano"])
  private let edge = UISegmentedControl(items: ["Arriba", "Izq.", "Der.", "Abajo"])
  private let status = UILabel()
  private let directions = UILabel()
  private let calibrate = UIButton(type: .system)
  private let reset = UIButton(type: .system)
  private var timer: Timer?
  private var capture: DirtRoamZeroCapture?
  private let referenceKey = "DirtRoam.mount.zero.v1"
  private var mount = DirtRoamMount(flat: UserDefaults.standard.bool(forKey: "DirtRoam.mount.flat"),
                                    topEdge: UserDefaults.standard.integer(forKey: "DirtRoam.mount.edge"))

  override func viewDidLoad() {
    super.viewDidLoad()
    title = "Inclinación"
    view.styleName = TrailStyle.native
    if let saved = UserDefaults.standard.dictionary(forKey: referenceKey),
       saved["flat"] as? Bool == mount.flat, saved["edge"] as? Int == mount.topEdge,
       saved["vehicle"] as? String == TrailStyle.vehicle,
       let v = saved["up"] as? [Double], v.count == 3 {
      mount.zero = DirtRoamMount.normalizedUp(SIMD3(v[0], v[1], v[2]))
    }
    view.backgroundColor = MotionPalette.background
    navigationItem.largeTitleDisplayMode = .never

    let scroll = UIScrollView()
    scroll.styleName = TrailStyle.native
    scroll.translatesAutoresizingMaskIntoConstraints = false
    scroll.contentInsetAdjustmentBehavior = .never
    view.addSubview(scroll)
    let safe = view.safeAreaLayoutGuide
    let stack = UIStackView()
    stack.axis = .vertical
    stack.spacing = 10
    stack.translatesAutoresizingMaskIntoConstraints = false
    scroll.addSubview(stack)
    let guide = scroll.contentLayoutGuide
    let preferredWidth = scroll.widthAnchor.constraint(equalTo: safe.widthAnchor)
    preferredWidth.priority = UILayoutPriority(999)
    NSLayoutConstraint.activate([
      scroll.centerXAnchor.constraint(equalTo: safe.centerXAnchor),
      scroll.widthAnchor.constraint(lessThanOrEqualTo: safe.widthAnchor),
      scroll.widthAnchor.constraint(lessThanOrEqualToConstant: 570), preferredWidth,
      scroll.topAnchor.constraint(equalTo: safe.topAnchor),
      scroll.bottomAnchor.constraint(equalTo: safe.bottomAnchor),
      guide.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor),
      stack.leadingAnchor.constraint(equalTo: guide.leadingAnchor, constant: 18),
      stack.trailingAnchor.constraint(equalTo: guide.trailingAnchor, constant: -18),
      stack.topAnchor.constraint(equalTo: guide.topAnchor, constant: 16),
      stack.bottomAnchor.constraint(equalTo: guide.bottomAnchor, constant: -22),
    ])

    func label(_ title: String, style: UIFont.TextStyle = .subheadline, into label: UILabel = UILabel()) {
      label.styleName = TrailStyle.native
      label.font = .preferredFont(forTextStyle: style)
      label.adjustsFontForContentSizeCategory = true
      label.textColor = MotionPalette.ink
      label.text = title
      label.numberOfLines = 0
      label.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
      stack.addArrangedSubview(label)
    }
    var config = UIButton.Configuration.filled()
    config.image = UIImage(systemName: "scope")
    config.imagePadding = 8
    config.baseBackgroundColor = TrailStyle.orange
    config.baseForegroundColor = MotionPalette.graphite
    config.cornerStyle = .large
    config.titleLineBreakMode = .byWordWrapping
    calibrate.styleName = TrailStyle.native
    calibrate.configuration = config
    calibrate.heightAnchor.constraint(greaterThanOrEqualToConstant: 50).isActive = true
    calibrate.addTarget(self, action: #selector(setZero), for: .touchUpInside)
    calibrate.accessibilityHint = "Con el vehículo detenido, usa la posición actual del iPhone como cero."
    reset.styleName = TrailStyle.native
    reset.setTitle("Restablecer", for: .normal)
    reset.accessibilityLabel = "Borrar el cero guardado"
    reset.tintColor = MotionPalette.ink
    reset.addTarget(self, action: #selector(clearZero), for: .touchUpInside)
    let actions = UIStackView(arrangedSubviews: [calibrate, reset])
    actions.spacing = 12
    calibrate.setContentHuggingPriority(.defaultLow, for: .horizontal)
    reset.setContentHuggingPriority(.required, for: .horizontal)
    let resetHeight = reset.heightAnchor.constraint(greaterThanOrEqualToConstant: 44)
    resetHeight.priority = .defaultHigh
    resetHeight.isActive = true
    if traitCollection.preferredContentSizeCategory.isAccessibilityCategory { actions.axis = .vertical }
    let gauges = UIStackView(arrangedSubviews: [pitch, roll])
    gauges.distribution = .fillEqually
    gauges.backgroundColor = MotionPalette.panel
    gauges.layer.cornerRadius = 24
    gauges.layer.cornerCurve = .continuous
    gauges.clipsToBounds = true
    stack.addArrangedSubview(gauges)
    label("Buscando el sensor del iPhone…", style: .footnote, into: status)
    status.textAlignment = .center
    stack.addArrangedSubview(actions)
    label(TrailStyle.vehicle, style: .headline)
    label("Con el vehículo detenido, fija el cero incluso en una pendiente. Los grados indican el cambio desde esa posición, no la pendiente real.", style: .footnote)
    label("Montaje del iPhone", style: .headline)
    position.accessibilityLabel = "Montaje del iPhone"
    edge.accessibilityLabel = "Posición del borde superior del iPhone"
    position.selectedSegmentIndex = mount.flat ? 1 : 0
    edge.selectedSegmentIndex = mount.topEdge
    for control in [position, edge] {
      if control === edge { label("", into: directions) }
      control.addTarget(self, action: #selector(mountChanged), for: .valueChanged)
      control.styleName = TrailStyle.native
      control.setTitleTextAttributes([.foregroundColor: MotionPalette.ink], for: .normal)
      control.selectedSegmentTintColor = TrailStyle.orange
      control.setTitleTextAttributes([.foregroundColor: MotionPalette.graphite], for: .selected)
      stack.addArrangedSubview(control)
    }
    label("Alinea el iPhone con el vehículo. Si mueves el soporte, vuelve a fijar el cero.", style: .footnote)
    label("Los ángulos son estimaciones del iPhone. Una lectura positiva indica frente arriba o lado derecho abajo. No indican límites seguros de conducción.",
          style: .footnote)
    refreshInstructions()
    let center = NotificationCenter.default
    center.addObserver(self, selector: #selector(start), name: UIApplication.didBecomeActiveNotification, object: nil)
    center.addObserver(self, selector: #selector(stop), name: UIApplication.willResignActiveNotification, object: nil)
  }

  override func viewDidAppear(_ animated: Bool) {
    super.viewDidAppear(animated)
    view.backgroundColor = MotionPalette.background
    start()
  }

  override func viewWillDisappear(_ animated: Bool) {
    super.viewWillDisappear(animated)
    stop()
  }

  @objc private func start() {
    guard timer == nil, viewIfLoaded?.window != nil,
          UIApplication.shared.applicationState == .active else { return }
    guard motion.isDeviceMotionAvailable else {
      unavailable("Este dispositivo no ofrece datos de movimiento.")
      return
    }
    motion.deviceMotionUpdateInterval = 1 / 20
    motion.startDeviceMotionUpdates()
    let ticker = Timer(timeInterval: 0.1, repeats: true) { [weak self] _ in self?.refresh() }
    timer = ticker
    RunLoop.main.add(ticker, forMode: .common)
  }

  @objc private func stop() {
    timer?.invalidate()
    timer = nil
    motion.stopDeviceMotionUpdates()
    unavailable("Lectura en pausa")
  }

  private func unavailable(_ reason: String) {
    capture = nil
    updateActions()
    calibrate.isEnabled = false
    status.text = reason
    pitch.show(nil)
    roll.show(nil)
  }

  @objc private func mountChanged() {
    mount = DirtRoamMount(flat: position.selectedSegmentIndex == 1, topEdge: edge.selectedSegmentIndex)
    UserDefaults.standard.set(mount.flat, forKey: "DirtRoam.mount.flat")
    UserDefaults.standard.set(mount.topEdge, forKey: "DirtRoam.mount.edge")
    refreshInstructions()
    clearZero()
  }

  private func refreshInstructions() {
    edge.setTitle(mount.flat ? "Frente" : "Arriba", forSegmentAt: 0)
    edge.setTitle(mount.flat ? "Atrás" : "Abajo", forSegmentAt: 3)
    directions.text = mount.flat ? "Con la pantalla hacia arriba, ¿hacia dónde apunta el borde superior?"
                                 : "Con la pantalla hacia ti, ¿dónde queda el borde superior?"
    updateActions()
    calibrate.isEnabled = false
  }

  private func updateActions() {
    reset.isHidden = mount.zero == nil
    calibrate.configuration?.title = capture != nil ? "Cancelar calibración"
      : (mount.zero == nil ? "Fijar cero aquí" : "Volver a fijar cero")
  }

  @objc private func clearZero() {
    capture = nil
    mount.zero = nil
    UserDefaults.standard.removeObject(forKey: referenceKey)
    updateActions()
    refresh()
  }

  @objc private func setZero() {
    capture = capture == nil ? DirtRoamZeroCapture(started: ProcessInfo.processInfo.systemUptime) : nil
    updateActions()
    refresh()
  }

  private func refresh() {
    guard motion.isDeviceMotionAvailable else { return }
    let now = ProcessInfo.processInfo.systemUptime
    guard let sample = motion.deviceMotion, (0 ..< 1).contains(now - sample.timestamp) else {
      unavailable("Sin lectura reciente del iPhone")
      return
    }
    let g = sample.gravity
    guard let up = DirtRoamMount.normalizedUp(SIMD3(-g.x, -g.y, -g.z)) else {
      unavailable("Sin lectura válida del iPhone")
      return
    }
    // An arbitrary mounting angle can prevent an uncalibrated reading, never calibration.
    calibrate.isEnabled = true
    if let start = capture?.started {
      let acc = sample.userAcceleration
      let rate = sample.rotationRate
      if now - start > 8 {
        capture = nil
        updateActions()
        UIAccessibility.post(notification: .announcement, argument: "No se pudo fijar el cero. Mantén el iPhone quieto.")
      } else if let zero = capture?.sample(up: up, acceleration: simd_length(SIMD3(acc.x, acc.y, acc.z)),
                                            rotation: simd_length(SIMD3(rate.x, rate.y, rate.z)), at: sample.timestamp) {
        mount.zero = zero
        UserDefaults.standard.set(["flat": mount.flat, "edge": mount.topEdge, "vehicle": TrailStyle.vehicle,
                                   "up": [zero.x, zero.y, zero.z]] as [String: Any], forKey: referenceKey)
        capture = nil
        updateActions()
        UINotificationFeedbackGenerator().notificationOccurred(.success)
        UIAccessibility.post(notification: .announcement, argument: "Cero relativo guardado")
      }
    }
    let values = mount.angles(up: up)
    pitch.show(values?.pitch)
    roll.show(values?.roll)
    if capture != nil {
      status.text = "Mantén el iPhone quieto…"
    } else if values == nil {
      status.text = mount.zero == nil ? "Detente y fija el cero en esta posición." : "Fuera del rango de lectura"
    } else {
      status.text = mount.zero == nil ? "Sin calibrar · Detente antes de fijar el cero" : "Ángulos relativos al cero guardado"
    }
  }
}

private final class InclinationDial: UIView {
  private let rear: Bool
  private let vehicle = TrailStyle.vehicle
  private let value = UILabel()
  private var angle: Double?
  private let dial = UIView()

  init(rear: Bool) {
    self.rear = rear
    super.init(frame: .zero)
    isOpaque = false
    backgroundColor = .clear
    clearsContextBeforeDrawing = true
    contentMode = .redraw
    dial.translatesAutoresizingMaskIntoConstraints = false
    addSubview(dial)
    let name = UILabel()
    name.styleName = TrailStyle.native
    value.styleName = TrailStyle.native
    name.text = rear ? "Balanceo" : "Cabeceo"
    name.font = .preferredFont(forTextStyle: .subheadline)
    name.textColor = MotionPalette.ink
    name.adjustsFontForContentSizeCategory = true
    name.numberOfLines = 0
    name.textAlignment = .center
    value.textColor = MotionPalette.ink
    value.textAlignment = .center
    value.font = .monospacedDigitSystemFont(ofSize: 30, weight: .bold)
    value.adjustsFontSizeToFitWidth = true
    let labels = UIStackView(arrangedSubviews: [value, name])
    labels.axis = .vertical
    labels.translatesAutoresizingMaskIntoConstraints = false
    addSubview(labels)
    NSLayoutConstraint.activate([
      dial.leadingAnchor.constraint(equalTo: leadingAnchor),
      dial.trailingAnchor.constraint(equalTo: trailingAnchor),
      dial.topAnchor.constraint(equalTo: topAnchor, constant: 12),
      dial.heightAnchor.constraint(equalTo: dial.widthAnchor, multiplier: 0.79),
      labels.leadingAnchor.constraint(equalTo: leadingAnchor, constant: 6),
      labels.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -6),
      labels.topAnchor.constraint(equalTo: dial.bottomAnchor),
      labels.bottomAnchor.constraint(equalTo: bottomAnchor, constant: -16),
    ])
    isAccessibilityElement = true
    accessibilityLabel = name.text
    accessibilityTraits = [.staticText, .updatesFrequently]
    show(nil)
  }

  required init?(coder: NSCoder) { fatalError() }

  func show(_ degrees: Double?) {
    let rounded = degrees.map { ($0 * 10).rounded() / 10 }
    guard value.text == nil || rounded != angle else { return }
    angle = rounded
    value.text = rounded.map { $0 == 0 ? "0.0°" : String(format: "%+.1f°", $0) } ?? "—"
    accessibilityValue = rounded == nil ? "Sin lectura" : value.text
    setNeedsDisplay()
  }

  override func draw(_ rect: CGRect) {
    guard let c = UIGraphicsGetCurrentContext() else { return }
    // Redraw from an empty transparent layer, including when sensor data is lost.
    c.clear(rect)
    let scale = bounds.width / 200
    let ink = MotionPalette.ink
    let orange = TrailStyle.orange
    let shadow = UIColor(white: 0.05, alpha: 1)
    let glass = UIColor(white: 0.42, alpha: 1)
    c.translateBy(x: bounds.midX, y: 12 + 90 * scale)
    c.scaleBy(x: scale, y: scale)
    c.setLineCap(.round)
    func line(_ x: CGFloat, _ y: CGFloat, _ x2: CGFloat, _ y2: CGFloat, _ color: UIColor, _ width: CGFloat = 2) {
      c.move(to: CGPoint(x: x, y: y))
      c.addLine(to: CGPoint(x: x2, y: y2))
      c.setStrokeColor(color.cgColor)
      c.setLineWidth(width)
      c.strokePath()
    }
    func polygon(_ points: [(CGFloat, CGFloat)], _ color: UIColor) {
      c.addLines(between: points.map { CGPoint(x: $0.0, y: $0.1) })
      c.closePath()
      c.setFillColor(color.cgColor)
      c.fillPath()
    }
    func wheel(_ x: CGFloat, _ y: CGFloat, _ radius: CGFloat) {
      let circle = CGRect(x: x - radius, y: y - radius, width: 2 * radius, height: 2 * radius)
      c.setFillColor(shadow.cgColor)
      c.fillEllipse(in: circle)
      c.setLineWidth(1.8)
      c.setStrokeColor(ink.cgColor)
      c.strokeEllipse(in: circle)
      c.setFillColor(UIColor.systemGray.cgColor)
      c.fillEllipse(in: circle.insetBy(dx: radius / 2, dy: radius / 2))
    }
    for tick in stride(from: -75, through: 75, by: 5) {
      c.saveGState()
      c.rotate(by: CGFloat(tick) * .pi / 180)
      line(0, -86, 0, tick % 15 == 0 ? -74 : -80, tick == 0 ? orange : ink.withAlphaComponent(0.72))
      c.restoreGState()
    }
    c.setLineDash(phase: 0, lengths: [4, 5])
    line(-89, 0, 89, 0, ink.withAlphaComponent(0.45), 1.5)
    c.setLineDash(phase: 0, lengths: [])
    guard let angle else { return }
    c.rotate(by: CGFloat(rear ? angle : -angle) * .pi / 180)
    polygon([(0, -80), (-5, -66), (5, -66)], orange)
    line(-64, 0, 64, 0, orange, 3)
    c.translateBy(x: 0, y: -26)
    let roof: CGFloat = vehicle.contains("Defender") || vehicle.contains("Grenadier") ? -28 : -24
    if rear {
      for x: CGFloat in [-26, 26] {
        line(x, 6, x, 18, shadow, 14)
        line(x, -10, 1.48 * x, -10, ink, 4)
      }
      polygon([(-32, 15), (-32, -7), (-27, roof), (27, roof), (32, -7), (32, 15)], ink)
      polygon([(-25, -7), (-22, roof + 5), (22, roof + 5), (25, -7)], glass)
      for x: CGFloat in [-26, 26] { line(x, -1, x, 8, orange, 6) }
      line(-34, 15, 34, 15, shadow, 5)
      if vehicle.contains("Bronco") { line(-17, 2, 17, 2, shadow, 4) } else { wheel(0, 0, 14) }
    } else {
      let short = vehicle.contains("3 puertas") || vehicle.hasSuffix(" 90")
      let w: CGFloat = short ? 33 : vehicle.hasSuffix(" 130") ? 49 : vehicle.contains("Jimny") ? 41 : 45
      line(-w - 11, -10, -w - 11, 3, shadow, 9)
      polygon([(-w - 8, 13), (-w - 8, roof), (w - 18, roof), (w - 8, -8), (w + 9, -6), (w + 9, 13)], ink)
      polygon([(-w - 3, -7), (-w - 3, roof + 5), (w - 21, roof + 5), (w - 14, -7)], glass)
      for x in short ? [w - 33] : [w - 32, -w + 14] {
        line(x, roof + 3, x, -6, ink, 3)
        line(x, -5, x, 10, glass, 1)
      }
      line(-w - 9, 12, w + 11, 12, shadow, 3)
      for x in [w + 5, -w - 5] { line(x, -2, x, 3, orange, 4) }
      wheel(-w + 8, 15, 11)
      wheel(w - 6, 15, 11)
    }
  }
}
