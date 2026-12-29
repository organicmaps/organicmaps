import UIKit

enum PointKind: String, CaseIterable {
  case obstacle, ford, gate, lookout, crossing, free
  case summit, worship, river, shelter, water, camp, waterfall, bridge, parking, start, finish

  case mud, rocks, sand, ruts, climb, descent, washout, narrow, blocked
  case recovery, air, fuel, repair, regroup, turnaround, signal

  static let quick: [PointKind] = [.ford, .mud, .rocks, .gate, .blocked, .obstacle, .crossing, .lookout, .free]

  static let groups: [(title: String, kinds: [PointKind])] = [
    (DRL("dirtroam_w_group_terrain"), [.ford, .mud, .rocks, .sand, .ruts, .washout]),
    (DRL("dirtroam_w_group_obstacles"), [.climb, .descent, .narrow, .gate, .blocked, .obstacle]),
    (DRL("dirtroam_w_group_orientation"), [.crossing, .bridge, .turnaround, .start, .finish, .free]),
    (DRL("dirtroam_w_group_convoy"), [.regroup, .recovery, .air, .fuel, .repair, .parking]),
    (DRL("dirtroam_w_group_stops"), [.lookout, .camp, .shelter, .water, .river, .waterfall, .summit, .worship, .signal])
  ]

  private var appearance: (title: String, symbol: String, tint: Int) {
    switch self {
    case .mud: return (DRL("dirtroam_w_kind_mud"), "drop.triangle.fill", 0x925022)
    case .rocks: return (DRL("dirtroam_w_kind_rocks"), "mountain.2.fill", 0x5E596E)
    case .sand: return (DRL("dirtroam_w_kind_sand"), "sun.max.fill", 0x98611B)
    case .ruts: return (DRL("dirtroam_w_kind_ruts"), "road.lanes", 0x88502D)
    case .climb: return (DRL("dirtroam_w_kind_climb"), "arrow.up.right", 0xBB4E16)
    case .descent: return (DRL("dirtroam_w_kind_descent"), "arrow.down.right", 0xBB4E16)
    case .washout: return (DRL("dirtroam_w_kind_washout"), "bolt.fill", 0xBD4420)
    case .narrow: return (DRL("dirtroam_w_kind_narrow"), "arrow.left.and.right", 0x9B531E)
    case .blocked: return (DRL("dirtroam_w_kind_blocked"), "nosign", 0xBA3037)
    case .recovery: return (DRL("dirtroam_w_kind_recovery"), "lifepreserver.fill", 0xB43437)
    case .air: return (DRL("dirtroam_w_kind_air"), "gauge", 0x375DA3)
    case .signal: return (DRL("dirtroam_w_kind_signal"), "antenna.radiowaves.left.and.right", 0x375DA3)
    case .fuel: return (DRL("dirtroam_w_kind_fuel"), "fuelpump.fill", 0x375DA3)
    case .repair: return (DRL("dirtroam_w_kind_repair"), "wrench.and.screwdriver.fill", 0x375DA3)
    case .regroup: return (DRL("dirtroam_w_kind_regroup"), "person.2.fill", 0x5750A2)
    case .turnaround: return (DRL("dirtroam_w_kind_turnaround"), "arrow.uturn.backward.circle.fill", 0x5750A2)
    case .obstacle: return (DRL("dirtroam_w_kind_obstacle"), "exclamationmark.triangle.fill", 0xAF391C)
    case .ford: return (DRL("dirtroam_w_kind_ford"), "water.waves", 0x036987)
    case .gate: return (DRL("dirtroam_w_kind_gate"), "rectangle.split.3x1", 0x8C5B16)
    case .lookout: return (DRL("dirtroam_w_kind_lookout"), "binoculars.fill", 0x147365)
    case .crossing: return (DRL("dirtroam_w_kind_crossing"), "arrow.triangle.branch", 0x9B531E)
    case .summit: return (DRL("dirtroam_w_kind_summit"), "mountain.2.fill", 0x7C4728)
    case .worship: return (DRL("dirtroam_w_kind_worship"), "building.columns.fill", 0x795092)
    case .river: return (DRL("dirtroam_w_kind_river"), "water.waves", 0x006796)
    case .shelter: return (DRL("dirtroam_w_kind_shelter"), "house.fill", 0x466935)
    case .water: return (DRL("dirtroam_w_kind_water"), "drop.fill", 0x107CB2)
    case .camp: return (DRL("dirtroam_w_kind_camp"), "tent.fill", 0x357444)
    case .waterfall: return (DRL("dirtroam_w_kind_waterfall"), "cloud.heavyrain.fill", 0x11639A)
    case .bridge: return (DRL("dirtroam_w_kind_bridge"), "road.lanes", 0x685948)
    case .parking: return (DRL("dirtroam_w_kind_parking"), "parkingsign", 0x365B8B)
    case .start: return (DRL("dirtroam_w_kind_start"), "location.fill", 0x276C4A)
    case .finish: return (DRL("dirtroam_w_kind_finish"), "flag.fill", 0x8B3C37)
    case .free: return (DRL("dirtroam_w_kind_free"), "mappin.and.ellipse", 0x424958)
    }
  }

  var title: String { appearance.title }
  var color: UIColor {
    let rgb = appearance.tint
    return UIColor(red: CGFloat(rgb >> 16) / 255, green: CGFloat((rgb >> 8) & 255) / 255,
                   blue: CGFloat(rgb & 255) / 255, alpha: 1)
  }

  // Retain saturated pin backgrounds while increasing contrast on dark picker surfaces.
  var ink: UIColor {
    let base = color
    return UIColor { traits in
      guard traits.userInterfaceStyle == .dark else { return base }
      var r: CGFloat = 0, g: CGFloat = 0, b: CGFloat = 0, a: CGFloat = 0
      base.getRed(&r, green: &g, blue: &b, alpha: &a)
      return UIColor(red: 0.55 * r + 0.45, green: 0.55 * g + 0.45, blue: 0.55 * b + 0.45, alpha: 1)
    }
  }

  var glyph: UIImage { Self.glyphs[self] ?? TrailStyle.markPin.withRenderingMode(.alwaysTemplate) }

  private static let glyphs = Dictionary(uniqueKeysWithValues: allCases.map { kind -> (PointKind, UIImage) in
    if let custom = TrailPointGlyphs.image(for: kind) { return (kind, custom) }
    let config = UIImage.SymbolConfiguration(pointSize: 21, weight: .semibold)
    let icon = UIImage(systemName: kind.symbol, withConfiguration: config) ?? TrailStyle.markPin
    let rendered = UIGraphicsImageRenderer(size: CGSize(width: 26, height: 26)).image { _ in
      let ratio = min(25 / icon.size.width, 24 / icon.size.height)
      let size = CGSize(width: icon.size.width * ratio, height: icon.size.height * ratio)
      icon.draw(in: CGRect(x: 13 - size.width / 2, y: 13 - size.height / 2, width: size.width, height: size.height))
    }
    return (kind, rendered.withRenderingMode(.alwaysTemplate))
  })

  private var symbol: String {
    let candidate = appearance.symbol
    guard UIImage(systemName: candidate) == nil else { return candidate }
    switch self {
    case .summit: return "triangle.fill"
    case .river: return "wind"
    case .bridge: return "line.horizontal.3"
    case .camp: return "flame.fill"
    case .crossing: return "arrow.triangle.swap"
    default: return "mappin"
    }
  }

  // An explicit category wins. Imported GPX waypoints often carry only a name, not an icon.
  static func inferred(_ name: String, type: String?, icon: String) -> PointKind {
    switch icon {
    case "ic_bm_mountain": return .summit
    case "ic_bm_christianity", "ic_bm_buddhism", "ic_bm_islam", "ic_bm_judaism": return .worship
    case "ic_bm_viewpoint": return .lookout
    case "ic_bm_parking": return .parking
    case "ic_bm_gas": return .fuel
    default: break
    }
    let text = (name + " " + (type ?? "")).folding(options: [.diacriticInsensitive, .caseInsensitive],
                                                   locale: Locale(identifier: "es_MX"))
    let words = Set(text.split { !$0.isLetter }.map(String.init))
    func has(_ terms: String...) -> Bool { !words.isDisjoint(with: terms) }
    if has("cerrado", "cerrada", "bloqueado", "bloqueada", "bloqueo", "closed", "blocked", "closure") {
      return .blocked
    }
    if has("vado", "ford") { return .ford }
    if has("zanja", "socavon", "zanjon", "washout", "ditch") { return .washout }
    if has("obstaculo", "obstacle", "derrumbe", "peligro", "danger", "landslide") { return .obstacle }
    if has("lodo", "lodazal", "barro", "fango", "mud", "muddy") { return .mud }
    if has("rocas", "piedras", "pedregal", "rocks", "boulders") { return .rocks }
    if has("arena", "arenal", "duna", "dunas", "sand", "dunes") { return .sand }
    if has("surco", "surcos", "roderas", "ruts") { return .ruts }
    if has("angosto", "angosta", "estrecho", "estrecha", "narrow") { return .narrow }
    if has("subida", "ascenso", "uphill", "climb") { return .climb }
    if has("bajada", "descenso", "downhill", "descent") { return .descent }
    if has("rescate", "winch", "malacate", "recovery") { return .recovery }
    if has("inflado", "inflar", "desinflar", "compresor", "compressor") { return .air }
    if has("gasolina", "gasolinera", "combustible", "diesel", "fuel", "petrol") { return .fuel }
    if has("taller", "mecanico", "vulcanizadora", "repair", "mechanic") { return .repair }
    if has("reunion", "reagrupamiento", "regroup", "rendezvous") { return .regroup }
    if has("retorno", "turnaround") { return .turnaround }
    if has("senal", "cobertura", "signal", "reception"), has("celular", "movil", "cell", "phone"),
       !has("no", "sin", "ninguna", "without") { return .signal }
    if has("porton", "gate", "reja", "tranquera") { return .gate }
    if has("mirador", "panorama", "viewpoint", "lookout") { return .lookout }
    if has("puente", "bridge") { return .bridge }
    if has("cruce", "interseccion", "bifurcacion", "desvio", "entronque", "intersection", "junction", "crossing") {
      return .crossing
    }
    if has("religioso", "iglesia", "capilla", "ermita", "templo", "santuario", "parroquia", "church", "chapel") {
      return .worship
    }
    if has("refugio", "cabana", "albergue", "shelter", "hut") { return .shelter }
    if has("camping", "campamento", "acampada", "camp", "campsite") { return .camp }
    if has("cima", "cumbre", "cerro", "pico", "summit", "peak") { return .summit }
    if has("cascada", "catarata", "waterfall") { return .waterfall }
    if has("rio", "arroyo", "river", "stream") { return .river }
    if has("hidratacion", "agua", "fuente", "manantial", "bebedero", "water", "hydration", "fountain") {
      return .water
    }
    if has("estacionar", "estacionamiento", "parking", "aparcamiento") { return .parking }
    if has("inicio", "salida", "start", "trailhead") { return .start }
    if has("meta", "llegada", "fin", "finish") { return .finish }
    return .free
  }

  static let badges: [PointKind: UIImage] = Dictionary(uniqueKeysWithValues: allCases.map { kind in
    let renderer = UIGraphicsImageRenderer(size: CGSize(width: 40, height: 40))
    let image = renderer.image { _ in
      kind.color.setFill()
      UIBezierPath(ovalIn: CGRect(x: 0, y: 0, width: 40, height: 40)).fill()
      kind.glyph.withTintColor(.white, renderingMode: .alwaysOriginal)
        .draw(in: CGRect(x: 8, y: 8, width: 24, height: 24))
    }
    return (kind, image.withRenderingMode(.alwaysOriginal))
  })
}

/// A labeled button with a stable glyph size for both SF Symbols and custom trail signs.
private final class TrailPointButton: UIButton {
  private let picture = UIImageView()
  private let caption = UILabel()
  private let tick = UIImageView(image: UIImage(systemName: "checkmark.circle.fill",
                                                withConfiguration: UIImage.SymbolConfiguration(pointSize: 13, weight: .bold)))
  private let kind: PointKind

  init(kind: PointKind, selected: Bool, action: @escaping (PointKind) -> Void) {
    self.kind = kind
    super.init(frame: .zero)
    styleName = TrailStyle.native
    layer.cornerRadius = 16
    layer.cornerCurve = .continuous
    accessibilityLabel = kind.title
    accessibilityIdentifier = "point.kind." + kind.rawValue
    picture.image = kind.glyph
    picture.contentMode = .center
    caption.styleName = TrailStyle.native
    caption.text = kind.title
    caption.textAlignment = .center
    caption.numberOfLines = 0
    caption.font = UIFontMetrics(forTextStyle: .subheadline).scaledFont(for: .systemFont(ofSize: 14, weight: .semibold))
    caption.adjustsFontForContentSizeCategory = true
    let content = UIStackView(arrangedSubviews: [picture, caption])
    content.axis = .vertical
    content.spacing = 5
    content.isUserInteractionEnabled = false
    content.translatesAutoresizingMaskIntoConstraints = false
    addSubview(content)
    tick.translatesAutoresizingMaskIntoConstraints = false
    tick.tintColor = .white
    addSubview(tick)
    NSLayoutConstraint.activate([
      heightAnchor.constraint(greaterThanOrEqualToConstant: 74),
      content.centerYAnchor.constraint(equalTo: centerYAnchor),
      content.leadingAnchor.constraint(equalTo: leadingAnchor, constant: 5),
      content.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -5),
      content.topAnchor.constraint(greaterThanOrEqualTo: topAnchor, constant: 9),
      tick.topAnchor.constraint(equalTo: topAnchor, constant: 6),
      tick.trailingAnchor.constraint(equalTo: trailingAnchor, constant: -6)
    ])
    addAction(UIAction { _ in action(kind) }, for: .touchUpInside)
    isSelected = selected
    render()
  }

  required init?(coder: NSCoder) { fatalError() }

  override var isSelected: Bool { didSet { render() } }
  override var isHighlighted: Bool { didSet { alpha = isHighlighted ? 0.65 : 1 } }

  private func render() {
    backgroundColor = isSelected ? kind.color : TrailStyle.surface
    tick.isHidden = !isSelected
    picture.tintColor = isSelected ? .white : kind.ink
    caption.textColor = isSelected ? .white : TrailStyle.ink
    accessibilityTraits = isSelected ? [.button, .selected] : .button
  }
}

final class TrailPointGrid: UIStackView {
  private var buttons: [PointKind: UIButton] = [:]

  func configure(_ types: [PointKind], selected: PointKind, size: UIContentSizeCategory,
                 choose: @escaping (PointKind) -> Void) {
    arrangedSubviews.forEach { $0.removeFromSuperview() }
    buttons.removeAll()
    axis = .vertical
    spacing = 8
    let columns = size.isAccessibilityCategory ? 1 : (size >= .extraExtraLarge ? 2 : 3)
    for start in stride(from: 0, to: types.count, by: columns) {
      let row = UIStackView()
      row.distribution = .fillEqually
      row.spacing = 8
      for index in start ..< start + columns {
        guard index < types.count else { row.addArrangedSubview(UIView()); continue }
        let kind = types[index]
        let button = TrailPointButton(kind: kind, selected: kind == selected, action: choose)
        buttons[kind] = button
        row.addArrangedSubview(button)
      }
      addArrangedSubview(row)
    }
  }

  func select(_ kind: PointKind) {
    for (type, button) in buttons { button.isSelected = kind == type }
  }
}

final class TrailPointCatalog: DirtRoamPage {
  var selected = PointKind.free
  var choose: ((PointKind) -> Void)?
  private let stack = UIStackView()

  override func viewDidLoad() {
    super.viewDidLoad()
    title = DRL("dirtroam_w_types")
    view.backgroundColor = TrailStyle.bg
    let scroll = UIScrollView()
    scroll.translatesAutoresizingMaskIntoConstraints = false
    view.addSubview(scroll)
    stack.axis = .vertical
    stack.spacing = 10
    stack.translatesAutoresizingMaskIntoConstraints = false
    scroll.addSubview(stack)
    let content = scroll.contentLayoutGuide
    let width = stack.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor, constant: -32)
    width.priority = .defaultHigh
    NSLayoutConstraint.activate([
      scroll.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor),
      scroll.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor),
      scroll.leadingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.leadingAnchor),
      scroll.trailingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.trailingAnchor),
      content.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor),
      stack.centerXAnchor.constraint(equalTo: content.centerXAnchor),
      stack.topAnchor.constraint(equalTo: content.topAnchor, constant: 12),
      stack.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -20),
      stack.widthAnchor.constraint(lessThanOrEqualToConstant: 520),
      stack.widthAnchor.constraint(lessThanOrEqualTo: scroll.frameLayoutGuide.widthAnchor, constant: -32),
      width
    ])
    buildGroups()
  }

  override func traitCollectionDidChange(_ previous: UITraitCollection?) {
    super.traitCollectionDidChange(previous)
    if isViewLoaded, previous?.preferredContentSizeCategory != traitCollection.preferredContentSizeCategory {
      buildGroups()
    }
  }

  private func buildGroups() {
    stack.arrangedSubviews.forEach { $0.removeFromSuperview() }
    for group in PointKind.groups {
      let label = UILabel()
      label.styleName = TrailStyle.native
      label.font = .preferredFont(forTextStyle: .headline)
      label.numberOfLines = 0
      label.adjustsFontForContentSizeCategory = true
      label.textColor = TrailStyle.ink
      label.text = group.title
      label.accessibilityTraits = .header
      stack.addArrangedSubview(label)
      let grid = TrailPointGrid()
      grid.configure(group.kinds, selected: selected, size: traitCollection.preferredContentSizeCategory) { [weak self] kind in
        self?.choose?(kind)
        self?.navigationController?.popViewController(animated: true)
      }
      stack.addArrangedSubview(grid)
      stack.setCustomSpacing(22, after: grid)
    }
  }
}

/// One-color artwork shared by the picker and map pins. Cutouts remain transparent in either theme.
enum TrailPointGlyphs {
  static func image(for kind: PointKind) -> UIImage? {
    let draw: () -> Void
    switch kind {
    case .ford: draw = ford
    case .gate: draw = gate
    case .mud: draw = mud
    case .rocks: draw = rocks
    case .sand: draw = sand
    case .ruts: draw = ruts
    case .climb: draw = { slope(up: true) }
    case .descent: draw = { slope(up: false) }
    case .washout: draw = washout
    case .narrow: draw = narrow
    case .blocked: draw = blocked
    case .bridge: draw = bridge
    case .recovery: draw = recovery
    case .air: draw = air
    case .waterfall: draw = waterfall
    default: return nil
    }
    return UIGraphicsImageRenderer(size: CGSize(width: 26, height: 26)).image { _ in
      UIColor.black.set()
      draw()
    }.withRenderingMode(.alwaysTemplate)
  }

  private typealias Vertex = (CGFloat, CGFloat)

  private static func path(_ points: [Vertex]) -> UIBezierPath {
    let p = UIBezierPath()
    guard let first = points.first else { return p }
    p.move(to: CGPoint(x: first.0, y: first.1))
    for (x, y) in points.dropFirst() { p.addLine(to: CGPoint(x: x, y: y)) }
    return p
  }

  private static func line(_ points: [Vertex], _ width: CGFloat = 2.3) {
    guard let context = UIGraphicsGetCurrentContext() else { return }
    context.setLineCap(.round)
    context.setLineJoin(.round)
    context.setLineWidth(width)
    context.addPath(path(points).cgPath)
    context.strokePath()
  }

  private static func fill(_ points: [Vertex]) {
    guard let context = UIGraphicsGetCurrentContext() else { return }
    context.addPath(path(points).cgPath)
    context.fillPath()
  }

  private static func disc(_ x: CGFloat, _ y: CGFloat, _ r: CGFloat) {
    UIGraphicsGetCurrentContext()?.fillEllipse(in: CGRect(x: x - r, y: y - r, width: 2 * r, height: 2 * r))
  }

  private static func cut(_ draw: () -> Void) {
    guard let context = UIGraphicsGetCurrentContext() else { return }
    context.saveGState()
    context.setBlendMode(.clear)
    draw()
    context.restoreGState()
  }

  private static func wave(_ y: CGFloat) {
    let p = UIBezierPath()
    p.move(to: CGPoint(x: 2, y: y))
    for x: CGFloat in [2, 13] {
      p.addCurve(to: CGPoint(x: x + 11, y: y), controlPoint1: CGPoint(x: x + 4, y: y - 4),
                 controlPoint2: CGPoint(x: x + 7, y: y + 4))
    }
    p.lineCapStyle = .round
    p.lineWidth = 2.2
    p.stroke()
  }

  private static func ford() {
    fill([(4, 15), (4, 10), (5.5, 8), (7, 3), (19, 3), (20.5, 8), (22, 10), (22, 15)])
    line([(4, 8), (22, 8)], 2.4)
    cut {
      fill([(8.5, 5), (17.5, 5), (18.5, 8.5), (7.5, 8.5)])
      disc(8, 12, 1.45)
      disc(18, 12, 1.45)
      line([(11.5, 12), (14.5, 12)], 1.6)
    }
    wave(18)
    wave(22.5)
  }

  private static func gate() {
    for x: CGFloat in [3, 23] {
      line([(x, 5), (x, 22)], 3.4)
    }
    line([(4, 7.5), (22, 7.5)])
    line([(4, 19), (22, 19)])
    line([(4, 8), (22, 19)])
    line([(4, 19), (22, 8)])
  }

  private static func mud() {
    disc(10, 14, 8.1)
    cut {
      disc(10, 14, 4.3)
      for angle in stride(from: CGFloat.pi, through: 2 * .pi, by: .pi / 4) {
        line([(10 + 6.4 * cos(angle), 14 + 6.4 * sin(angle)),
              (10 + 9 * cos(angle), 14 + 9 * sin(angle))], 1.5)
      }
    }
    disc(10, 14, 2)
    line([(3, 21), (22, 21)], 3.3)
    line([(18, 7), (20, 4)], 2.6)
    line([(21, 11), (23.5, 10)], 2.8)
    disc(21.5, 16, 1.6)
  }

  private static func rocks() {
    fill([(3, 13), (8, 5), (16, 4), (22.5, 13), (21, 19), (6, 19)])
    cut {
      line([(8, 5), (14, 11), (16, 4)], 1.6)
      line([(14, 11), (12, 18)], 1.6)
      fill([(1, 14), (8, 10), (14, 20), (11, 24), (1, 24)])
      fill([(12, 18), (17, 11), (25, 14), (25, 24), (13, 24)])
    }
    fill([(1, 16), (7.5, 12.5), (12, 20), (10, 22), (2, 22)])
    fill([(14, 18), (18, 13.5), (24, 16), (25, 22), (15, 22)])
  }

  private static func sand() {
    disc(17.5, 6.5, 3.8)
    let dune = UIBezierPath()
    dune.move(to: CGPoint(x: 1.5, y: 15))
    dune.addQuadCurve(to: CGPoint(x: 15.5, y: 14), controlPoint: CGPoint(x: 6, y: 5))
    dune.addQuadCurve(to: CGPoint(x: 24.5, y: 12), controlPoint: CGPoint(x: 21, y: 11))
    dune.addQuadCurve(to: CGPoint(x: 11, y: 17.5), controlPoint: CGPoint(x: 21, y: 17))
    dune.addQuadCurve(to: CGPoint(x: 1.5, y: 21), controlPoint: CGPoint(x: 4, y: 18))
    dune.fill()
    fill([(6, 22.5), (13, 19.5), (20, 18.5), (24.5, 16), (24.5, 22.5)])
  }

  private static func ruts() {
    for side: CGFloat in [-1, 1] {
      func x(_ distance: CGFloat) -> CGFloat { 13 + side * distance }
      fill([(x(2), 3), (x(5), 3), (x(12), 23), (x(4), 23)])
      cut {
        for y: CGFloat in [6, 10, 15, 21] {
          line([(x(1), y - 2.6), (x(12), y + 0.5)], 1.6)
        }
      }
    }
  }

  private static func slope(up: Bool) {
    guard let context = UIGraphicsGetCurrentContext() else { return }
    fill(up ? [(4, 24), (24, 14), (24, 24)] : [(2, 14), (22, 24), (2, 24)])
    context.saveGState()
    context.translateBy(x: 13, y: 11.5)
    context.rotate(by: (up ? -1 : 1) * .pi / 7)
    context.translateBy(x: -13, y: -12)
    fill([(3.5, 15), (3.5, 6), (14, 6), (17.5, 10), (22, 11), (22, 15)])
    cut {
      fill([(5.5, 8), (9, 8), (9, 10.5), (5.5, 10.5)])
      fill([(11, 8), (13.5, 8), (15.5, 10.5), (11, 10.5)])
      disc(7.5, 16, 3.3)
      disc(18.5, 16, 3.3)
    }
    disc(7.5, 16, 2.15)
    disc(18.5, 16, 2.15)
    context.restoreGState()
  }

  private static func washout() {
    fill([(1, 5), (13.5, 5), (8, 12), (12, 14), (7, 22), (1, 22)])
    fill([(16.5, 5), (25, 5), (25, 22), (10, 22), (16, 13), (12, 11)])
    cut {
      line([(1, 13), (5, 13)], 2)
      line([(20, 13), (25, 13)], 2)
    }
  }

  private static func narrow() {
    line([(9.5, 3), (9.5, 10), (5, 17), (5, 23)], 2.8)
    line([(16.5, 3), (16.5, 10), (21, 17), (21, 23)], 2.8)
    fill([(1, 3), (6.5, 7), (1, 11)])
    fill([(25, 3), (19.5, 7), (25, 11)])
  }

  private static func blocked() {
    for x: CGFloat in [6, 20] {
      line([(x, 16), (x, 22)], 3.2)
      disc(x, 5, 1.9)
    }
    UIBezierPath(roundedRect: CGRect(x: 1, y: 8.5, width: 24, height: 8), cornerRadius: 1.4).fill()
    cut {
      for x: CGFloat in [3, 10.5, 18] {
        line([(x, 16.5), (x + 4, 8.5)], 2.5)
      }
    }
  }

  private static func bridge() {
    line([(2, 11), (24, 11)], 2.8)
    for x: CGFloat in [4, 10, 16, 22] { line([(x, 5), (x, 11)], 2) }
    line([(2, 5), (24, 5)])
    fill([(3, 11), (23, 11), (23, 20), (3, 20)])
    cut { disc(13, 20.5, 7.3) }
    wave(22.5)
  }

  private static func recovery() {
    line([(13, 2), (13, 6)], 3)
    UIBezierPath(roundedRect: CGRect(x: 8, y: 5, width: 10, height: 6), cornerRadius: 2).fill()
    let hook = UIBezierPath()
    hook.move(to: CGPoint(x: 13, y: 10))
    hook.addCurve(to: CGPoint(x: 7, y: 17), controlPoint1: CGPoint(x: 13, y: 14),
                  controlPoint2: CGPoint(x: 7, y: 13))
    hook.addArc(withCenter: CGPoint(x: 13, y: 17), radius: 6, startAngle: .pi, endAngle: 0, clockwise: false)
    hook.lineWidth = 3.5
    hook.lineCapStyle = .round
    hook.stroke()
    fill([(13.5, 17), (21, 12), (20.5, 19)])
  }

  private static func air() {
    disc(10.5, 14.5, 9.5)
    cut {
      disc(10.5, 14.5, 5.4)
      disc(18, 8, 8.1)
    }
    disc(10.5, 14.5, 2.5)
    disc(18, 8, 6.8)
    cut { disc(18, 8, 4.5) }
    line([(17, 9), (20, 6)], 2.1)
    disc(17, 9, 1.35)
  }

  private static func waterfall() {
    for x: CGFloat in [3, 8, 13] {
      let flow = UIBezierPath()
      flow.move(to: CGPoint(x: x, y: 4))
      flow.addQuadCurve(to: CGPoint(x: x + 8, y: 12), controlPoint: CGPoint(x: x + 8, y: 4))
      flow.addLine(to: CGPoint(x: x + 8, y: 17))
      flow.lineCapStyle = .round
      flow.lineWidth = 2.5
      flow.stroke()
    }
    wave(21.5)
  }
}
