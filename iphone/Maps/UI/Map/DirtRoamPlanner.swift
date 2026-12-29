import CoreLocation
import UIKit

/// Each anchor stores its incoming leg. A nil road is unresolved, never a straight shortcut.
struct DirtRoamDraft: Equatable {
  enum Leg: Equatable {
    case direct
    case road([CLLocation]?)

    var recalculated: Leg {
      if case .road = self { return .road(nil) }
      return .direct
    }

    var isPending: Bool {
      if case .road(nil) = self { return true }
      return false
    }
  }

  struct Anchor: Equatable {
    var location: CLLocation
    var name: String?
    var incoming: Leg = .direct
  }

  private(set) var anchors = [Anchor]()
  private(set) var closed = false
  var pending: Int? { anchors.indices.first { anchors[$0].incoming.isPending } }
  var canSave: Bool {
    guard pending == nil, let first = anchors.first else { return false }
    return anchors.dropFirst().contains { first.location.distance(from: $0.location) >= 1 }
  }
  var count: Int { anchors.count - (closed ? 1 : 0) }

  /// Only anchors with a name get a saved waypoint. A closed draft duplicates the start once for geometry.
  mutating func insert(_ location: CLLocation, before index: Int? = nil, roads: Bool) {
    let i = index ?? count
    guard i >= 0, i <= count, !(i == 0 && closed), CLLocationCoordinate2DIsValid(location.coordinate),
          i == 0 || anchors[i - 1].location.distance(from: location) >= 1,
          i == anchors.count || anchors[i].location.distance(from: location) >= 1 else { return }
    var leg: Leg = roads ? .road(nil) : .direct
    if i < anchors.count {
      leg = anchors[i].incoming.recalculated
      anchors[i].incoming = leg
    }
    anchors.insert(Anchor(location: location, incoming: i == 0 ? .direct : leg), at: i)
  }

  mutating func move(_ index: Int, to location: CLLocation) {
    guard (0..<count).contains(index), CLLocationCoordinate2DIsValid(location.coordinate) else { return }
    let previous = index > 0 ? index - 1 : (closed ? count - 1 : nil)
    if let previous, anchors[previous].location.distance(from: location) < 1 { return }
    if index + 1 < anchors.count, anchors[index + 1].location.distance(from: location) < 1 { return }
    anchors[index].location = location
    invalidate(index)
    invalidate(index + 1)
    if closed, index == 0 {
      anchors[count].location = location
      invalidate(count)
    }
  }

  private mutating func invalidate(_ index: Int) {
    guard anchors.indices.contains(index) else { return }
    anchors[index].incoming = anchors[index].incoming.recalculated
  }

  mutating func remove(_ index: Int) {
    guard (0..<count).contains(index) else { return }
    if index > 0 && index + 1 < anchors.count &&
       anchors[index - 1].location.distance(from: anchors[index + 1].location) < 1 { return }
    if closed && (index == 0 || count <= 3) { toggleLoop(roads: false) }
    anchors.remove(at: index)
    if index == 0, !anchors.isEmpty { anchors[0].incoming = .direct }
    else { invalidate(index) }
  }

  mutating func name(_ index: Int, _ text: String) {
    guard (0..<count).contains(index) else { return }
    let title = text.trimmingCharacters(in: .whitespacesAndNewlines)
    anchors[index].name = title.isEmpty ? nil : title
  }

  mutating func toggleLoop(roads: Bool) {
    if closed {
      anchors.removeLast()
      closed = false
    } else if anchors.count >= 3, let first = anchors.first,
              let last = anchors.last, last.location.distance(from: first.location) >= 1 {
      anchors.append(Anchor(location: first.location, incoming: roads ? .road(nil) : .direct))
      closed = true
    }
  }

  mutating func reverse() {
    guard anchors.count >= 2 else { return }
    let legs = anchors.dropFirst().reversed().map { $0.incoming.recalculated }
    anchors.reverse()
    anchors[0].incoming = .direct
    if closed {
      anchors[0].name = anchors[count].name
      anchors[count].name = nil
    }
    for (i, leg) in legs.enumerated() { anchors[i + 1].incoming = leg }
  }

  mutating func setLeg(_ index: Int, to leg: Leg) {
    guard index > 0, anchors.indices.contains(index) else { return }
    if case let .road(path?) = leg,
       path.count < 2 || !path.allSatisfy({ CLLocationCoordinate2DIsValid($0.coordinate) }) {
      anchors[index].incoming = .road(nil)
      return
    }
    anchors[index].incoming = leg
  }

  func line(to index: Int) -> [CLLocation] {
    let a = anchors[index - 1].location
    let b = anchors[index].location
    if case let .road(path?) = anchors[index].incoming, path.count > 1 {
      return [a] + path.dropFirst().dropLast() + [b]
    }
    return [a, b]
  }

  /// Sample free legs as well as roads. Missing DEM coverage stays unknown, including in GPX.
  func geometry(elevation: (CLLocationCoordinate2D) -> Double?) -> (points: [CLLocation], names: [NSNumber: String], meters: Double, gain: Int?) {
    var points = [CLLocation]()
    var names = [NSNumber: String]()
    var distance = 0.0
    var gain: Int? = 0
    func append(_ value: CLLocation) {
      let coord = value.coordinate
      let height = elevation(coord).flatMap { $0.isFinite && (-11000...10000).contains($0) ? $0 : nil }
      if let last = points.last {
        distance += last.distance(from: value)
        if let height, let up = gain {
          gain = up + max(0, Int(height.rounded() - last.altitude.rounded()))
        }
      }
      if height == nil { gain = nil }
      points.append(CLLocation(coordinate: coord, altitude: height ?? 0, horizontalAccuracy: -1,
                               verticalAccuracy: height == nil ? -1 : 0, timestamp: value.timestamp))
    }
    for (i, anchor) in anchors.enumerated() {
      if i == 0 {
        append(anchor.location)
      } else {
        for value in line(to: i).dropFirst() {
          guard let last = points.last else { continue }
          let length = value.distance(from: last)
          if length < 0.01 { continue }
          let steps = min(200, Int(ceil(length / 60)))
          if steps > 1 {
            let a = last.coordinate
            let b = value.coordinate
            var delta = b.longitude - a.longitude
            if abs(delta) > 180 { delta += delta > 0 ? -360 : 360 }
            for j in 1..<steps {
              let t = Double(j) / Double(steps)
              var lon = a.longitude + t * delta
              if abs(lon) > 180 { lon += lon > 0 ? -360 : 360 }
              append(CLLocation(latitude: a.latitude + (b.latitude - a.latitude) * t, longitude: lon))
            }
          }
          append(value)
        }
      }
      if let name = anchor.name { names[NSNumber(value: points.count - 1)] = name }
    }
    return (points, names, distance, points.count > 1 ? gain : nil)
  }
}

/// Draws in the native renderer's coordinate space. Empty areas pass through to its pan, zoom and tap handling.
final class DirtRoamPlanner: UIView {
  struct Start {
    let coordinate: CLLocationCoordinate2D
    let measuring: Bool
  }

  static func start(at coordinate: CLLocationCoordinate2D, measure: Bool) {
    guard let map = MapViewController.shared(), CLLocationCoordinate2DIsValid(coordinate),
          !map.controlsView.isHidden, !MWMRouter.isRoutingActive() else { return }
    if TrackRecordingManager.shared.isActive() && !measure {
      Toast.show(withText: DRL("dirtroam_r_finish_recording_first"))
      return
    }
    map.searchManager.close()
    map.dismissPlacePage()
    let start = Start(coordinate: coordinate, measuring: measure)
    NotificationCenter.default.post(name: .init("DirtRoam.planFrom"), object: start)
  }

  private var measuring: Bool
  private weak var owner: MapViewController?
  private let finish: (Track?) -> Void
  private var draft = DirtRoamDraft()
  private var history = [DirtRoamDraft]()
  private var future = [DirtRoamDraft]()
  private var request: UUID?
  private var samples = [CLLocation]()
  private var names = [NSNumber: String]()
  private var heights = [SampleKey: Double]()
  private var measurement = UUID()
  private struct SampleKey: Hashable {
    let lat, lon: Double
    init(_ coordinate: CLLocationCoordinate2D) {
      lat = coordinate.latitude
      lon = coordinate.longitude
    }
  }
  private var buttons = [UIButton]()
  private var tags = [(index: Int, label: UILabel)]()
  private let routeIcon = UIImageView()
  private var dragging: (Int, CGPoint)?
  private let panel = UIVisualEffectView(effect: UIBlurEffect(style: .systemThickMaterial))
  private let closeButton = UIButton(type: .system)
  private let saveButton = UIButton(type: .system)
  private let undoButton = UIButton(type: .system)
  private let redoButton = UIButton(type: .system)
  private let flipButton = UIButton(type: .system)
  private let loopButton = UIButton(type: .system)
  private let mode = UISegmentedControl(items: [DRL("dirtroam_r_freehand"), DRL("dirtroam_r_roads")])
  private let metric = RouteStyle.label("", .headline)
  private let hint = RouteStyle.label("", .footnote, secondary: true)
  private var roads: Bool { mode.selectedSegmentIndex == 1 }

  init(owner: MapViewController, start: Start?, finish: @escaping (Track?) -> Void) {
    measuring = start?.measuring == true
    self.owner = owner
    self.finish = finish
    super.init(frame: owner.controlsView.bounds)
    autoresizingMask = [.flexibleWidth, .flexibleHeight]
    backgroundColor = .clear
    isOpaque = false
    clipsToBounds = true
    contentMode = .redraw
    styleName = TrailStyle.native
    addSubview(panel)
    panel.layer.cornerRadius = 24
    panel.layer.cornerCurve = .continuous
    panel.clipsToBounds = true
    panel.layer.borderWidth = 0.5
    panel.layer.borderColor = UIColor.white.withAlphaComponent(0.32).cgColor
    for label in [metric, hint] {
      label.adjustsFontSizeToFitWidth = true
      label.minimumScaleFactor = 0.76
      label.numberOfLines = label === hint ? 2 : 1
      panel.contentView.addSubview(label)
    }
    metric.font = .monospacedDigitSystemFont(ofSize: 18, weight: .bold)
    routeIcon.styleName = TrailStyle.native
    routeIcon.tintColor = TrailStyle.pine
    routeIcon.backgroundColor = TrailStyle.orange
    routeIcon.layer.cornerRadius = 9
    routeIcon.layer.cornerCurve = .continuous
    routeIcon.contentMode = .center
    routeIcon.preferredSymbolConfiguration = UIImage.SymbolConfiguration(pointSize: 15, weight: .bold)
    panel.contentView.addSubview(routeIcon)
    mode.selectedSegmentIndex = 0
    mode.selectedSegmentTintColor = TrailStyle.orange
    mode.setTitleTextAttributes([.foregroundColor: TrailStyle.pine, .font: UIFont.boldSystemFont(ofSize: 14)], for: .selected)
    mode.setTitleTextAttributes([.foregroundColor: TrailStyle.ink, .font: UIFont.systemFont(ofSize: 14, weight: .medium)], for: .normal)
    mode.addAction(UIAction { [weak self] _ in self?.updateHint() }, for: .valueChanged)
    panel.contentView.addSubview(mode)

    func tool(_ b: UIButton, _ label: String, _ image: String, _ action: @escaping (DirtRoamPlanner) -> Void) {
      b.styleName = TrailStyle.native
      b.accessibilityLabel = label
      b.tintColor = TrailStyle.ink
      b.setImage(UIImage(systemName: image, withConfiguration: UIImage.SymbolConfiguration(pointSize: 18, weight: .semibold)), for: .normal)
      b.addAction(UIAction { [weak self] _ in if let self { action(self) } }, for: .touchUpInside)
      panel.contentView.addSubview(b)
    }
    tool(undoButton, DRL("dirtroam_r_undo"), "arrow.uturn.backward") { $0.undo() }
    tool(redoButton, DRL("dirtroam_r_redo"), "arrow.uturn.forward") { $0.redo() }
    tool(flipButton, DRL("dirtroam_r_reverse_route"), "arrow.left.arrow.right") { $0.change { $0.reverse() } }
    tool(loopButton, DRL("dirtroam_r_close_loop"), "arrow.triangle.2.circlepath") { editor in
      editor.change { $0.toggleLoop(roads: editor.roads) }
    }
    tool(closeButton, DRL("dirtroam_r_leave_editor"), "xmark") { $0.close() }
    for (button, title) in [(undoButton, DRL("dirtroam_r_undo")), (redoButton, DRL("dirtroam_r_redo")),
                            (flipButton, DRL("dirtroam_r_reverse")), (loopButton, DRL("dirtroam_r_loop"))] {
      var config = UIButton.Configuration.plain()
      config.image = button.image(for: .normal)
      config.imagePlacement = .top
      config.imagePadding = 3
      config.contentInsets = .zero
      config.attributedTitle = AttributedString(title, attributes: AttributeContainer().font(.systemFont(ofSize: 11, weight: .medium)))
      button.configuration = config
    }
    addSubview(closeButton)
    closeButton.backgroundColor = TrailStyle.surface.withAlphaComponent(0.96)
    closeButton.layer.cornerRadius = 22
    saveButton.styleName = TrailStyle.native
    addSubview(saveButton)
    saveButton.setTitle(DRL("dirtroam_r_save"), for: .normal)
    saveButton.setTitleColor(TrailStyle.pine, for: .normal)
    saveButton.setTitleColor(.secondaryLabel, for: .disabled)
    saveButton.titleLabel?.font = .systemFont(ofSize: 16, weight: .bold)
    saveButton.layer.cornerRadius = 22
    saveButton.addAction(UIAction { [weak self] _ in
      guard let self else { return }
      if measuring {
        measuring = false
        setNeedsLayout()
        refresh()
      } else {
        save()
      }
    }, for: .touchUpInside)
    if let coord = start?.coordinate {
      draft.insert(CLLocation(latitude: coord.latitude, longitude: coord.longitude), roads: false)
    }
    refresh()
  }

  required init?(coder: NSCoder) { fatalError() }

  override func hitTest(_ point: CGPoint, with event: UIEvent?) -> UIView? {
    let hit = super.hitTest(point, with: event)
    return hit === self ? nil : hit
  }

  override func layoutSubviews() {
    super.layoutSubviews()
    let safe = bounds.inset(by: safeAreaInsets).insetBy(dx: 14, dy: 8)
    closeButton.frame = CGRect(x: safe.minX, y: safe.minY, width: 44, height: 44)
    saveButton.frame = CGRect(x: safe.maxX - 101, y: safe.minY, width: 101, height: 44)
    let w = min(440, safe.width)
    let h: CGFloat = (safe.height < 450 ? 150 : 174) - (measuring ? 40 : 0)
    panel.frame = CGRect(x: safe.width > 600 ? safe.minX : safe.midX - w / 2, y: safe.maxY - h, width: w, height: h)
    routeIcon.frame = CGRect(x: 15, y: 8, width: 26, height: 26)
    metric.frame = CGRect(x: 49, y: 8, width: w - 63, height: 26)
    hint.frame = CGRect(x: 17, y: 34, width: w - 34, height: h - (measuring ? 86 : 126))
    mode.frame = CGRect(x: 12, y: h - 88, width: w - 24, height: 36)
    for (i, b) in [undoButton, redoButton, flipButton, loopButton].enumerated() {
      let width = (w - 24) / (measuring ? 2 : 4)
      b.frame = CGRect(x: 12 + width * CGFloat(i), y: h - 49, width: width, height: 46)
    }
    reproject()
  }

  private func project(_ value: CLLocation) -> CGPoint {
    owner?.dirtPoint(latitude: value.coordinate.latitude, longitude: value.coordinate.longitude) ?? .zero
  }

  func reproject() {
    for (i, button) in buttons.enumerated() where i < draft.count {
      let center = dragging.flatMap { $0.0 == i ? $0.1 : nil } ?? project(draft.anchors[i].location)
      button.center = center
      button.isHidden = !bounds.insetBy(dx: -22, dy: -22).contains(center)
    }
    // Hide overlapping labels before hiding any interactive point.
    if !tags.isEmpty {
      var taken = buttons.filter { !$0.isHidden }.map { $0.frame.insetBy(dx: 4, dy: 4) }
      let area = bounds.inset(by: safeAreaInsets).insetBy(dx: 8, dy: 4)
      taken += [panel.frame, closeButton.frame, saveButton.frame]
      for (i, label) in tags where i < buttons.count {
        let button = buttons[i]
        label.isHidden = true
        guard !button.isHidden else { continue }
        let p = button.center
        let dx = 20 + label.bounds.width / 2
        let options = [CGPoint(x: p.x, y: p.y - 33), CGPoint(x: p.x, y: p.y + 33),
                       CGPoint(x: p.x + dx, y: p.y), CGPoint(x: p.x - dx, y: p.y)]
        for candidate in options {
          label.center = candidate
          guard area.contains(label.frame), !taken.contains(where: { $0.intersects(label.frame) }) else { continue }
          taken.append(label.frame.insetBy(dx: -3, dy: -3))
          label.isHidden = false
          break
        }
      }
    }
    setNeedsDisplay()
  }

  private func projectedLeg(_ i: Int) -> [CGPoint] {
    if let (drag, cursor) = dragging {
      let end = draft.closed && i == draft.count ? 0 : i
      if drag == i - 1 { return [cursor, project(draft.anchors[end].location)] }
      if drag == end { return [project(draft.anchors[i - 1].location), cursor] }
    }
    return draft.line(to: i).map(project)
  }

  override func draw(_ rect: CGRect) {
    guard let c = UIGraphicsGetCurrentContext() else { return }
    c.setLineJoin(.round)
    c.setLineCap(.round)
    for i in draft.anchors.indices.dropFirst() {
      let path = CGMutablePath()
      var drawing = false
      let line = projectedLeg(i)
      for p in line {
        if p == CGPoint(x: -1000, y: -1000) { drawing = false; continue }
        if drawing { path.addLine(to: p) } else { path.move(to: p); drawing = true }
      }
      let leg = draft.anchors[i].incoming
      if case .road(_?) = leg { c.setLineDash(phase: 0, lengths: []) }
      else { c.setLineDash(phase: 0, lengths: [10, 10]) }
      c.addPath(path)
      c.setStrokeColor(TrailStyle.pine.cgColor)
      c.setLineWidth(7)
      c.strokePath()
      c.addPath(path)
      c.setStrokeColor((leg.isPending ? UIColor.white : TrailStyle.orange).cgColor)
      c.setLineWidth(4)
      c.strokePath()
      // Reveal direction even when reversing a closed loop leaves the shape unchanged.
      guard case .direct = leg, line.count == 2 else { continue }
      let a = line[0], b = line[1]
      guard a.x != -1000, b.x != -1000, hypot(a.x - b.x, a.y - b.y) > 92 else { continue }
      c.saveGState()
      c.translateBy(x: (a.x + b.x) / 2, y: (a.y + b.y) / 2)
      c.rotate(by: atan2(b.y - a.y, b.x - a.x))
      c.setLineDash(phase: 0, lengths: [])
      for (color, width) in [(TrailStyle.pine, CGFloat(5)), (UIColor.white, CGFloat(2))] {
        c.move(to: CGPoint(x: -4, y: -5))
        c.addLine(to: CGPoint(x: 3, y: 0))
        c.addLine(to: CGPoint(x: -4, y: 5))
        c.setStrokeColor(color.cgColor)
        c.setLineWidth(width)
        c.strokePath()
      }
      c.restoreGState()
    }
  }

  private func hitLeg(at p: CGPoint) -> Int? {
    var closest: CGFloat = 14
    var hit: Int?
    for i in draft.anchors.indices.dropFirst() {
      let line = projectedLeg(i)
      for (a, b) in zip(line, line.dropFirst()) {
        if a == CGPoint(x: -1000, y: -1000) || b == CGPoint(x: -1000, y: -1000) { continue }
        let dx = b.x - a.x, dy = b.y - a.y
        let t = max(0, min(1, ((p.x - a.x) * dx + (p.y - a.y) * dy) / max(0.01, dx * dx + dy * dy)))
        let d = hypot(p.x - a.x - dx * t, p.y - a.y - dy * t)
        if d < closest { closest = d; hit = i }
      }
    }
    return hit
  }

  func tap(_ coord: CLLocationCoordinate2D) {
    guard owner?.presentedViewController == nil, request == nil, dragging == nil else { return }
    let value = CLLocation(latitude: coord.latitude, longitude: coord.longitude)
    let leg = hitLeg(at: project(value))
    change { $0.insert(value, before: leg, roads: roads) }
  }

  private func change(_ edit: (inout DirtRoamDraft) -> Void) {
    guard request == nil, dragging == nil else { return }
    let original = draft
    edit(&draft)
    guard draft != original else { reproject(); return }
    history.append(original)
    if history.count > 80 { history.removeFirst() }
    future.removeAll()
    recalculate()
  }

  private func undo() {
    guard dragging == nil, let original = history.popLast() else { return }
    stopRouting()
    future.append(draft)
    draft = original
    recalculate()
  }

  private func redo() {
    guard request == nil, dragging == nil, let next = future.popLast() else { return }
    history.append(draft)
    draft = next
    recalculate()
  }

  private func stopRouting() {
    if request != nil {
      request = nil
      owner?.cancelPlannedLeg()
    }
  }

  private func recalculate() {
    refresh()
    guard let owner, let i = draft.pending else { return }
    let id = UUID()
    request = id
    let start = draft.anchors[i - 1].location.coordinate
    let end = draft.anchors[i].location.coordinate
    owner.planLeg(from: start, to: end) { [weak self] path in
      guard let self, request == id else { return }
      request = nil
      draft.setLeg(i, to: .road(path))
      if draft.anchors[i].incoming.isPending { missingRoad(i) }
      else { recalculate() }
    }
    // A cancelled core request may deliberately suppress its callback.
    DispatchQueue.main.asyncAfter(deadline: .now() + 15) { [weak self] in
      guard let self, request == id else { return }
      stopRouting()
      missingRoad(i)
    }
  }

  private func missingRoad(_ i: Int) {
    guard let owner, superview != nil, draft.pending == i else { return }
    // An alert or the credits browser may still be dismissing when the worker answers.
    if owner.presentedViewController != nil || owner.controlsView.isHidden || window == nil {
      let id = UUID()
      request = id
      DispatchQueue.main.asyncAfter(deadline: .now() + 0.35) { [weak self] in
        guard let self, request == id else { return }
        request = nil
        missingRoad(i)
      }
      return
    }
    let message = DRL("dirtroam_r_check_roads")
    let alert = UIAlertController(title: DRL("dirtroam_r_no_road", String(i), String(i + 1)), message: message, preferredStyle: .alert)
    alert.addAction(UIAlertAction(title: DRL("dirtroam_r_use_straight_line"), style: .default) { [weak self] _ in
      guard let self else { return }
      draft.setLeg(i, to: .direct)
      mode.selectedSegmentIndex = 0
      recalculate()
    })
    alert.addAction(UIAlertAction(title: DRL("dirtroam_r_undo_change"), style: .cancel) { [weak self] _ in self?.undo() })
    owner.present(alert, animated: true)
  }

  private func formattedLength(_ meters: Double) -> String {
    if meters < 1000 { return DRL("dirtroam_r_meters", String(Int(meters.rounded()))) }
    return DRL("dirtroam_r_kilometers", String(format: "%.2f", locale: Locale.current, meters / 1000))
  }

  private func updateHint() {
    if measuring {
      hint.text = draft.count < 2 ? DRL("dirtroam_r_measure_next") :
        DRL("dirtroam_r_measure_hint")
      return
    }
    if draft.pending != nil { hint.text = DRL("dirtroam_r_calculating_roads"); return }
    if roads { hint.text = DRL("dirtroam_r_next_roads") }
    else if draft.count == 0 { hint.text = DRL("dirtroam_r_tap_start") }
    else if draft.count == 1 { hint.text = DRL("dirtroam_r_tap_next") }
    else { hint.text = DRL("dirtroam_r_edit_hint") }
  }

  private func refresh() {
    measurement = UUID()
    samples = []
    names = [:]
    let editable = draft.pending == nil
    let symbol = measuring ? "ruler" : draft.closed ? "arrow.triangle.2.circlepath" : "point.topleft.down.curvedto.point.bottomright.up"
    routeIcon.image = UIImage(systemName: symbol) ?? UIImage(systemName: "map")
    mode.isHidden = measuring
    flipButton.isHidden = measuring
    loopButton.isHidden = measuring
    closeButton.accessibilityLabel = measuring ? DRL("dirtroam_r_finish_measuring") : DRL("dirtroam_r_leave_editor")
    saveButton.setTitle(measuring ? DRL("dirtroam_r_create") : DRL("dirtroam_r_save"), for: .normal)
    saveButton.isHidden = measuring && TrackRecordingManager.shared.isActive()
    saveButton.isEnabled = false
    saveButton.backgroundColor = TrailStyle.surface
    undoButton.isEnabled = !history.isEmpty
    redoButton.isEnabled = editable && !future.isEmpty
    flipButton.isEnabled = editable && draft.count > 1
    loopButton.isEnabled = editable && draft.count >= 3
    loopButton.tintColor = draft.closed ? TrailStyle.orange : TrailStyle.ink
    loopButton.accessibilityLabel = draft.closed ? DRL("dirtroam_r_open_loop") : DRL("dirtroam_r_close_loop")
    mode.isEnabled = editable
    updateHint()
    if measuring {
      let distance = (1..<max(1, draft.count)).reduce(0.0) { partial, i in
        partial + draft.anchors[i].location.distance(from: draft.anchors[i - 1].location)
      }
      let value = formattedLength(distance)
      metric.text = draft.count < 2 ? DRL("dirtroam_r_measure") : DRL("dirtroam_r_distance_value", value)
      saveButton.isEnabled = true
      saveButton.backgroundColor = TrailStyle.orange
    } else if draft.count < 2 { metric.text = draft.count == 0 ? DRL("dirtroam_r_create") : DRL("dirtroam_r_starting_point") }
    else if let i = draft.pending { metric.text = DRL("dirtroam_r_segment", String(i), String(draft.anchors.count - 1)) }
    else {
      let geometry = draft.geometry { _ in nil }
      samples = geometry.points
      names = geometry.names
      let length = formattedLength(geometry.meters)
      metric.text = DRL("dirtroam_r_measuring", length, String(draft.count))
      measure(from: 0, length: length)
    }
    tags.forEach { $0.label.removeFromSuperview() }
    tags.removeAll()
    buttons.forEach { $0.removeFromSuperview() }
    buttons = (0..<draft.count).map { i in
      let b = UIButton(type: .custom)
      b.styleName = TrailStyle.native
      b.frame.size = CGSize(width: 44, height: 44)
      b.tag = i
      let name = draft.anchors[i].name
      if !measuring, let text = name ?? (i == 0 ? (draft.closed ? DRL("dirtroam_r_start_end") : DRL("dirtroam_r_start")) : nil) {
        let tag = UILabel()
        tag.styleName = TrailStyle.native
        tag.text = text
        tag.font = .systemFont(ofSize: 12, weight: .bold)
        tag.textColor = .white
        tag.textAlignment = .center
        tag.backgroundColor = TrailStyle.pine.withAlphaComponent(0.94)
        tag.layer.cornerCurve = .continuous
        tag.layer.cornerRadius = 8
        tag.layer.borderColor = UIColor.white.withAlphaComponent(0.48).cgColor
        tag.layer.borderWidth = 0.5
        tag.clipsToBounds = true
        tag.isAccessibilityElement = false
        tag.bounds.size = CGSize(width: min(140, tag.intrinsicContentSize.width + 18), height: 24)
        insertSubview(tag, at: 0)
        tags.append((i, tag))
      }
      let disc = UILabel(frame: CGRect(x: 7, y: 7, width: 30, height: 30))
      disc.styleName = TrailStyle.native
      disc.isUserInteractionEnabled = false
      disc.textAlignment = .center
      disc.layer.cornerRadius = 15
      disc.layer.borderWidth = 2.5
      disc.layer.borderColor = UIColor.white.cgColor
      disc.clipsToBounds = true
      let highlighted = name != nil || (!measuring && i == 0)
      disc.backgroundColor = highlighted ? TrailStyle.orange : TrailStyle.pine
      disc.textColor = highlighted ? TrailStyle.pine : .white
      disc.font = .monospacedDigitSystemFont(ofSize: 14, weight: .bold)
      disc.adjustsFontSizeToFitWidth = true
      disc.text = String(i + 1)
      b.addSubview(disc)
      b.layer.shadowOpacity = 0.25
      b.layer.shadowOffset = CGSize(width: 0, height: 2)
      b.layer.shadowRadius = 3
      b.isEnabled = editable
      b.accessibilityLabel = DRL("dirtroam_r_point_number", String(i + 1)) + (name.map { ", " + $0 } ?? "")
      b.accessibilityHint = measuring ? DRL("dirtroam_r_tap_to_remove") : DRL("dirtroam_r_tap_to_edit")
      b.addAction(UIAction { [weak self] _ in self?.editPoint(i) }, for: .touchUpInside)
      b.addGestureRecognizer(UIPanGestureRecognizer(target: self, action: #selector(drag(_:))))
      insertSubview(b, at: 0)
      return b
    }
    reproject()
  }

  // Terrain decoding may read a tile from disk. Yield between batches and reuse samples
  // when an edit changes only a name or a single leg. A new edit cancels the old measurement.
  private func measure(from start: Int, length: String) {
    guard let owner, !FrameworkHelper.isFrameworkDestroyed() else { return }
    let deadline = CACurrentMediaTime() + 0.004
    var index = start
    while index < samples.count {
      let value = samples[index]
      let coord = value.coordinate
      let key = SampleKey(coord)
      if let height = heights[key] ?? owner.dirtElevation(at: coord)?.doubleValue,
         height.isFinite, (-11000...10000).contains(height) {
        heights[key] = height
        samples[index] = CLLocation(coordinate: coord, altitude: height, horizontalAccuracy: -1,
                                    verticalAccuracy: 0, timestamp: value.timestamp)
      }
      index += 1
      if CACurrentMediaTime() >= deadline, index < samples.count {
        let id = measurement
        DispatchQueue.main.async { [weak self] in
          guard let self, measurement == id else { return }
          measure(from: index, length: length)
        }
        return
      }
    }
    if heights.count > 30000 { heights.removeAll() }
    let gain = owner.plannedAscent(samples).map { "  ·  ↗ " + DRL("dirtroam_r_meters", String($0.intValue)) } ?? ""
    metric.text = DRL("dirtroam_r_metrics", length + gain, String(draft.count))
    saveButton.isEnabled = draft.canSave
    saveButton.backgroundColor = draft.canSave ? TrailStyle.orange : TrailStyle.surface
  }

  @objc private func drag(_ gesture: UIPanGestureRecognizer) {
    guard let owner, request == nil, let button = gesture.view, button.tag < draft.count else { return }
    let i = button.tag
    let origin = project(draft.anchors[i].location)
    let delta = gesture.translation(in: self)
    let cursor = CGPoint(x: origin.x + delta.x, y: origin.y + delta.y)
    switch gesture.state {
    case .began, .changed:
      dragging = (i, cursor)
      reproject()
    case .ended:
      dragging = nil
      let coord = owner.dirtCoordinate(at: cursor)
      guard bounds.contains(cursor), !panel.frame.contains(cursor), CLLocationCoordinate2DIsValid(coord) else {
        reproject()
        return
      }
      change { $0.move(i, to: CLLocation(latitude: coord.latitude, longitude: coord.longitude)) }
    default:
      dragging = nil
      reproject()
    }
  }

  private func editPoint(_ i: Int) {
    guard i < draft.count, request == nil else { return }
    if measuring {
      change { $0.remove(i) }
      return
    }
    let anchor = draft.anchors[i]
    let alert = UIAlertController(title: DRL("dirtroam_r_point_number", String(i + 1)),
                                  message: DRL("dirtroam_r_waypoint_hint"), preferredStyle: .alert)
    alert.addTextField { field in
      field.placeholder = DRL("dirtroam_r_river_example")
      field.text = anchor.name
      field.autocapitalizationType = .sentences
    }
    alert.addAction(UIAlertAction(title: DRL("dirtroam_r_done"), style: .default) { [weak self, weak alert] _ in
      let title = alert?.textFields?.first?.text ?? ""
      self?.change { $0.name(i, title) }
    })
    let leg = i == 0 && draft.closed ? draft.count : i
    if leg > 0 {
      let isFree: Bool
      if case .direct = draft.anchors[leg].incoming { isFree = true } else { isFree = false }
      let title = isFree ? DRL("dirtroam_r_arrive_roads") : DRL("dirtroam_r_arrive_direct")
      alert.addAction(UIAlertAction(title: title, style: .default) { [weak self, weak alert] _ in
        let text = alert?.textFields?.first?.text ?? ""
        self?.change {
          $0.name(i, text)
          $0.setLeg(leg, to: isFree ? .road(nil) : .direct)
        }
      })
    }
    alert.addAction(UIAlertAction(title: DRL("dirtroam_r_delete_point"), style: .destructive) { [weak self] _ in
      guard let self else { return }
      let before = draft.count
      change { $0.remove(i) }
      if draft.count == before { Toast.show(withText: DRL("dirtroam_r_overlap")) }
    })
    alert.addAction(UIAlertAction(title: DRL("dirtroam_r_cancel"), style: .cancel))
    owner?.present(alert, animated: true)
  }

  private func close() {
    guard !measuring, !draft.anchors.isEmpty else { finish(nil); return }
    stopRouting()
    let alert = UIAlertController(title: DRL("dirtroam_r_discard_prompt"), message: DRL("dirtroam_r_unsaved"), preferredStyle: .alert)
    alert.addAction(UIAlertAction(title: DRL("dirtroam_r_keep_editing"), style: .cancel) { [weak self] _ in
      if self?.draft.pending != nil { self?.recalculate() }
    })
    alert.addAction(UIAlertAction(title: DRL("dirtroam_r_discard"), style: .destructive) { [weak self] _ in
      self?.stopRouting()
      self?.finish(nil)
    })
    owner?.present(alert, animated: true)
  }

  private func save() {
    guard draft.canSave, dragging == nil else { return }
    let count = names.count
    let points = count == 1 ? DRL("dirtroam_r_waypoint_one") : DRL("dirtroam_r_waypoint_count", String(count))
    let kind = draft.closed ? DRL("dirtroam_r_loop") : DRL("dirtroam_r_route")
    let summary = DRL("dirtroam_r_draft_summary", kind, String(draft.count), points)
    let alert = UIAlertController(title: DRL("dirtroam_r_save_to_routes"), message: summary, preferredStyle: .alert)
    alert.addTextField { field in
      field.placeholder = DRL("dirtroam_r_route_name")
      field.autocapitalizationType = .sentences
    }
    alert.addAction(UIAlertAction(title: DRL("dirtroam_r_cancel"), style: .cancel))
    alert.addAction(UIAlertAction(title: DRL("dirtroam_r_save"), style: .default) { [weak self, weak alert] _ in
      guard let self, let owner else { return }
      let text = alert?.textFields?.first?.text?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
      let title = text.isEmpty
        ? DRL("dirtroam_r_default_route_name", DateFormatter.localizedString(from: Date(), dateStyle: .medium, timeStyle: .short))
        : text
      let manager = BookmarksManager.shared()
      guard manager.areBookmarksLoaded(),
            let id = owner.saveDirtRoute(title, points: samples, waypoints: names)?.uint64Value,
            manager.hasTrack(id) else {
        Toast.show(withText: DRL("dirtroam_r_save_failed"))
        return
      }
      finish(manager.track(withId: id))
    })
    owner?.present(alert, animated: true)
  }
}
