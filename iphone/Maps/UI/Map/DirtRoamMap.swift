import UIKit
import CoreLocation
import SafariServices

/// Twine supplies English as the fallback for untranslated locales. Use the user's
/// region for numeric substitutions, independently of the selected app language.
func DRL(_ key: String, _ arguments: CVarArg...) -> String {
  let format = Bundle.main.localizedString(forKey: key, value: nil, table: nil)
  return arguments.isEmpty ? format : String(format: format, locale: Locale.current, arguments: arguments)
}

extension DirtRoamPoint {
  private static let compactBadges = NSCache<UIImage, UIImage>()

  /// A pin is a saved observation. Keep its date in callouts and VoiceOver, off the moving map.
  var mapReportDescription: String? {
    guard let observedDepthText else { return trailSummary }
    return [difficulty?.title, DRL("dirtroam_m_reported_depth", observedDepthText)].compactMap { $0 }.joined(separator: " · ")
  }

  /// Keep colored pins distinct from both the charcoal HUD and light menu backgrounds.
  var compactBadge: UIImage {
    guard let badge else { return glyph }
    if let cached = Self.compactBadges.object(forKey: badge) { return cached }
    let size = CGSize(width: 30, height: 30)
    let compact = UIGraphicsImageRenderer(size: size).image { _ in
      let rect = CGRect(origin: .zero, size: size)
      UIColor.white.setFill()
      UIBezierPath(ovalIn: rect).fill()
      badge.draw(in: rect.insetBy(dx: 1.25, dy: 1.25))
    }.withRenderingMode(.alwaysOriginal)
    Self.compactBadges.setObject(compact, forKey: badge)
    return compact
  }
}

enum TrailStyle {
  static let native = "DirtRoam.native"
  static let pageInk = UIColor { $0.userInterfaceStyle == .dark ? paper :
    UIColor(red: 0.06, green: 0.17, blue: 0.15, alpha: 1) }
  static let pageIcon = UIColor { $0.userInterfaceStyle == .dark ?
    UIColor(red: 0.68, green: 0.80, blue: 0.77, alpha: 1) :
    UIColor(red: 0.08, green: 0.32, blue: 0.26, alpha: 1) }
  static let surface = UIColor { $0.userInterfaceStyle == .dark ?
    UIColor(red: 0.145, green: 0.153, blue: 0.173, alpha: 1) : .white }
  static let pine = UIColor(red: 0.083, green: 0.09, blue: 0.106, alpha: 1)
  static let paper = UIColor(red: 0.964, green: 0.967, blue: 0.974, alpha: 1)
  static let orange = UIColor(red: 1, green: 0.46, blue: 0.17, alpha: 1)
  static let bg = UIColor { $0.userInterfaceStyle == .dark ? pine : paper }
  static let ink = UIColor { $0.userInterfaceStyle == .dark ? paper : pine }
  static let accent = UIColor { $0.userInterfaceStyle == .dark ? orange : pine }
  static var vehicle: String { DirtRoamVehicles.vehicleName }

  // Outline for the orange map action. Keep the filled markPin for the library's light and dark surfaces.
  static let markOutline: UIImage = {
    UIGraphicsImageRenderer(size: CGSize(width: 24, height: 24)).image { renderer in
      let c = renderer.cgContext
      c.setLineWidth(2)
      c.setLineCap(.round)
      c.setLineJoin(.round)
      c.addArc(center: CGPoint(x: 12, y: 10), radius: 8, startAngle: 0.14, endAngle: -.pi, clockwise: true)
      c.addCurve(to: CGPoint(x: 11.4, y: 21.8), control1: CGPoint(x: 4, y: 15), control2: CGPoint(x: 9.54, y: 20.2))
      c.addQuadCurve(to: CGPoint(x: 12.6, y: 21.8), control: CGPoint(x: 12, y: 22.2))
      c.addLine(to: CGPoint(x: 13.4, y: 21.1))
      c.addEllipse(in: CGRect(x: 9, y: 7, width: 6, height: 6))
      c.move(to: CGPoint(x: 16, y: 18))
      c.addLine(to: CGPoint(x: 22, y: 18))
      c.move(to: CGPoint(x: 19, y: 15))
      c.addLine(to: CGPoint(x: 19, y: 21))
      c.strokePath()
    }.withRenderingMode(.alwaysTemplate)
  }()

  static let markPin: UIImage = {
    let renderer = UIGraphicsImageRenderer(size: CGSize(width: 28, height: 24))
    return renderer.image { renderer in
      let c = renderer.cgContext
      c.setLineJoin(.round)
      c.setLineCap(.round)
      c.setFillColor(orange.cgColor)
      c.setStrokeColor(pine.cgColor)
      c.setLineWidth(1.25)
      c.move(to: CGPoint(x: 9, y: 22.8))
      c.addCurve(to: CGPoint(x: 1, y: 9), control1: CGPoint(x: 6.8, y: 20), control2: CGPoint(x: 1, y: 14))
      c.addArc(center: CGPoint(x: 9, y: 9), radius: 8, startAngle: .pi, endAngle: 2 * .pi, clockwise: false)
      c.addCurve(to: CGPoint(x: 9, y: 22.8), control1: CGPoint(x: 17, y: 14), control2: CGPoint(x: 11.2, y: 20))
      c.closePath()
      c.drawPath(using: .fillStroke)
      let hole = CGRect(x: 6, y: 6, width: 6, height: 6)
      c.setBlendMode(.clear)
      c.fillEllipse(in: hole)
      c.setBlendMode(.normal)
      c.strokeEllipse(in: hole)
      // Outline the plus on pale maps. Keep the tip of the pin unobstructed.
      for (color, width) in [(pine, CGFloat(4.25)), (orange, CGFloat(2.25))] {
        c.setStrokeColor(color.cgColor)
        c.setLineWidth(width)
        c.move(to: CGPoint(x: 18.5, y: 16))
        c.addLine(to: CGPoint(x: 25.5, y: 16))
        c.move(to: CGPoint(x: 22, y: 12.5))
        c.addLine(to: CGPoint(x: 22, y: 19.5))
        c.strokePath()
      }
    }.withRenderingMode(.alwaysOriginal)
  }()
}

// All phone pages share the map's navigation stack. Keep the appearance local to
// each navigation item so the downloader and system pickers keep their own styles.
extension UINavigationItem {
  func configureDirtRoamRoot(title text: String) {
    title = text
    titleView = UIView(frame: CGRect(x: 0, y: 0, width: 1, height: 1))
    hidesBackButton = true
    let heading = UILabel()
    heading.styleName = TrailStyle.native
    heading.text = text
    heading.textColor = TrailStyle.pageInk
    heading.font = UIFontMetrics(forTextStyle: .title1)
      .scaledFont(for: .systemFont(ofSize: 29, weight: .bold), maximumPointSize: 34)
    heading.adjustsFontForContentSizeCategory = true
    heading.adjustsFontSizeToFitWidth = true
    heading.accessibilityTraits = .header
    let logo = UIImageView(image: UIImage(named: "DirtRoamLaunchMark"))
    logo.contentMode = .scaleAspectFit
    logo.widthAnchor.constraint(equalToConstant: 36).isActive = true
    logo.heightAnchor.constraint(equalToConstant: 36).isActive = true
    let left = UIBarButtonItem(customView: heading)
    let right = UIBarButtonItem(customView: logo)
    if #available(iOS 26.0, *) {
      left.hidesSharedBackground = true
      right.hidesSharedBackground = true
    }
    leftBarButtonItem = left
    rightBarButtonItem = right
  }

  fileprivate func configureForTrail() {
    largeTitleDisplayMode = .never
    backButtonDisplayMode = .minimal
    let appearance = UINavigationBarAppearance()
    appearance.configureWithOpaqueBackground()
    appearance.backgroundColor = TrailStyle.bg
    appearance.shadowColor = .clear
    appearance.titleTextAttributes = [.foregroundColor: TrailStyle.ink, .font: UIFont.systemFont(ofSize: 17, weight: .bold)]
    for item in [appearance.buttonAppearance, appearance.backButtonAppearance, appearance.doneButtonAppearance] {
      item.normal.titleTextAttributes = [.foregroundColor: TrailStyle.accent]
    }
    standardAppearance = appearance
    scrollEdgeAppearance = appearance
    compactAppearance = appearance
    compactScrollEdgeAppearance = appearance
  }
}

@objc(DirtRoamPage) class DirtRoamPage: MWMViewController {
  override func viewDidLoad() {
    super.viewDidLoad()
    navigationItem.configureForTrail()
  }
}

@objc(DirtRoamTablePage) class DirtRoamTablePage: MWMTableViewController {
  override func viewDidLoad() {
    super.viewDidLoad()
    navigationItem.configureForTrail()
  }
}

extension UIViewController {
  // Wait for the map to resume rendering before moving the camera or opening a new destination.
  func returnToDirtRoamMap(completion: @escaping () -> Void = {}) {
    guard let navigation = navigationController, let map = MapViewController.shared(),
          navigation.viewControllers.contains(map) else { return }
    navigation.popToViewController(map, animated: true)
    navigation.afterTrailTransition(to: map, completion: completion)
  }
}

extension UINavigationController {
  func afterTrailTransition(to page: UIViewController, completion: @escaping () -> Void) {
    let finish = { [weak self, weak page] in
      guard let page, self?.topViewController === page else { return }
      completion()
    }
    guard let coordinator = transitionCoordinator,
          coordinator.animate(alongsideTransition: nil, completion: { context in
            if !context.isCancelled { finish() }
          }) else { finish(); return }
  }
}

private final class TrailGlass: UIVisualEffectView {
  init(_ radius: CGFloat) {
    super.init(effect: UIBlurEffect(style: .systemMaterial))
    isUserInteractionEnabled = false
    contentView.backgroundColor = TrailStyle.surface.withAlphaComponent(UIAccessibility.isReduceTransparencyEnabled ? 1 : 0.53)
    layer.cornerRadius = radius
    layer.cornerCurve = .continuous
    clipsToBounds = true
    layer.borderWidth = 1
    layer.borderColor = UIColor.white.withAlphaComponent(0.16).cgColor
  }

  required init?(coder: NSCoder) { fatalError() }
}

/// Temporary panels slide over the credit without changing its position.
struct DirtRoamMapCredit: Equatable {
  static let markHeight: CGFloat = 49
  static let markSpacing: CGFloat = 10

  let frame: CGRect
  let title: String
  let lines: Int
  let panelWidth: CGFloat

  init(edge: CGRect, wide: Bool, dockHeight: CGFloat, topographic: Bool, online: Bool) {
    // Keep room for the route panel in landscape, even when it is closed.
    let maxPanelWidth: CGFloat = 430
    let gap: CGFloat = 12
    let inlineWidth: CGFloat = 302
    let singleLine = wide && edge.width >= maxPanelWidth + gap + inlineWidth
    let stacked = topographic && !singleLine
    lines = stacked ? 2 : 1
    title = topographic
      ? (stacked ? "© OpenStreetMap · SRTM\n© OpenTopoMap (CC BY-SA)" : "© OpenStreetMap · SRTM · © OpenTopoMap (CC BY-SA)")
      : "© OpenStreetMap"
    let width: CGFloat = topographic ? (stacked ? 165 : inlineWidth) : 108
    let height: CGFloat = stacked ? 33 : 21
    let reserved = wide ? max(152, width + gap) : 0
    panelWidth = min(maxPanelWidth, max(0, edge.width - reserved))
    if wide {
      let baseline = edge.maxY - Self.markHeight - Self.markSpacing
      frame = CGRect(x: edge.maxX - width, y: baseline - height, width: width, height: height)
    } else {
      // The standard online tile service needs an unobstructed credit even with a route selected.
      let y = online && !topographic ? edge.minY + 54 : edge.maxY - dockHeight - 26 - height
      frame = CGRect(x: edge.minX, y: y, width: min(width, max(0, edge.width - 126)), height: height)
    }
  }
}

/// Retain the native map and pass all touches outside the controls through to the renderer.
@objc(DirtRoamMap)
final class DirtRoamMap: UIView, BookmarksObserver {
  private weak var owner: MapViewController?
  private var materials = [(UIView, TrailGlass)]()
  private let altitude = UIButton(type: .system)
  private let summit = UIImageView(image: DirtRoamMapIcons.mountain)
  private let elevationText = UILabel()
  private let attribution = UIButton(type: .system)
  private var currentCredit: DirtRoamMapCredit?
  private let restoreControls = UIButton(type: .system)
  private var onlineMapActive = false
  private var topoCredit = false
  private var markerPending = true
  private var hasCustomMarker = false
  private let layers = UIButton(type: .system)
  private let north = UIButton(type: .system)
  private let levels = UIButton(type: .system)
  private let centerMap = UIButton(type: .system)
  private let mark = UIButton(type: .system)
  #if DEBUG
  private let radarLayer = DirtRoamRadarOverlay(frame: .zero)
  #endif
  private let weatherLayer = DirtRoamWeatherOverlay(frame: .zero)
  private let card = UIView()
  private let title = UILabel()
  private let detail = UILabel()
  private let routeButton = UIButton(type: .system)
  private let overview = UIButton(type: .system)
  private let closePreview = UIButton(type: .system)
  private let compass = DirtRoamCompass()
  private let previewCaption = UILabel()
  private let stepDistance = UILabel()
  private let backToMap = UIButton(type: .system)
  private let advance = UIButton(type: .system)
  private let marker = DirtRoamPreviewMarker(frame: .zero)
  private var steps: DirtRoamRouteSteps?
  private var previewMeters = 0.0
  private var playback: Timer?
  private var collapsed = false
  private var paintedTrack: MWMTrackID?
  @objc private(set) var showsRouteSteps = false
  private var fitRestoredTrack = false
  private weak var suppressedDock: UIView?
  private var track: Track?
  private var stats: TrackInfo?
  private var clock: Timer?
  private var pins: [(DirtRoamPoint, UIButton)] = []
  private var pointSummary = ""
  private(set) static var northUp = false

  static func toggleOrientation() {
    guard let map = MapViewController.shared() else { return }
    northUp.toggle()
    if northUp { map.pointNorth() }
    FrameworkHelper.setCarPlayNorthUp(northUp, recenter: !northUp || LocationManager.lastLocation() != nil)
    map.refreshDirtRoam()
  }
  private var reloadPending = false
  private let recorder = TrackRecordingManager.shared
  private var planner: DirtRoamPlanner?
  @objc var isPlanning: Bool { planner != nil }

  @objc func consumeEditTap(_ coordinate: CLLocationCoordinate2D) -> Bool {
    guard let planner, owner?.controlsView.isHidden == false, window != nil else { return false }
    planner.tap(coordinate)
    return true
  }

  @objc private func planFrom(_ notification: Notification) {
    guard let owner, let start = notification.object as? DirtRoamPlanner.Start else { return }
    startPlanner(owner, start: start)
  }

  private func startPlanner(_ map: MapViewController, start: DirtRoamPlanner.Start? = nil) {
    guard planner == nil, map.navigationController?.topViewController === map else { return }
    guard !MWMRouter.isRoutingActive(), !recorder.isActive() || start?.measuring == true else {
      Toast.show(withText: DRL("dirtroam_m_end_guidance"))
      return
    }
    let editor = DirtRoamPlanner(owner: map, start: start) { [weak self, weak map] saved in
      guard let self, let map else { return }
      planner?.removeFromSuperview()
      planner = nil
      map.controlsManager.hidden = false
      if let saved {
        _ = MWMRouter.showTrackOverview(saved.trackId)
        NotificationCenter.default.post(name: .init("DirtRoam.track"), object: saved)
      }
      refresh()
      setNeedsLayout()
      layoutIfNeeded()
    }
    planner = editor
    map.controlsManager.hidden = true
    map.controlsView.addSubview(editor)
    refresh()
    setNeedsLayout()
    layoutIfNeeded()
  }

  // Track IDs are allocated again when KML is read. Never restore a legacy numeric preference.
  // Routes without a unique origin can still be selected for the current session.
  private var selectedOrigin: String? {
    get { UserDefaults.standard.object(forKey: "DirtRoam.selection") as? String }
    set { UserDefaults.standard.set(newValue, forKey: "DirtRoam.selection") }
  }

  private func updateSelection(_ id: UInt64?) {
    let manager = BookmarksManager.shared()
    guard let id, manager.hasTrack(id), manager.category(forTrackId: id).isVisible,
          case let current = manager.track(withId: id), current.isVisible else {
      if selectedOrigin != nil { selectedOrigin = nil }
      track = nil
      stats = nil
      resetPreview()
      return
    }
    let changed = track?.trackId != id
    track = current
    stats = MWMRouter.trackStatistics(id)
    if changed {
      resetPreview()
      fitRestoredTrack = true
    }
    rebuildSteps()
  }

  @objc(initWithOwner:)
  init(owner: MapViewController) {
    self.owner = owner
    super.init(frame: owner.controlsView.bounds)
    autoresizingMask = [.flexibleWidth, .flexibleHeight]
    isHidden = true
    owner.controlsView.addSubview(self)
    weatherLayer.frame = bounds
    weatherLayer.isUserInteractionEnabled = false
    weatherLayer.project = { [weak owner] coordinate in
      owner?.dirtPoint(latitude: coordinate.latitude, longitude: coordinate.longitude)
    }
    #if DEBUG
    radarLayer.frame = bounds
    radarLayer.project = weatherLayer.project
    radarLayer.isUserInteractionEnabled = false
    addSubview(radarLayer)
    #endif
    addSubview(weatherLayer)
    marker.frame = bounds
    marker.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    marker.isUserInteractionEnabled = false
    marker.isHidden = true
    addSubview(marker)
    style(altitude, nil, DRL("dirtroam_p_gps_altitude"), "altitude")
    style(layers, nil, DRL("dirtroam_p_layers"), "layers")
    style(north, nil, DRL("dirtroam_m_north"), "north")
    style(levels, nil, DRL("dirtroam_p_inclination"), "levels")
    style(centerMap, nil, DRL("dirtroam_m_center"), "center")
    layers.setImage(DirtRoamMapIcons.layers, for: .normal)
    levels.setImage(DirtRoamMapIcons.inclination, for: .normal)
    centerMap.setImage(DirtRoamMapIcons.recenter, for: .normal)
    for button in [layers, levels, north, centerMap] { button.tintColor = TrailStyle.pageInk }
    north.addSubview(compass)
    style(mark, nil, DRL("dirtroam_w_mark"), "mark", orange: true)
    let markInk = UIColor(red: 0.055, green: 0.153, blue: 0.137, alpha: 1)
    var pinStyle = UIButton.Configuration.plain()
    pinStyle.image = TrailStyle.markOutline
    pinStyle.baseForegroundColor = markInk
    pinStyle.attributedTitle = AttributedString(DRL("dirtroam_mark"), attributes: AttributeContainer().font(
      .systemFont(ofSize: 16, weight: .bold)))
    pinStyle.contentInsets = .init(top: 0, leading: 8, bottom: 0, trailing: 10)
    pinStyle.imagePadding = 9
    mark.configuration = pinStyle
    mark.layer.shadowColor = UIColor.black.cgColor
    mark.layer.shadowOffset = CGSize(width: 0, height: 3)
    mark.layer.shadowRadius = 6
    mark.layer.shadowOpacity = 0.2

    card.isHidden = true
    altitude.setImage(nil, for: .normal)
    summit.tintColor = TrailStyle.pageInk
    previewCaption.styleName = TrailStyle.native
    previewCaption.font = .systemFont(ofSize: 10, weight: .semibold)
    previewCaption.textColor = TrailStyle.pageInk.withAlphaComponent(0.78)
    previewCaption.text = DRL("dirtroam_r_preview")
    previewCaption.isHidden = true
    altitude.addSubview(previewCaption)
    summit.contentMode = .scaleAspectFit
    elevationText.font = .monospacedDigitSystemFont(ofSize: 16, weight: .bold)
    elevationText.textColor = TrailStyle.pageInk
    elevationText.adjustsFontSizeToFitWidth = true
    elevationText.minimumScaleFactor = 0.75
    altitude.addSubview(summit)
    altitude.addSubview(elevationText)
    if UIDevice.current.userInterfaceIdiom == .phone {
      // Attribution stays on the map even if the user hides the floating controls.
      owner.controlsView.addSubview(restoreControls)
      var restore = UIButton.Configuration.tinted()
      restore.image = UIImage(systemName: "arrow.down.right.and.arrow.up.left")
      restore.title = DRL("dirtroam_m_show_controls")
      restore.imagePadding = 8
      restore.baseForegroundColor = TrailStyle.ink
      restore.background.backgroundColor = TrailStyle.surface
      restore.cornerStyle = .capsule
      restoreControls.configuration = restore
      restoreControls.layer.shadowOpacity = 0.16
      restoreControls.layer.shadowRadius = 5
      restoreControls.layer.shadowOffset = CGSize(width: 0, height: 2)
      restoreControls.isHidden = true
      restoreControls.accessibilityIdentifier = "DirtRoam.restoreControls"
      restoreControls.addAction(UIAction { [weak owner] _ in
        owner?.controlsManager.hidden = false
      }, for: .touchUpInside)
      owner.controlsView.insertSubview(attribution, belowSubview: self)
      attribution.styleName = TrailStyle.native
      attribution.accessibilityIdentifier = "DirtRoam.mapCredit"
      attribution.setTitleColor(TrailStyle.pageInk, for: .normal)
      attribution.titleLabel?.font = .systemFont(ofSize: 10.5, weight: .medium)
      attribution.backgroundColor = TrailStyle.surface.withAlphaComponent(0.92)
      attribution.layer.cornerCurve = .continuous
      attribution.layer.cornerRadius = 7
      attribution.accessibilityLabel = DRL("dirtroam_m_osm_credit")
      attribution.accessibilityTraits = .link
      attribution.titleLabel?.textAlignment = .center
      attribution.titleLabel?.adjustsFontSizeToFitWidth = true
      attribution.titleLabel?.minimumScaleFactor = 0.85
      attribution.addAction(UIAction { [weak owner, weak self] _ in
        let page = self?.topoCredit == true ? "https://opentopomap.org/about#verwendung" : "https://www.openstreetmap.org/copyright"
        guard let url = URL(string: page) else { return }
        owner?.present(SFSafariViewController(url: url), animated: true)
      }, for: .touchUpInside)
    }
    addSubview(card)
    glass(card, 24)
    title.font = .systemFont(ofSize: 21, weight: .bold)
    title.textColor = TrailStyle.pageInk
    detail.font = .systemFont(ofSize: 13, weight: .medium)
    detail.textColor = TrailStyle.pageInk.withAlphaComponent(0.78)
    detail.adjustsFontSizeToFitWidth = true
    detail.minimumScaleFactor = 0.8
    card.addSubview(title)
    card.addSubview(detail)
    style(overview, "chevron.right", DRL("dirtroam_r_details"), "detail", in: card, clear: true)
    overview.contentHorizontalAlignment = .right
    style(closePreview, "xmark", DRL("dirtroam_m_remove_preview"), "closePreview", in: card, clear: true)
    closePreview.backgroundColor = TrailStyle.ink.withAlphaComponent(0.08)
    closePreview.layer.cornerRadius = 22
    closePreview.isHidden = true
    style(routeButton, "location.fill", DRL("dirtroam_r_start_route"), "start", in: card, orange: true)
    stepDistance.styleName = TrailStyle.native
    stepDistance.font = .monospacedDigitSystemFont(ofSize: 17, weight: .bold)
    stepDistance.textAlignment = .right
    stepDistance.textColor = TrailStyle.pageInk
    stepDistance.adjustsFontSizeToFitWidth = true
    stepDistance.minimumScaleFactor = 0.7
    stepDistance.isHidden = true
    card.addSubview(stepDistance)
    style(backToMap, nil, DRL("dirtroam_p_map"), "overview", in: card, clear: true)
    backToMap.backgroundColor = TrailStyle.pageIcon.withAlphaComponent(0.09)
    backToMap.layer.cornerRadius = 16
    backToMap.layer.cornerCurve = .continuous
    backToMap.setTitleColor(TrailStyle.pageInk, for: .normal)
    backToMap.tintColor = TrailStyle.pageInk
    backToMap.setImage(DirtRoamMapIcons.map, for: .normal)
    backToMap.setTitle("  " + DRL("dirtroam_p_map"), for: .normal)
    backToMap.accessibilityHint = DRL("dirtroam_m_overview_hint")
    style(advance, nil, DRL("dirtroam_m_advance"), "advance", in: card, orange: true)
    for button in [backToMap, advance] {
      button.isHidden = true
      button.titleLabel?.adjustsFontSizeToFitWidth = true
      button.titleLabel?.minimumScaleFactor = 0.8
    }
    let center = NotificationCenter.default
    center.addObserver(self, selector: #selector(planFrom(_:)), name: .init("DirtRoam.planFrom"), object: nil)
    center.addObserver(self, selector: #selector(action(_:)), name: .init("DirtRoam.action"), object: nil)
    center.addObserver(self, selector: #selector(pointFilterChanged), name: .init("DirtRoam.pointFilter"), object: nil)
    center.addObserver(self, selector: #selector(selectRoute(_:)), name: .init("DirtRoam.track"), object: nil)
    center.addObserver(self, selector: #selector(hideRoute(_:)), name: .init("DirtRoam.hideTrack"), object: nil)
    center.addObserver(self, selector: #selector(weather(_:)), name: .init("DirtRoam.weather"), object: nil)
    #if DEBUG
    center.addObserver(self, selector: #selector(weather(_:)), name: .init("DirtRoam.radar"), object: nil)
    #endif
    center.addObserver(self, selector: #selector(markerChanged), name: DirtRoamVehicles.didChange, object: nil)
    BookmarksManager.shared().add(self)
    onBookmarksChanged()
  }

  required init?(coder: NSCoder) { fatalError() }

  @objc func setOnlineMapActive(_ active: Bool) {
    if onlineMapActive != active {
      onlineMapActive = active
      setNeedsLayout()
    }
    updateAttribution()
  }

  @objc func updateAttribution() {
    let topo = onlineMapActive && UserDefaults.standard.bool(forKey: "DirtRoam.onlineTopo")
    guard topo != topoCredit else { return }
    topoCredit = topo
    attribution.accessibilityLabel = topo ? DRL("dirtroam_m_topo_credit") : DRL("dirtroam_m_osm_credit")
    setNeedsLayout()
  }

  @objc private func markerChanged() {
    markerPending = true
    refresh()
  }

  override func didMoveToWindow() {
    super.didMoveToWindow()
    clock?.invalidate()
    if window == nil {
      stopPlayback()
      setDockHidden(false)
      syncPreview()
    }
    syncNativePins()
    guard window != nil, UIDevice.current.userInterfaceIdiom == .phone else { return }
    clock = Timer.scheduledTimer(withTimeInterval: 0.7, repeats: true) { [weak self] timer in
      guard let self else { timer.invalidate(); return }
      self.refresh()
    }
  }

  private func glass(_ base: UIView, _ radius: CGFloat) {
    let blur = TrailGlass(radius)
    // UIButton can reorder its internal image view when a symbol or state changes.
    // Keep the material in its own sibling behind the entire control.
    insertSubview(blur, belowSubview: base)
    materials.append((base, blur))
    base.layer.shadowColor = UIColor.black.cgColor
    base.layer.shadowOffset = CGSize(width: 0, height: 3)
    base.layer.shadowOpacity = 0.15
    base.layer.shadowRadius = 7
  }

  private func style(_ button: UIButton, _ symbol: String?, _ label: String, _ command: String,
                     in base: UIView? = nil, orange: Bool = false, clear: Bool = false) {
    (base ?? self).addSubview(button)
    if orange {
      button.backgroundColor = TrailStyle.orange
      button.layer.cornerRadius = 16
      button.layer.cornerCurve = .continuous
      button.layer.borderWidth = 1
      button.layer.borderColor = UIColor.white.withAlphaComponent(0.4).cgColor
    } else if !clear {
      glass(button, button === altitude ? 16 : 15)
    }
    if let symbol {
      let config = UIImage.SymbolConfiguration(pointSize: 18, weight: .semibold)
      button.setImage(UIImage(systemName: symbol, withConfiguration: config) ?? UIImage(systemName: "map"), for: .normal)
    }
    button.tintColor = orange ? TrailStyle.pine : TrailStyle.ink
    button.setTitleColor(button.tintColor, for: .normal)
    button.titleLabel?.font = .systemFont(ofSize: 16, weight: .bold)
    button.accessibilityLabel = label
    button.accessibilityIdentifier = "DirtRoam." + command
    button.addAction(UIAction { [weak self] _ in self?.handle(command) }, for: .touchUpInside)
  }

  override func hitTest(_ point: CGPoint, with event: UIEvent?) -> UIView? {
    let hit = super.hitTest(point, with: event)
    return hit === self ? nil : hit
  }

  override func layoutSubviews() {
    super.layoutSubviews()
    let frame = bounds.inset(by: safeAreaInsets)
    let edge = frame.insetBy(dx: 18, dy: 10)
    let wide = bounds.width > bounds.height
    let buttonWidth = min(edge.width, max(196, restoreControls.intrinsicContentSize.width))
    let buttonHeight = max(46, restoreControls.intrinsicContentSize.height)
    let right = edge.maxX - 46
    let y = edge.minY
    let dockHeight: CGFloat = safeAreaInsets.bottom < 8 ? 81 : 70
    let credit = DirtRoamMapCredit(edge: edge, wide: wide, dockHeight: dockHeight,
                                   topographic: topoCredit, online: onlineMapActive)
    if currentCredit != credit {
      currentCredit = credit
      attribution.titleLabel?.numberOfLines = credit.lines
      attribution.setTitle(credit.title, for: .normal)
      attribution.frame = credit.frame
    }
    let centeredX = edge.midX - buttonWidth / 2
    var restoreFrame = CGRect(x: centeredX, y: edge.maxY - buttonHeight, width: buttonWidth, height: buttonHeight)
    if wide, restoreFrame.intersects(credit.frame) {
      restoreFrame.origin.x = max(edge.minX, credit.frame.minX - 12 - buttonWidth)
    }
    restoreControls.frame = restoreFrame
    let width = credit.panelWidth
    let bottom = edge.maxY - (showsRouteSteps ? 0 : dockHeight)
    let h: CGFloat = showsRouteSteps ? (wide ? 115 : 136) : (wide ? 69 : 126)
    card.frame = CGRect(x: wide ? edge.minX : edge.midX - width / 2, y: bottom - h, width: width, height: h)
    if showsRouteSteps {
      let inset: CGFloat = wide ? 12 : 16
      let closeX = width - 50
      let distanceWidth = min(89, width * 0.24)
      let textWidth = max(0, closeX - distanceWidth - inset - 10)
      let y: CGFloat = wide ? 7 : 15
      closePreview.frame = CGRect(x: closeX, y: y, width: 44, height: 44)
      detail.frame = CGRect(x: inset, y: y, width: textWidth, height: 17)
      title.frame = CGRect(x: inset, y: y + 18, width: textWidth, height: 27)
      stepDistance.frame = CGRect(x: closeX - distanceWidth - 7, y: y, width: distanceWidth, height: 45)
      overview.frame = CGRect(x: 0, y: 0, width: closeX, height: y + 45)
      overview.setImage(nil, for: .normal)
      let half = (width - 2 * inset - 10) / 2
      backToMap.frame = CGRect(x: inset, y: h - inset - 46, width: half, height: 46)
      advance.frame = CGRect(x: inset + half + 10, y: backToMap.frame.minY, width: half, height: 46)
    } else {
      let closeX = width - (wide ? 198 : 54)
      closePreview.frame = CGRect(x: closeX, y: wide ? 12 : 10, width: 44, height: 44)
      let textWidth = max(0, closePreview.isHidden ? width - (wide ? 169 : 62) : closeX - 28)
      title.frame = CGRect(x: 17, y: 12, width: textWidth, height: 25)
      detail.frame = CGRect(x: 17, y: 39, width: textWidth + 5, height: 18)
      let overviewEnd = closePreview.isHidden ? width - (wide ? 150 : 20) : closeX
      overview.frame = CGRect(x: 12, y: 0, width: max(0, overviewEnd - 12), height: 62)
      overview.setImage(wide || !closePreview.isHidden ? nil : UIImage(systemName: "chevron.right"), for: .normal)
      routeButton.frame = wide ? CGRect(x: width - 146, y: 11, width: 135, height: 47) :
        CGRect(x: 16, y: 64, width: width - 32, height: 46)
      routeButton.titleLabel?.adjustsFontSizeToFitWidth = true
    }
    let markHeight = DirtRoamMapCredit.markHeight
    let markY = wide ? edge.maxY - markHeight : (card.isHidden ? bottom : card.frame.minY) - (showsRouteSteps ? 58 : 67)
    mark.frame = CGRect(x: edge.maxX - 118, y: markY, width: 118, height: markHeight)
    let altitudeWidth = min(222, edge.width - (wide ? 225 : 65), max(126, elevationText.intrinsicContentSize.width + 57))
    altitude.frame = CGRect(x: edge.minX, y: y, width: altitudeWidth, height: 46)
    summit.frame = CGRect(x: 13, y: 10, width: 23, height: 26)
    previewCaption.frame = CGRect(x: 43, y: 4, width: max(0, altitudeWidth - 54), height: 13)
    elevationText.frame = CGRect(x: 43, y: showsRouteSteps ? 16 : 0, width: max(0, altitudeWidth - 54),
                                 height: showsRouteSteps ? 24 : 46)
    weatherLayer.frame = bounds
    let legendBottom = wide ? (card.isHidden ? bottom : card.frame.minY) - 51 : markY - 8
    weatherLayer.legendFrame = CGRect(x: edge.minX, y: max(y + 54, legendBottom - 38),
                                      width: wide ? min(390, edge.width - 128) : edge.width, height: 38)
    #if DEBUG
    radarLayer.frame = bounds
    radarLayer.legendFrame = weatherLayer.legendFrame
    #endif
    let controls = [layers, north, levels, centerMap]
    for (i, b) in controls.enumerated() {
      b.frame = CGRect(x: right - (wide ? CGFloat(i) * 54 : 0), y: y + (wide ? 0 : CGFloat(i) * 56), width: 46, height: 46)
    }
    for (control, blur) in materials {
      blur.frame = control.frame
      blur.isHidden = control.isHidden
    }
    projectPins()
  }

  @objc func pauseRoutePreview() {
    guard playback != nil else { return }
    stopPlayback()
    updateStep()
  }

  @objc func refresh() {
    defer {
      syncNativePins()
      syncPreview()
    }
    guard UIDevice.current.userInterfaceIdiom == .phone, let owner, !FrameworkHelper.isFrameworkDestroyed(),
          window != nil, UIApplication.shared.applicationState == .active else { return }
    if let planner {
      restoreControls.isHidden = true
      isHidden = true
      if !owner.controlsView.isHidden && !owner.controlsManager.hidden { owner.controlsManager.hidden = true }
      planner.reproject()
      return
    }
    if markerPending {
      let marker = DirtRoamVehicles.mapMarker
      if (marker == nil && !hasCustomMarker) || owner.applyDirtRoamVehicle(marker) {
        markerPending = false
        hasCustomMarker = marker != nil
      }
    }
    let idle = !owner.controlsView.isHidden && owner.isMapFullyVisible()
    let visible = idle && !owner.controlsManager.hidden && owner.controlsManager.menuState == .inactive
    let showRestore = idle && owner.controlsManager.hidden
    if restoreControls.isHidden == showRestore {
      restoreControls.isHidden = !showRestore
      setNeedsLayout()
    }
    if isHidden == visible { isHidden = !visible; setNeedsLayout() }
    guard visible else { return }
    let following = owner.currentPositionMode == .follow || owner.currentPositionMode == .followAndRotate
    centerMap.tintColor = following ? TrailStyle.orange : TrailStyle.pageInk
    north.accessibilityLabel = canClosePreview || !Self.northUp ? DRL("dirtroam_m_north") : DRL("dirtroam_m_follow")
    if showsRouteSteps, canClosePreview, !collapsed, steps != nil { return }
    let fix = PhoneAltitude.current()
    let unavailable = LocationManager.isLocationProhibited() ? DRL("dirtroam_m_denied") :
      (CarPlayLocation.reliableFix(LocationManager.lastLocation()) == nil ? DRL("dirtroam_m_search_gps") : DRL("dirtroam_m_no_altitude"))
    var height = fix.map { AltitudeFormatter.altitudeString(fromMeters: $0.meters) } ?? unavailable
    #if targetEnvironment(simulator)
    if fix != nil { height += " · " + DRL("dirtroam_m_sim") }
    #endif
    let age = fix?.age.map { DRL("dirtroam_m_seconds_ago", $0) }
    let active = recorder.isActive()
    let info = active ? recorder.trackRecordingInfo : stats
    let climb = info.flatMap { $0.hasElevationInfo ? $0.ascent : nil }
    let label = height + (age.map { " · " + $0 } ?? climb.map { "   ↗ " + $0 } ?? "")
    if elevationText.text != label {
      elevationText.text = label
      setNeedsLayout()
    }
    altitude.accessibilityValue = age.map { DRL("dirtroam_m_last", height, $0) }
      ?? climb.map { DRL("dirtroam_m_altitude_ascent", height, $0) } ?? height
    let hideCard = !active && track == nil
    if card.isHidden != hideCard { card.isHidden = hideCard; setNeedsLayout() }
    let hideClose = !canClosePreview
    if closePreview.isHidden != hideClose { closePreview.isHidden = hideClose; setNeedsLayout() }
    title.text = active ? (recorder.isPaused ? DRL("dirtroam_r_paused") : DRL("dirtroam_m_recording_track")) : (track?.trackName.isEmpty == false ? track?.trackName : DRL("dirtroam_m_my_route"))
    let distance = info?.distance ?? track.map { String(format: "%.1f km", locale: Locale.current, Double($0.trackLengthMeters) / 1000) } ?? ""
    detail.text = active ? distance + " · " + recorder.elapsedText :
      distance + pointSummary
    overview.accessibilityLabel = [title.text, detail.text].compactMap { $0 }.joined(separator: ", ")
    let action = active ? DRL("dirtroam_m_view_recording") : DRL("dirtroam_r_start_route")
    routeButton.setTitle("  " + action, for: .normal)
    routeButton.accessibilityLabel = action
  }

  func onBookmarksLoadFinished() { onBookmarksChanged() }
  func onBookmarksDeleted(_: [NSNumber]) { onBookmarksChanged() }
  func onBookmarksCategoryDeleted(_: MWMMarkGroupID) { onBookmarksChanged() }

  func onBookmarksChanged() {
    guard !reloadPending else { return }
    reloadPending = true
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.reloadPending = false
      guard !FrameworkHelper.isFrameworkDestroyed(), BookmarksManager.shared().areBookmarksLoaded() else { return }
      if let origin = self.selectedOrigin {
        let resolved = BookmarksManager.shared().visibleTrackID(forRouteOrigin: origin)?.uint64Value
        // A deleted track must not silently transfer its selection to a copy during this session.
        self.updateSelection(self.track == nil || self.track?.trackId == resolved ? resolved : nil)
      } else if let current = self.track {
        self.updateSelection(current.trackId)
      }
      self.loadPins()
      self.refresh()
    }
  }

  @objc private func hideRoute(_ notification: Notification) {
    guard let id = (notification.object as? NSNumber)?.uint64Value else { return }
    if track?.trackId == id { updateSelection(nil) }
    onBookmarksChanged()
    refresh()
    setNeedsLayout()
  }

  private var canClosePreview: Bool {
    track != nil && !recorder.isActive() && !MWMRouter.hasTrackNavigationSession() &&
      !MWMRouter.isRoutingActive() && !MWMRouter.isOnRoute()
  }

  private func dismissPreview() {
    guard canClosePreview, let id = track?.trackId else { return }
    // Clear the persisted origin before publishing any visibility changes. A second import can share it.
    updateSelection(nil)
    let manager = BookmarksManager.shared()
    if manager.hasTrack(id) { manager.setTrack(id, isVisible: false) }
    NotificationCenter.default.post(name: .init("DirtRoam.hideTrack"), object: NSNumber(value: id))
  }

  @objc private func selectRoute(_ notification: Notification) {
    guard let item = notification.object as? Track else { return }
    resetPreview()
    updateSelection(item.trackId)
    // The route page/planner has already framed this explicit selection.
    fitRestoredTrack = false
    let manager = BookmarksManager.shared()
    let origin = track.flatMap { manager.routeOrigin(for: $0.trackId) }
    selectedOrigin = origin.flatMap { manager.visibleTrackID(forRouteOrigin: $0)?.uint64Value == item.trackId ? $0 : nil }
    loadPins()
    refresh()
    setNeedsLayout()
  }

  private var positions = [DirtRoamPoint]()
  private var pinIndex = [UInt64: Int]()

  @objc private func pointFilterChanged() {
    guard !FrameworkHelper.isFrameworkDestroyed(), BookmarksManager.shared().areBookmarksLoaded() else { return }
    rebuildSteps()
    loadPins()
    refresh()
    setNeedsLayout()
  }

  private var nativePinFilter: [NSNumber]?
  private var replacingNativePins = false
  private var pinWidths = [UInt64: CGFloat]()

  /// The iPhone preview draws its own waypoints. CarPlay and the map outside that preview
  /// still need native vector pins, limited by the user's independent point filter.
  private func syncNativePins(force: Bool = false) {
    guard let owner else { return }
    let replace = track != nil && window != nil && !isHidden && !owner.controlsView.isHidden &&
      !closePreview.isHidden && !CarPlayService.shared.isCarplayActivated
    guard force || replace != replacingNativePins, !FrameworkHelper.isFrameworkDestroyed(),
          BookmarksManager.shared().areBookmarksLoaded() else { return }
    replacingNativePins = replace
    owner.setDirtRoamVisiblePointIDs(replace ? [] : nativePinFilter)
  }

  private func loadPins() {
    positions = DirtRoamPointFilter.visiblePins()
    pinWidths.removeAll(keepingCapacity: true)
    nativePinFilter = DirtRoamPointFilter.isActive ? positions.map { NSNumber(value: $0.id) } : nil
    syncNativePins(force: true)
    pointSummary = ""
    // Use collection size, not the number of labels that fit at this zoom.
    let manager = BookmarksManager.shared()
    if let track, manager.hasTrack(track.trackId) {
      let group = manager.category(forTrackId: track.trackId)
      let count = group.bookmarksCount
      if count > 0 {
        let points = count == 1 ? DRL("dirtroam_m_one_waypoint") : DRL("dirtroam_m_waypoints", count)
        pointSummary = " · " + (group.trackCount > 1 ? DRL("dirtroam_m_collection", points) : points)
        if group.isVisible {
          let primary = Set(group.bookmarks.map(\.bookmarkId))
          positions = positions.filter { primary.contains($0.id) } + positions.filter { !primary.contains($0.id) }
        }
      }
    }
    pinIndex = Dictionary(positions.indices.map { (positions[$0].id, $0) }, uniquingKeysWith: { first, _ in first })
    pins.forEach { $0.1.removeFromSuperview() }
    pins.removeAll()
    projectPins()
  }

  private static let pinTitleFont = UIFont.systemFont(ofSize: 13, weight: .semibold)
  private static let pinReportFont = UIFont.monospacedDigitSystemFont(ofSize: 12, weight: .medium)

  private func pinWidth(_ pin: DirtRoamPoint) -> CGFloat {
    if let width = pinWidths[pin.id] { return width }
    let name = (pin.name as NSString).size(withAttributes: [.font: Self.pinTitleFont]).width
    let report = pin.trailSummary.map { ($0 as NSString).size(withAttributes: [.font: Self.pinReportFont]).width } ?? 0
    let width = min(report > 0 ? 168 : 152, 46 + ceil(max(name, report)))
    pinWidths[pin.id] = width
    return width
  }

  // Only allocate controls for pins visible at this zoom.
  @objc func projectPins() {
    if let owner, window != nil, !isHidden {
      compass.rotate(to: owner.dirtRoamNorthAngle)
      projectRoutePreview()
    }
    planner?.reproject()
    #if DEBUG
    radarLayer.reproject()
    #endif
    weatherLayer.reproject()
    guard let owner, !isHidden, bounds.width > 0, !positions.isEmpty || !pins.isEmpty else { return }
    let viewport = bounds.inset(by: safeAreaInsets).insetBy(dx: 6, dy: 4)
    let controls = [card, altitude, mark, layers, north, levels, centerMap, attribution]
    var occupied = controls.filter { !$0.isHidden }.map { convert($0.bounds, from: $0) }
    let cursor = showsRouteSteps ? marker.markerFrame : .null
    if DirtRoamWeatherOverlay.isActive { occupied.append(weatherLayer.legendFrame) }
    #if DEBUG
    if DirtRoamRadarOverlay.isActive { occupied.append(radarLayer.legendFrame) }
    #endif
    if !showsRouteSteps { occupied.append(CGRect(x: 0, y: viewport.maxY - 80, width: bounds.width, height: 80)) }
    var next = [(DirtRoamPoint, UIButton)]()
    let old = Dictionary(pins.map { ($0.0.id, $0.1) }, uniquingKeysWith: { first, _ in first })
    // Prefer positions that leave nearby waypoints visible. Bound the lookahead so a
    // dense GPX does not require pairwise checks against the entire collection.
    // Reserve the first labels for the current stop and the next one on the selected GPX.
    // Otherwise a nearby, unrelated point can crowd out the waypoint named on the card.
    var priority = [Int]()
    if showsRouteSteps, let steps {
      for id in [steps.waypoint(at: previewMeters)?.pointID, steps.next(after: previewMeters)?.pointID] {
        if let id, let index = pinIndex[id] { priority.append(index) }
      }
    }
    var stops = priority.makeIterator()
    var rest = positions.indices.makeIterator()
    func nextCandidate() -> (DirtRoamPoint, CGPoint)? {
      while true {
        let preferred = stops.next()
        guard let index = preferred ?? rest.next() else { return nil }
        if preferred == nil && priority.contains(index) { continue }
        let pin = positions[index]
        let point = owner.dirtPoint(latitude: pin.coordinate.latitude, longitude: pin.coordinate.longitude)
        if viewport.contains(point) { return (pin, point) }
      }
    }
    var nearby = [(DirtRoamPoint, CGPoint)]()
    while next.count < 18 {
      while nearby.count < 12, let candidate = nextCandidate() { nearby.append(candidate) }
      guard !nearby.isEmpty else { break }
      let (pin, p) = nearby.removeFirst()
      guard !occupied.contains(where: { $0.contains(p) }) else { continue }
      let atCursor = cursor.insetBy(dx: -8, dy: -8).contains(p)
      if atCursor && !priority.contains(where: { positions[$0].id == pin.id }) { continue }
      var choice: CGRect?
      // Try both sides of the anchor, then a badge alone in tight spaces. The entire
      // touch area is checked, so no transparent part of a button blocks the next pin.
      let widths: [CGFloat] = next.count < 12 ? [pinWidth(pin), 44] : [44]
      search: for width in widths {
        let height: CGFloat = width > 44 && pin.trailSummary != nil ? 52 : 46
        let offset: CGFloat = width > 44 ? 15 : 22
        for x in [p.x - offset, p.x + offset - width] {
          // Keep the dot anchored to its location, extending its stem behind the arrow.
          let rows = atCursor ? [cursor.minY - height - 3, cursor.maxY + 3] : [p.y - height + 5, p.y - 5]
          for y in rows {
            let box = CGRect(x: x, y: y, width: width, height: height)
            let clearance = box.insetBy(dx: -2, dy: -2)
            guard viewport.contains(box), !cursor.intersects(clearance),
                  !occupied.contains(where: { $0.intersects(clearance) }) else { continue }
            if choice == nil { choice = box }
            if !nearby.contains(where: { clearance.contains($0.1) }) {
              choice = box
              break search
            }
          }
        }
      }
      guard let box = choice else { continue }
      let button = (old[pin.id] as? PinButton) ?? makePin(pin)
      button.place(in: box, at: p)
      next.append((pin, button))
      occupied.append(box)
    }
    for (id, button) in old where !next.contains(where: { $0.0.id == id }) { button.removeFromSuperview() }
    pins = next
  }

  private final class PinButton: UIButton {
    private let plate = UIView()
    private let name = UILabel()
    private let report = UILabel()
    private let badge = UIImageView()
    private let stem = UIView()
    private let dot = UIView()

    init(_ pin: DirtRoamPoint) {
      super.init(frame: .zero)
      styleName = TrailStyle.native
      layer.shadowColor = UIColor.black.cgColor
      layer.shadowOffset = CGSize(width: 0, height: 1)
      layer.shadowRadius = 2
      layer.shadowOpacity = 0.25
      plate.backgroundColor = UIColor { traits in
        traits.userInterfaceStyle == .dark ? UIColor(white: 0.045, alpha: 0.96) :
          UIColor(red: 1, green: 0.993, blue: 0.962, alpha: 0.98)
      }
      plate.layer.cornerRadius = 8
      plate.layer.cornerCurve = .continuous
      plate.layer.borderWidth = 0.5
      plate.layer.borderColor = UIColor.white.withAlphaComponent(0.35).cgColor
      for label in [name, report] {
        label.styleName = TrailStyle.native
        label.isAccessibilityElement = false
        plate.addSubview(label)
      }
      name.text = pin.name
      name.font = DirtRoamMap.pinTitleFont
      name.textColor = TrailStyle.pageInk
      report.text = pin.trailSummary
      report.font = DirtRoamMap.pinReportFont
      report.textColor = TrailStyle.pageInk.withAlphaComponent(0.85)
      report.lineBreakMode = .byTruncatingHead
      badge.image = pin.compactBadge
      stem.backgroundColor = .white
      dot.backgroundColor = pin.color
      dot.layer.cornerRadius = 5
      dot.layer.borderColor = UIColor.white.cgColor
      dot.layer.borderWidth = 2
      for item in [stem, plate, dot, badge] {
        item.isUserInteractionEnabled = false
        addSubview(item)
      }
      accessibilityLabel = pin.name == pin.kindName ? pin.name : pin.kindName + ", " + pin.name
      accessibilityValue = pin.mapReportDescription
      accessibilityHint = DRL("dirtroam_m_open_point")
    }

    required init?(coder: NSCoder) { fatalError() }

    override var isHighlighted: Bool {
      didSet { alpha = isHighlighted ? 0.7 : 1 }
    }

    func place(in box: CGRect, at point: CGPoint) {
      frame = box
      let x = point.x - box.minX
      let y = point.y - box.minY
      let center = y > bounds.midY ? bounds.height - 31 : 31
      dot.frame = CGRect(x: x - 5, y: y - 5, width: 10, height: 10)
      stem.frame = CGRect(x: x - 1, y: min(y, center), width: 2, height: abs(y - center))
      badge.frame = CGRect(x: x - 15, y: center - 15, width: 30, height: 30)
      plate.isHidden = bounds.width <= 44
      guard !plate.isHidden else { return }
      let onRight = x < bounds.midX
      let height: CGFloat = report.text == nil ? 24 : 38
      plate.frame = CGRect(x: onRight ? 15 : 0, y: center - height / 2, width: bounds.width - 15, height: height)
      let textX: CGFloat = onRight ? 20 : 9
      name.frame = CGRect(x: textX, y: report.text == nil ? 3 : 2, width: bounds.width - 44, height: 18)
      report.frame = CGRect(x: textX, y: 20, width: bounds.width - 44, height: 15)
    }
  }

  private func makePin(_ pin: DirtRoamPoint) -> PinButton {
    let b = PinButton(pin)
    b.addAction(UIAction { [weak self] _ in
      guard let owner = self?.owner, BookmarksManager.shared().hasBookmark(pin.id) else { return }
      DirtRoamMark.presentCard(from: owner, point: pin)
    }, for: .touchUpInside)
    insertSubview(b, aboveSubview: weatherLayer)
    return b
  }

  @objc private func weather(_ notification: Notification) {
    #if DEBUG
    // Keep the previous layer until the alternate source actually delivers usable data.
    if DirtRoamRadarOverlay.isActive && DirtRoamWeatherOverlay.isActive {
      if notification.name.rawValue == "DirtRoam.radar" { DirtRoamWeatherOverlay.clear() }
      else { DirtRoamRadarOverlay.clear() }
    }
    #endif
    setNeedsLayout()
  }

  @objc static func showRecordingCard() {
    BottomTabBarInteractor().open(.record)
  }

  @objc private func action(_ notification: Notification) {
    if let command = notification.object as? String { handle(command) }
  }

  private func open(_ screen: UIViewController) {
    guard let owner, let navigation = owner.navigationController, navigation.topViewController === owner,
          owner.presentedViewController == nil, owner.viewIfLoaded?.window != nil,
          navigation.transitionCoordinator == nil else { return }
    navigation.pushViewController(screen, animated: true)
  }

  private func handle(_ command: String) {
    guard let owner, !owner.controlsView.isHidden, window != nil, planner == nil else { return }
    if command != "advance" { pauseRoutePreview() }
    switch command {
    case "plan": startPlanner(owner)
    case "library": open(DirtRoamRoutes())
    case "record": DirtRoamRecorder.presentCard(from: owner)
    case "points": open(DirtRoamPoints())
    case "showFilteredPoints":
      guard !FrameworkHelper.isFrameworkDestroyed(), BookmarksManager.shared().areBookmarksLoaded() else { return }
      loadPins()
      let locations = positions.compactMap { point -> CLLocation? in
        guard CLLocationCoordinate2DIsValid(point.coordinate) else { return nil }
        return CLLocation(latitude: point.coordinate.latitude, longitude: point.coordinate.longitude)
      }
      guard !locations.isEmpty else { Toast.show(withText: DRL("dirtroam_m_no_visible")); return }
      if owner.controlsManager.hidden { owner.controlsManager.hidden = false }
      refresh()
      owner.fitDirtRoamPoints(locations)
    case "mark": DirtRoamMark.presentCard(from: owner)
    case "settings": open(DirtRoamSettings())
    case "layers": DirtRoamPanels.presentQuickLayers(from: owner, online: onlineMapActive)
    case "levels": DirtRoamMotion.presentCard(from: owner)
    case "altitude": DirtRoamPanels.presentAltitude(from: owner, stats: stats)
    case "map":
      if let track, !MWMRouter.isRoutingActive() { _ = MWMRouter.showTrackOverview(track.trackId) }
      else { handle("center") }
    case "center":
      LocationManager.enableLocationAlert()
      guard !LocationManager.isLocationProhibited() else { LocationManager.checkLocationStatus(); return }
      if !LocationManager.isStarted() { LocationManager.start() }
      if showsRouteSteps {
        collapsed = true
        refresh()
      }
      owner.recenterDirtRoam(northUp: Self.northUp)
    case "north":
      if canClosePreview { owner.pointNorth() }
      else { Self.toggleOrientation() }
    case "closePreview": dismissPreview()
    case "advance": togglePlayback()
    case "overview":
      guard showsRouteSteps, canClosePreview, let track else { return }
      stopPlayback()
      collapsed = true
      refresh()
      layoutIfNeeded()
      _ = MWMRouter.showTrackOverview(track.trackId)
    case "start", "detail":
      if recorder.isActive() { DirtRoamRecorder.presentCard(from: owner); return }
      guard let track, BookmarksManager.shared().hasTrack(track.trackId) else { onBookmarksChanged(); return }
      if command == "detail" { open(DirtRoamRoutes(track: track)); return }
      let choices = UIAlertController(title: track.trackName, message: DRL("dirtroam_m_choose_direction"), preferredStyle: .actionSheet)
      for (reverse, name) in [(false, DRL("dirtroam_r_from_start")), (true, DRL("dirtroam_m_reverse"))] {
        choices.addAction(UIAlertAction(title: name, style: .default) { [weak self] _ in
          guard let self else { return }
          if MWMRouter.navigateVehicleTrack(track.trackId, reverse: reverse) == .ok { self.refresh() }
          else { Toast.show(withText: DRL("dirtroam_m_prepare_failed")) }
        })
      }
      choices.addAction(UIAlertAction(title: DRL("dirtroam_r_cancel"), style: .cancel))
      choices.popoverPresentationController?.sourceView = routeButton
      owner.present(choices, animated: true)
    default: break
    }
  }
}

// MARK: - Selected route

private extension DirtRoamMap {
  func resetPreview() {
    stopPlayback()
    fitRestoredTrack = false
    collapsed = false
    steps = nil
    marker.configure(nil)
    previewMeters = 0
  }

  func rebuildSteps() {
    let initial = steps == nil
    stopPlayback()
    steps = track.flatMap { DirtRoamRouteSteps(trackID: $0.trackId) }
    marker.configure(steps)
    guard let steps else { return }
    if initial, let fix = CarPlayLocation.reliableFix(LocationManager.lastLocation()) {
      previewMeters = steps.progress(near: fix) ?? 0
    }
    previewMeters = min(steps.length, previewMeters)
  }

  func setDockHidden(_ hidden: Bool) {
    if hidden {
      guard suppressedDock == nil, let dock = owner?.controlsManager.tabBarController?.viewIfLoaded,
            !dock.isHidden else { return }
      suppressedDock = dock
      dock.isHidden = true
    } else {
      suppressedDock?.isHidden = false
      suppressedDock = nil
    }
  }

  func syncPreview() {
    guard let owner, !FrameworkHelper.isFrameworkDestroyed() else { return }
    let visible = window != nil && !isHidden && !owner.controlsView.isHidden &&
      !CarPlayService.shared.isCarplayActivated && canClosePreview
    let selected = visible ? track?.trackId : nil
    if paintedTrack != selected {
      paintedTrack = selected
      owner.setDirtRoamPreviewTrack(selected.map { NSNumber(value: $0) })
    }
    let present = visible && steps != nil && !collapsed
    setDockHidden(present)
    if showsRouteSteps != present {
      showsRouteSteps = present
      previewCaption.isHidden = !present
      stepDistance.isHidden = !present
      advance.isHidden = !present
      backToMap.isHidden = !present
      routeButton.isHidden = present
      title.adjustsFontSizeToFitWidth = present
      title.minimumScaleFactor = 0.77
      altitude.accessibilityLabel = present ? DRL("dirtroam_m_preview_altitude") : DRL("dirtroam_p_gps_altitude")
      overview.accessibilityHint = present ? DRL("dirtroam_m_open_route") : nil
      setNeedsLayout()
    }
    guard present else {
      stopPlayback()
      marker.isHidden = true
      return
    }
    if UIApplication.shared.applicationState != .active { stopPlayback() }
    updateStep()
    projectRoutePreview()
    if fitRestoredTrack, let track, owner.isMapFullyVisible(), owner.presentedViewController == nil,
       UIApplication.shared.applicationState == .active {
      fitRestoredTrack = false
      if marker.markerFrame.isNull { _ = MWMRouter.showTrackOverview(track.trackId) }
    }
  }

  func projectRoutePreview() {
    guard showsRouteSteps, let owner else { return }
    marker.project(on: owner, meters: previewMeters)
  }

  func updateStep() {
    guard let steps, showsRouteSteps else { return }
    let next = steps.next(after: previewMeters)
    let sample = steps.sample(at: previewMeters)
    let altitudeLabel = sample.altitude.map { AltitudeFormatter.altitudeString(fromMeters: $0) } ?? DRL("dirtroam_m_no_altitude")
    let climb = stats.flatMap { $0.hasElevationInfo ? "   ↗ " + $0.ascent : nil } ?? ""
    let label = altitudeLabel + climb
    if elevationText.text != label {
      elevationText.text = label
      altitude.accessibilityValue = label
      setNeedsLayout()
    }
    if let next {
      detail.text = next.pointID == nil ? DRL("dirtroam_r_destination") : DRL("dirtroam_m_next")
      title.text = next.name
      stepDistance.text = DistanceFormatter.distanceString(fromMeters: max(0, next.meters - previewMeters))
    } else {
      detail.text = DRL("dirtroam_m_preview_end")
      title.text = track?.trackName.isEmpty == false ? track?.trackName : DRL("dirtroam_m_route_end")
      stepDistance.text = DistanceFormatter.distanceString(fromMeters: steps.length)
    }
    overview.accessibilityLabel = [detail.text, title.text, stepDistance.text].compactMap { $0 }.joined(separator: ", ")
    let action = playback != nil ? DRL("dirtroam_m_pause") : (next == nil ? DRL("dirtroam_m_restart") : DRL("dirtroam_m_advance"))
    if advance.accessibilityLabel != action || advance.currentTitle == nil {
      let image = playback != nil ? DirtRoamMapIcons.pause :
        (next == nil ? UIImage(systemName: "arrow.counterclockwise") : DirtRoamMapIcons.play)
      advance.setImage(image, for: .normal)
      advance.setTitle("  " + action, for: .normal)
      advance.accessibilityLabel = action
      advance.accessibilityHint = playback != nil ? DRL("dirtroam_m_pause_hint") :
        (next == nil ? DRL("dirtroam_m_restart_hint") : DRL("dirtroam_m_advance_hint"))
    }
  }

  func stopPlayback() {
    playback?.invalidate()
    playback = nil
  }

  func togglePlayback() {
    guard let steps, let owner, showsRouteSteps, canClosePreview else { return }
    if playback != nil { pauseRoutePreview(); return }
    guard let next = steps.next(after: previewMeters) else {
      previewMeters = 0
      if let track { _ = MWMRouter.showTrackOverview(track.trackId) }
      updateStep()
      projectPins()
      return
    }

    // Advance only the preview cursor. Leave GPS, the recorder and real navigation untouched.
    let start = previewMeters
    let target = next.meters
    let path = steps.visiblePath(from: start, to: target)
    let strideLength = max(1, path.reduce(0) { $0 + $1.count } / 320)
    let frame = path.flatMap { line -> [CLLocation] in
      guard let end = line.last else { return [] }
      let samples = stride(from: 0, to: line.count - 1, by: strideLength).map { line[$0] } + [end]
      return samples.map { CLLocation(latitude: $0.latitude, longitude: $0.longitude) }
    }
    if !frame.isEmpty { owner.fitDirtRoamPoints(frame) }
    if UIAccessibility.isReduceMotionEnabled {
      previewMeters = target
      updateStep()
      projectPins()
      return
    }
    let duration = min(14, max(3, (target - start) / 650))
    let begin = CACurrentMediaTime()
    playback = Timer.scheduledTimer(withTimeInterval: 0.05, repeats: true) { [weak self] timer in
      guard let self, self.showsRouteSteps, !self.isHidden, self.window != nil,
            UIApplication.shared.applicationState == .active, self.owner?.presentedViewController == nil,
            self.canClosePreview else {
        timer.invalidate()
        self?.stopPlayback()
        self?.updateStep()
        return
      }
      let fraction = min(1, (CACurrentMediaTime() - begin) / duration)
      self.previewMeters = fraction >= 1 ? target : start + (target - start) * fraction
      if fraction >= 1 { self.stopPlayback() }
      self.updateStep()
      self.projectPins()
    }
    updateStep()
  }
}
