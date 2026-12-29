import CoreLocation
import UIKit

/// The map supplies a one-time snapshot. The original coordinates stay on the device.
private struct WeatherArea {
  struct Sample {
    let latitude: String
    let longitude: String
    let anchor: CLLocationCoordinate2D
  }
  let samples: [Sample]

  init?(_ locations: [CLLocationCoordinate2D]) {
    guard (1 ... 9).contains(locations.count) else { return nil }
    let locale = Locale(identifier: "en_US_POSIX")
    var unique = Set<String>()
    var sites = [Sample]()
    // Preserve the center when multiple cells round to the same query at high zoom.
    let middle = locations.count / 2
    let order = [middle] + locations.indices.filter { $0 != middle }
    for index in order {
      let location = locations[index]
      guard CLLocationCoordinate2DIsValid(location) else { continue }
      let lat = String(format: "%.2f", locale: locale, location.latitude)
      let lon = String(format: "%.2f", locale: locale, location.longitude)
      if unique.insert(lat + "," + lon).inserted {
        sites.append(Sample(latitude: lat, longitude: lon, anchor: location))
      }
    }
    guard !sites.isEmpty else { return nil }
    samples = sites
  }

  var text: String {
    let sites = samples.map { $0.latitude + ", " + $0.longitude }
    return sites.joined(separator: "\n")
  }

  var url: URL? {
    // The free API is for noncommercial use only. See https://open-meteo.com/en/terms.
    var components = URLComponents(string: "https://api.open-meteo.com/v1/forecast")
    components?.queryItems = [
      URLQueryItem(name: "latitude", value: samples.map(\.latitude).joined(separator: ",")),
      URLQueryItem(name: "longitude", value: samples.map(\.longitude).joined(separator: ",")),
      URLQueryItem(name: "current", value: "wind_speed_10m,wind_direction_10m,wind_gusts_10m,precipitation,visibility"),
      URLQueryItem(name: "wind_speed_unit", value: "kmh"),
      URLQueryItem(name: "precipitation_unit", value: "mm"),
      URLQueryItem(name: "timeformat", value: "unixtime")
    ]
    return components?.url
  }
}

enum WeatherMode: Int, CaseIterable {
  case rain, wind, gusts, visibility
  var title: String { ["Precipitación", "Viento", "Ráfagas", "Visibilidad"][rawValue] }
  var unit: String { self == .rain ? "mm" : self == .visibility ? "km" : "km/h" }
  var precision: Int { self == .visibility || self == .rain ? 1 : 0 }
}

private struct WeatherReading: Decodable {
  let time: TimeInterval
  let interval: Int
  let wind: Double?
  let direction: Double?
  let gusts: Double?
  let precipitation: Double?
  let visibility: Double?

  enum CodingKeys: String, CodingKey {
    case time, interval, precipitation, visibility
    case wind = "wind_speed_10m"
    case direction = "wind_direction_10m"
    case gusts = "wind_gusts_10m"
  }

  struct Response: Decodable {
    let location_id: Int?
    let current: WeatherReading
  }

  func value(_ mode: WeatherMode) -> Double? {
    let number: Double?
    switch mode {
    case .rain: number = precipitation
    case .wind: number = wind
    case .gusts: number = gusts
    case .visibility: number = visibility.map { $0 / 1000 }
    }
    guard let number, number >= 0, number.isFinite else { return nil }
    return number
  }

  var rain: Double? {
    guard let precipitation, precipitation >= 0, precipitation.isFinite else { return nil }
    return precipitation
  }

  var valid: Bool {
    WeatherMode.allCases.contains { value($0) != nil }
  }

  // Meteorological angles indicate where wind comes from. Project a short step
  // downwind to keep arrow orientation correct when the map rotates or tilts.
  func downstream(from anchor: CLLocationCoordinate2D) -> CLLocationCoordinate2D? {
    guard let direction, (0 ... 360).contains(direction), let wind, wind > 0 else { return nil }
    let bearing = direction * .pi / 180
    let latitude = anchor.latitude - 0.001 * cos(bearing)
    let longitude = anchor.longitude - 0.001 * sin(bearing) / max(0.01, cos(anchor.latitude * .pi / 180))
    let tip = CLLocationCoordinate2D(latitude: latitude, longitude: longitude)
    return CLLocationCoordinate2DIsValid(tip) ? tip : nil
  }
}

private struct WeatherField {
  struct Site {
    let anchor: CLLocationCoordinate2D
    let reading: WeatherReading
  }

  let sites: [Site]
  let date: Date
  let minutes: Int
  let requested: Int
  var expiry: Date { date.addingTimeInterval(15 * 60) }
  let timeText: String
  func isFresh(at now: Date) -> Bool { date <= now && now < expiry }

  init?(data: Data, area: WeatherArea, now: Date = Date()) {
    typealias Report = WeatherReading.Response
    let decoder = JSONDecoder()
    let reports: [Report]
    if let list = try? decoder.decode([Report].self, from: data) {
      reports = list
    } else if let single = try? decoder.decode(Report.self, from: data) {
      reports = [single]
    } else { return nil }
    guard reports.count == area.samples.count, let first = reports.first?.current,
          first.interval > 0, first.interval <= 3600, first.interval % 60 == 0 else { return nil }
    var readings = [Site]()
    var seen = Set<Int>()
    for (offset, report) in reports.enumerated() {
      let index = report.location_id ?? offset
      guard area.samples.indices.contains(index), seen.insert(index).inserted else { return nil }
      let reading = report.current
      guard reading.time == first.time, reading.interval == first.interval else { return nil }
      if reading.valid { readings.append(Site(anchor: area.samples[index].anchor, reading: reading)) }
    }
    guard !readings.isEmpty else { return nil }
    sites = readings
    requested = area.samples.count
    date = Date(timeIntervalSince1970: first.time)
    timeText = DateFormatter.localizedString(from: date, dateStyle: .none, timeStyle: .short)
    minutes = first.interval / 60
    guard isFresh(at: now) else { return nil }
  }

  func range(_ values: [Double], digits: Int, unit: String) -> String {
    guard let low = values.min(), let high = values.max() else { return "Sin datos" }
    func formatted(_ amount: Double) -> String {
      if unit == "mm" && amount > 0 && amount < 0.1 { return "<0.1" }
      return String(format: "%.*f", digits, amount)
    }
    let a = formatted(low)
    let b = formatted(high)
    return (a == b ? a : a + "–" + b) + " " + unit
  }
}

private final class WeatherRedirectPolicy: NSObject, URLSessionTaskDelegate {
  func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                  newRequest request: URLRequest, completionHandler: @escaping (URLRequest?) -> Void) {
    completionHandler(nil)
  }
}

/// Only the last consented lookup lives in memory. Neither a map refresh nor expiration performs a request.
@MainActor
private final class WeatherDisplay: NSObject {
  static let shared = WeatherDisplay()
  static let changed = Notification.Name("DirtRoam.weather")
  private(set) var last: WeatherField?
  private(set) var mode = WeatherMode.rain
  private(set) var additionalRain = false
  private var expiryTimer: Timer?

  private override init() {
    super.init()
    NotificationCenter.default.addObserver(self, selector: #selector(checkExpiry),
                                           name: UIApplication.didBecomeActiveNotification, object: nil)
    NotificationCenter.default.addObserver(self, selector: #selector(checkExpiry),
                                           name: UIApplication.significantTimeChangeNotification, object: nil)
  }

  func display(_ reading: WeatherField) {
    last = reading
    expiryTimer?.invalidate()
    let timer = Timer(fireAt: reading.expiry, interval: 0, target: self, selector: #selector(checkExpiry),
                      userInfo: nil, repeats: false)
    expiryTimer = timer
    RunLoop.main.add(timer, forMode: .common)
    select(mode)
  }

  func select(_ mode: WeatherMode, additionalRain: Bool? = nil) {
    self.mode = mode
    if let additionalRain { self.additionalRain = additionalRain }
    guard let last else { return }
    NotificationCenter.default.post(name: Self.changed, object: mode.title + " · " + last.timeText)
  }

  @objc func checkExpiry() {
    if let last, !last.isFresh(at: Date()) { clear() }
  }

  func clear() {
    expiryTimer?.invalidate()
    expiryTimer = nil
    last = nil
    NotificationCenter.default.post(name: Self.changed, object: "")
  }
}

/// Read-only map layer. Moving or rotating the map never initiates a network request.
final class DirtRoamWeatherOverlay: UIView {
  static var isActive: Bool { WeatherDisplay.shared.last?.isFresh(at: Date()) == true }
  static func clear() { WeatherDisplay.shared.clear() }

  static var didChange: Notification.Name { WeatherDisplay.changed }

  static func shows(_ mode: WeatherMode) -> Bool {
    let display = WeatherDisplay.shared
    return isActive && (display.mode == mode || (mode == .rain && display.additionalRain))
  }

  /// Only reuse a current lookup. The weather page still asks before sending the map area.
  static func toggleIfAvailable(_ mode: WeatherMode) -> Bool {
    let display = WeatherDisplay.shared
    guard isActive else { return false }
    if mode == .rain, display.mode != .rain {
      display.select(display.mode, additionalRain: !display.additionalRain)
    } else if shows(mode) {
      if mode != .rain, display.additionalRain {
        display.select(.rain, additionalRain: false)
      } else {
        display.clear()
      }
    } else {
      display.select(mode, additionalRain: shows(.rain))
    }
    return true
  }

  var project: ((CLLocationCoordinate2D) -> CGPoint?)? { didSet { reproject() } }
  var legendFrame: CGRect = .zero {
    didSet {
      guard legendFrame != oldValue else { return }
      legend.frame = legendFrame
      reproject()
    }
  }

  private struct Marker: Equatable {
    let center: CGPoint
    let labelCenter: CGPoint
    let bearing: CGFloat?
    let number: String
    let rain: Double?
  }

  private let legend = UILabel()
  private var markers = [Marker]()
  private var mode = WeatherMode.rain
  private var combined = false

  override init(frame: CGRect) {
    super.init(frame: frame)
    styleName = TrailStyle.native
    isOpaque = false
    backgroundColor = .clear
    isUserInteractionEnabled = false
    clipsToBounds = true
    contentMode = .redraw
    legend.styleName = TrailStyle.native
    legend.backgroundColor = UIColor(white: 0.07, alpha: 0.90)
    legend.textColor = .white
    legend.textAlignment = .center
    legend.font = .systemFont(ofSize: 12, weight: .semibold)
    legend.numberOfLines = 2
    legend.adjustsFontSizeToFitWidth = true
    legend.minimumScaleFactor = 0.8
    legend.layer.cornerRadius = 11
    legend.clipsToBounds = true
    addSubview(legend)
    NotificationCenter.default.addObserver(self, selector: #selector(reproject), name: WeatherDisplay.changed, object: nil)
    reproject()
  }

  required init?(coder: NSCoder) { fatalError() }

  override func layoutSubviews() {
    super.layoutSubviews()
    reproject()
  }

  @objc func reproject() {
    guard let field = WeatherDisplay.shared.last, field.isFresh(at: Date()), let project else {
      if !isHidden { isHidden = true }
      if !markers.isEmpty {
        markers.removeAll()
        setNeedsDisplay()
      }
      return
    }
    if isHidden { isHidden = false }
    let nextMode = WeatherDisplay.shared.mode
    let plusRain = nextMode != .rain && WeatherDisplay.shared.additionalRain
    var next = [Marker]()
    // Keep the vehicle and its halo clear even when a sample lands on the map center.
    let protected = CGRect(x: bounds.midX - 35, y: bounds.midY - 35, width: 70, height: 70)
    var occupied = [legendFrame, protected]
    for site in field.sites {
      let reading = site.reading
      guard let p = project(site.anchor), p.x.isFinite, p.y.isFinite else { continue }
      let center = CGPoint(x: p.x.rounded(), y: p.y.rounded())
      guard bounds.contains(center) else { continue }
      let rect = CGRect(x: center.x - 34, y: center.y - 26, width: 68, height: 52)
      var candidates = [rect]
      if rect.intersects(protected) {
        candidates = [rect.offsetBy(dx: 0, dy: protected.minY - rect.maxY - 4),
                      rect.offsetBy(dx: 0, dy: protected.maxY - rect.minY + 4),
                      rect.offsetBy(dx: protected.maxX - rect.minX + 4, dy: 0),
                      rect.offsetBy(dx: protected.minX - rect.maxX - 4, dy: 0)]
      }
      guard let frame = candidates.first(where: { box in
        bounds.contains(box) && !occupied.contains(where: { $0.intersects(box) })
      }) else { continue }
      var bearing: CGFloat?
      if nextMode == .wind, let tip = reading.downstream(from: site.anchor), let end = project(tip),
         end.x.isFinite, end.y.isFinite, end != CGPoint(x: -1000, y: -1000), hypot(end.x - p.x, end.y - p.y) > 0.0001 {
        bearing = atan2(end.y - p.y, end.x - p.x)
      }
      let number = reading.value(nextMode).map { amount in
        if nextMode == .rain && amount > 0 && amount < 0.1 { return "<0.1" }
        return String(format: "%.*f", nextMode.precision, amount)
      } ?? "—"
      next.append(Marker(center: center, labelCenter: CGPoint(x: frame.midX, y: frame.midY), bearing: bearing,
                         number: number, rain: nextMode == .rain || plusRain ? reading.rain : nil))
      occupied.append(frame)
    }
    var key = nextMode.title + " · " + nextMode.unit
    if nextMode == .rain { key += " / \(field.minutes) min" }
    if plusRain { key += "   +   mm / \(field.minutes) min" }
    if next.isEmpty { key = "Fuera de la zona consultada" }
    let text = key + "\nOpen-Meteo · " + field.timeText + " · Modelo"
    if legend.text != text { legend.text = text }
    guard markers != next || nextMode != mode || combined != plusRain else { return }
    combined = plusRain
    markers = next
    mode = nextMode
    setNeedsDisplay()
  }

  override func draw(_ rect: CGRect) {
    guard let context = UIGraphicsGetCurrentContext() else { return }
    context.clear(rect)
    let blue = UIColor(red: 0.05, green: 0.54, blue: 1, alpha: 1)
    for marker in markers {
      guard let rain = marker.rain, rain > 0 else { continue }
      // Localized tint around a sample. Never infer a front or interpolate through missing data.
      let intensity = CGFloat(min(1, rain / 3))
      let radius = 40 + 23 * intensity
      let circle = CGRect(x: marker.center.x - radius, y: marker.center.y - radius, width: 2 * radius, height: 2 * radius)
      blue.withAlphaComponent(0.18 + 0.28 * intensity).setFill()
      context.fillEllipse(in: circle)
      blue.withAlphaComponent(0.60).setStroke()
      context.setLineWidth(1)
      context.strokeEllipse(in: circle)
    }
    for marker in markers {
      context.saveGState()
      context.translateBy(x: marker.labelCenter.x, y: marker.labelCenter.y)
      let height: CGFloat = combined ? 44 : 30
      let box = UIBezierPath(roundedRect: CGRect(x: -31, y: -height / 2, width: 62, height: height), cornerRadius: 11)
      UIColor(white: 0.07, alpha: 0.92).setFill()
      box.fill()
      UIColor.white.withAlphaComponent(0.65).setStroke()
      box.stroke()
      if let bearing = marker.bearing {
        context.saveGState()
        context.translateBy(x: -18, y: combined ? -8 : 0)
        context.rotate(by: bearing)
        context.setStrokeColor(UIColor.white.cgColor)
        context.setLineCap(.round)
        context.setLineJoin(.round)
        context.setLineWidth(2.4)
        context.addLines(between: [CGPoint(x: -7, y: 0), CGPoint(x: 7, y: 0)])
        context.addLines(between: [CGPoint(x: 1, y: -6), CGPoint(x: 7, y: 0), CGPoint(x: 1, y: 6)])
        context.strokePath()
        context.restoreGState()
      }
      func drawText(_ string: String, x: CGFloat, y: CGFloat, size: CGFloat, color: UIColor) {
        let attributes: [NSAttributedString.Key: Any] = [
          .font: UIFont.monospacedDigitSystemFont(ofSize: size, weight: .bold), .foregroundColor: color
        ]
        let width = (string as NSString).size(withAttributes: attributes).width
        (string as NSString).draw(at: CGPoint(x: x - width / 2, y: y), withAttributes: attributes)
      }
      let water = UIColor(red: 0.51, green: 0.85, blue: 1, alpha: 1)
      drawText(marker.number, x: marker.bearing == nil ? 0 : 9, y: combined ? -18 : -10, size: 16,
               color: mode == .rain ? water : .white)
      if combined {
        let amount = marker.rain.map { $0 > 0 && $0 < 0.1 ? "<0.1" : String(format: "%.1f", $0) } ?? "—"
        drawText(amount + " mm", x: 0, y: 2, size: 12, color: water)
      }
      context.restoreGState()
    }
  }
}

final class DirtRoamWeather: DirtRoamPage {
  private let status = UILabel()
  private let result = UIStackView()
  private let requestButton = UIButton(type: .system)
  private let removeButton = UIButton(type: .system)
  private let spinner = UIActivityIndicatorView(style: .medium)
  private var request: URLSessionDataTask?
  private var requestID: UUID?

  private let area: WeatherArea?
  private var layerButtons = [UIButton]()
  private let rainRow = UIStackView()
  private let rainToggle = UISwitch()

  private let initialLayer: WeatherMode?

  init(samples: [CLLocationCoordinate2D] = [], initialLayer: WeatherMode? = nil) {
    area = WeatherArea(samples)
    self.initialLayer = initialLayer
    super.init(nibName: nil, bundle: nil)
  }

  required init?(coder: NSCoder) { fatalError() }
  deinit { request?.cancel() }

  override func viewDidLoad() {
    super.viewDidLoad()
    title = "Clima en el mapa"
    view.styleName = TrailStyle.native
    view.backgroundColor = TrailStyle.bg
    let scroll = UIScrollView()
    scroll.styleName = TrailStyle.native
    scroll.translatesAutoresizingMaskIntoConstraints = false
    view.addSubview(scroll)
    let stack = UIStackView()
    stack.translatesAutoresizingMaskIntoConstraints = false
    stack.axis = .vertical
    stack.spacing = 16
    scroll.addSubview(stack)
    let safe = view.safeAreaLayoutGuide
    let content = scroll.contentLayoutGuide
    NSLayoutConstraint.activate([
      scroll.leadingAnchor.constraint(equalTo: safe.leadingAnchor),
      scroll.trailingAnchor.constraint(equalTo: safe.trailingAnchor),
      scroll.topAnchor.constraint(equalTo: safe.topAnchor),
      scroll.bottomAnchor.constraint(equalTo: safe.bottomAnchor),
      content.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor),
      stack.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),
      stack.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),
      stack.topAnchor.constraint(equalTo: content.topAnchor, constant: 16),
      stack.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -20)
    ])

    result.axis = .vertical
    result.spacing = 10
    result.isLayoutMarginsRelativeArrangement = true
    result.directionalLayoutMargins = NSDirectionalEdgeInsets(top: 20, leading: 20, bottom: 20, trailing: 20)
    result.backgroundColor = TrailStyle.pine
    result.layer.cornerRadius = 20
    result.layer.cornerCurve = .continuous
    let layers = UIStackView()
    layers.axis = .vertical
    layers.spacing = 8
    for mode in WeatherMode.allCases {
      if mode.rawValue.isMultiple(of: 2) {
        let row = UIStackView()
        row.distribution = .fillEqually
        row.spacing = 8
        layers.addArrangedSubview(row)
      }
      var config = UIButton.Configuration.filled()
      config.title = mode.title
      config.titleLineBreakMode = .byWordWrapping
      config.titleAlignment = .center
      config.contentInsets = .init(top: 10, leading: 5, bottom: 10, trailing: 5)
      config.cornerStyle = .medium
      let button = UIButton(configuration: config)
      button.heightAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
      button.addAction(UIAction { [weak self] _ in
        WeatherDisplay.shared.select(mode)
        self?.update()
      }, for: .touchUpInside)
      layerButtons.append(button)
      (layers.arrangedSubviews.last as? UIStackView)?.addArrangedSubview(button)
    }
    stack.addArrangedSubview(layers)
    let rainHint = label("Añadir precipitación", .subheadline, TrailStyle.ink)
    rainToggle.accessibilityLabel = rainHint.text
    rainToggle.onTintColor = TrailStyle.orange
    rainToggle.addTarget(self, action: #selector(toggleRain), for: .valueChanged)
    rainRow.addArrangedSubview(rainHint)
    rainRow.addArrangedSubview(rainToggle)
    rainRow.spacing = 8
    rainRow.alignment = .center
    stack.addArrangedSubview(rainRow)
    stack.addArrangedSubview(result)

    status.numberOfLines = 0
    status.font = .preferredFont(forTextStyle: .body)
    status.adjustsFontForContentSizeCategory = true
    status.textColor = TrailStyle.ink
    stack.addArrangedSubview(status)
    stack.addArrangedSubview(spinner)
    var config = UIButton.Configuration.filled()
    config.title = "Consultar esta zona"
    config.image = UIImage(systemName: "cloud.sun.rain.fill")
    config.imagePadding = 8
    config.cornerStyle = .large
    config.baseBackgroundColor = TrailStyle.orange
    config.baseForegroundColor = TrailStyle.pine
    config.titleLineBreakMode = .byWordWrapping
    requestButton.configuration = config
    requestButton.heightAnchor.constraint(greaterThanOrEqualToConstant: 50).isActive = true
    requestButton.addTarget(self, action: #selector(confirmRequest), for: .touchUpInside)
    stack.addArrangedSubview(requestButton)
    removeButton.setTitle("Quitar del mapa", for: .normal)
    removeButton.tintColor = TrailStyle.ink
    let removeHeight = removeButton.heightAnchor.constraint(greaterThanOrEqualToConstant: 44)
    removeHeight.priority = .defaultHigh
    removeHeight.isActive = true
    removeButton.addTarget(self, action: #selector(remove), for: .touchUpInside)
    stack.addArrangedSubview(removeButton)

    let details = "Las flechas indican hacia dónde sopla el viento. El azul muestra la precipitación acumulada en cada zona. " +
      "Son estimaciones del modelo. Se borran 15 minutos después de su hora de referencia. Mover el mapa no realiza consultas."
    stack.addArrangedSubview(label(details, .footnote, .secondaryLabel))
    let source = UIButton(type: .system)
    source.setTitle("Datos de Open-Meteo · CC BY 4.0 ↗", for: .normal)
    source.tintColor = TrailStyle.accent
    source.titleLabel?.numberOfLines = 0
    source.contentHorizontalAlignment = .leading
    source.heightAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
    source.addAction(UIAction { _ in
      if let url = URL(string: "https://open-meteo.com/") { UIApplication.shared.open(url) }
    }, for: .touchUpInside)
    stack.addArrangedSubview(source)
    stack.addArrangedSubview(label("DirtRoam agrupa y representa los datos de Open-Meteo. Servicio gratuito para uso no comercial.", .footnote, .secondaryLabel))
    let license = UIButton(type: .system)
    license.setTitle("Ver licencia CC BY 4.0 ↗", for: .normal)
    license.tintColor = TrailStyle.accent
    license.contentHorizontalAlignment = .leading
    license.heightAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
    license.addAction(UIAction { _ in
      if let url = URL(string: "https://creativecommons.org/licenses/by/4.0/") { UIApplication.shared.open(url) }
    }, for: .touchUpInside)
    stack.addArrangedSubview(license)
    WeatherDisplay.shared.checkExpiry()
    // Choosing a shortcut only changes the display. Requests still require explicit consent.
    if let initialLayer { WeatherDisplay.shared.select(initialLayer) }
    NotificationCenter.default.addObserver(self, selector: #selector(update), name: WeatherDisplay.changed, object: nil)
    update()
  }

  private func label(_ text: String, _ style: UIFont.TextStyle, _ color: UIColor = TrailStyle.paper) -> UILabel {
    let label = UILabel()
    label.styleName = TrailStyle.native
    label.text = text
    label.numberOfLines = 0
    label.font = .preferredFont(forTextStyle: style)
    label.adjustsFontForContentSizeCategory = true
    label.textColor = color
    return label
  }

  @objc private func toggleRain() {
    let display = WeatherDisplay.shared
    display.select(display.mode, additionalRain: rainToggle.isOn)
    update()
  }

  @objc private func update() {
    result.arrangedSubviews.forEach { $0.removeFromSuperview() }
    let display = WeatherDisplay.shared
    removeButton.isHidden = display.last == nil
    requestButton.isEnabled = request == nil && area != nil
    let mode = display.mode
    for (index, button) in layerButtons.enumerated() {
      let active = index == mode.rawValue
      button.configuration?.baseBackgroundColor = active ? TrailStyle.orange : TrailStyle.surface
      button.configuration?.baseForegroundColor = active ? TrailStyle.pine : TrailStyle.ink
      button.accessibilityTraits = active ? [.button, .selected] : .button
    }
    rainRow.isHidden = mode == .rain
    rainToggle.isOn = display.additionalRain
    if area == nil { status.text = "No se pudo ubicar el área visible. Regresa al mapa y ajusta el zoom." }
    guard let field = display.last else {
      result.addArrangedSubview(label(mode.title, .title2))
      result.addArrangedSubview(label("Consulta hasta nueve zonas del mapa visible. Necesitas internet y tu autorización en cada consulta.", .body))
      return
    }
    let values = field.sites.compactMap { $0.reading.value(mode) }
    let summary = field.range(values, digits: mode.precision, unit: mode.unit)
    let rain = field.range(field.sites.compactMap { $0.reading.rain }, digits: 1, unit: "mm")
    let expiry = DateFormatter.localizedString(from: field.expiry, dateStyle: .none, timeStyle: .short)
    result.addArrangedSubview(label("\(mode.title) · Última consulta", .subheadline))
    result.addArrangedSubview(label(summary, .title1, TrailStyle.orange))
    if mode == .rain {
      result.addArrangedSubview(label("Acumulada en \(field.minutes) min", .subheadline))
    } else if display.additionalRain {
      result.addArrangedSubview(label("Precipitación en \(field.minutes) min · \(rain)", .headline))
    }
    result.addArrangedSubview(label("\(field.sites.count) de \(field.requested) zonas · \(field.timeText) a \(expiry)", .footnote))
    let map = UIButton(type: .system)
    map.setTitle("Ver en el mapa", for: .normal)
    map.tintColor = TrailStyle.orange
    map.heightAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
    map.addTarget(self, action: #selector(close), for: .touchUpInside)
    result.addArrangedSubview(map)
  }

  @objc private func confirmRequest() {
    guard request == nil, let area else { return }
    let message = "DirtRoam compartirá una vez estas coordenadas del mapa redondeadas a dos decimales con Open-Meteo. " +
      "El servicio recibirá tu dirección IP. No se envían rutas ni puntos guardados.\n\n" + area.text
    let prompt = UIAlertController(title: "¿Consultar esta zona?", message: message, preferredStyle: .alert)
    prompt.addAction(UIAlertAction(title: "Cancelar", style: .cancel))
    prompt.addAction(UIAlertAction(title: "Compartir una vez", style: .default) { [weak self] _ in
      self?.fetch(area)
    })
    present(prompt, animated: true)
  }

  private func fetch(_ area: WeatherArea) {
    guard request == nil, let url = area.url else { return }
    status.text = "Consultando el modelo de Open-Meteo…"
    requestButton.isEnabled = false
    spinner.startAnimating()
    let config = URLSessionConfiguration.ephemeral
    config.httpShouldSetCookies = false
    config.urlCache = nil
    config.timeoutIntervalForResource = 15
    let session = URLSession(configuration: config, delegate: WeatherRedirectPolicy(), delegateQueue: nil)
    let id = UUID()
    requestID = id
    let task = session.dataTask(with: url) { [weak self] data, response, error in
      DispatchQueue.main.async { [weak self] in
        guard let self, self.requestID == id else { return }
        requestID = nil
        request = nil
        requestButton.isEnabled = true
        spinner.stopAnimating()
        if (response as? HTTPURLResponse)?.statusCode == 429 {
          status.text = "Open-Meteo alcanzó su límite de consultas. Inténtalo más tarde."
          return
        }
        guard error == nil, let http = response as? HTTPURLResponse, http.statusCode == 200, let data else {
          status.text = "No se pudo consultar el clima. Revisa tu conexión e inténtalo de nuevo."
          return
        }
        guard let field = WeatherField(data: data, area: area) else {
          status.text = "Open-Meteo no devolvió datos vigentes y compatibles para esta zona."
          return
        }
        status.text = nil
        WeatherDisplay.shared.display(field)
      }
    }
    request = task
    task.resume()
    session.finishTasksAndInvalidate()
  }

  @objc private func remove() {
    requestID = nil
    request?.cancel()
    request = nil
    spinner.stopAnimating()
    requestButton.isEnabled = true
    status.text = nil
    WeatherDisplay.shared.clear()
  }

  @objc private func close() {
    requestID = nil
    request?.cancel()
    request = nil
    returnToDirtRoamMap()
  }
}
