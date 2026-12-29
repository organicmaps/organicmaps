import CoreLocation
import UIKit

#if DEBUG
// RainViewer public API. Personal, non-commercial previews only.
// https://www.rainviewer.com/api/weather-maps-api.html
private struct RadarTile: Hashable {
  let z: Int
  let x: Int
  let y: Int

  var path: String { "256/\(z)/\(x)/\(y)" }

  static func visible(_ samples: [CLLocationCoordinate2D]) -> [RadarTile] {
    guard samples.count == 9, samples.allSatisfy({ CLLocationCoordinate2DIsValid($0) && abs($0.latitude) < 85.051129 })
    else { return [] }
    // Query only cells containing a visible sample, never the corners of a rotated bounding box.
    for zoom in stride(from: 7, through: 0, by: -1) {
      let n = 1 << zoom
      let tiles = samples.map { coordinate -> RadarTile in
        let x = (coordinate.longitude + 180) / 360
        let y = (1 - asinh(tan(coordinate.latitude * .pi / 180)) / .pi) / 2
        return RadarTile(z: zoom, x: min(n - 1, Int(x * Double(n))), y: min(n - 1, max(0, Int(y * Double(n)))))
      }
      let unique = Set(tiles)
      if unique.count <= 4 { return unique.sorted { $0.path < $1.path } }
    }
    return []
  }

  func corner(_ dx: Int, _ dy: Int) -> CLLocationCoordinate2D {
    let n = Double(1 << z)
    return CLLocationCoordinate2D(latitude: atan(sinh(.pi * (1 - 2 * Double(y + dy) / n))) * 180 / .pi,
                                  longitude: Double(x + dx) / n * 360 - 180)
  }

  func transform(_ project: (CLLocationCoordinate2D) -> CGPoint?) -> CGAffineTransform? {
    guard let a = project(corner(0, 0)), let b = project(corner(1, 0)),
          let c = project(corner(0, 1)), let d = project(corner(1, 1)),
          [a, b, c, d].allSatisfy({ $0.x.isFinite && $0.y.isFinite && $0 != CGPoint(x: -1000, y: -1000) })
    else { return nil }
    // North-up PNG -> screen-space basis. Reject perspective or a wrapped edge instead of distorting the image.
    let t = CGAffineTransform(a: b.x - a.x, b: b.y - a.y, c: c.x - a.x, d: c.y - a.y, tx: a.x, ty: a.y)
    let far = CGPoint(x: 1, y: 1).applying(t)
    guard hypot(far.x - d.x, far.y - d.y) < 0.75, t.a * t.d - t.b * t.c > 0,
          hypot(t.a - t.d, t.b + t.c) < 0.75 else { return nil }
    return t
  }
}

private struct RadarFeed: Decodable {
  struct Frame: Decodable {
    let time: Int
    let path: String
    var date: Date { Date(timeIntervalSince1970: Double(time)) }
  }
  struct Radar: Decodable { let past: [Frame] }
  let host: String
  let radar: Radar

  func recent(at now: Date) -> Frame? {
    guard host == "https://tilecache.rainviewer.com" else { return nil }
    return radar.past.filter {
      (0 ..< 1800).contains(now.timeIntervalSince($0.date)) &&
        $0.path.range(of: #"^/v2/radar/[A-Za-z0-9_-]+$"#, options: .regularExpression) != nil
    }.max { $0.time < $1.time }
  }
}

private final class RadarRedirectPolicy: NSObject, URLSessionTaskDelegate {
  func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                  newRequest request: URLRequest, completionHandler: @escaping (URLRequest?) -> Void) {
    completionHandler(nil)
  }
}

private struct RadarSnapshot {
  let date: Date
  let images: [RadarTile: UIImage]
  var hour: String { DateFormatter.localizedString(from: date, dateStyle: .none, timeStyle: .short) }
  var fresh: Bool { (0 ..< 1800).contains(Date().timeIntervalSince(date)) }
}

final class DirtRoamRadarOverlay: UIView {
  private static let changed = Notification.Name("DirtRoam.radar")
  private static var snapshot: RadarSnapshot?
  private static var timer: Timer?
  static var isActive: Bool { snapshot?.fresh == true }

  fileprivate static func display(_ value: RadarSnapshot) {
    timer?.invalidate()
    snapshot = value
    let expiry = Timer(timeInterval: max(0, value.date.addingTimeInterval(1800).timeIntervalSinceNow),
                       repeats: false) { _ in
      Task { @MainActor in
        if !isActive { clear() }
      }
    }
    timer = expiry
    RunLoop.main.add(expiry, forMode: .common)
    NotificationCenter.default.post(name: changed, object: nil)
  }

  static func clear() {
    timer?.invalidate()
    timer = nil
    guard snapshot != nil else { return }
    snapshot = nil
    NotificationCenter.default.post(name: changed, object: nil)
  }

  var project: ((CLLocationCoordinate2D) -> CGPoint?)? { didSet { reproject() } }
  var legendFrame: CGRect = .zero { didSet { legend.frame = legendFrame } }
  private let legend = UILabel()
  private var projected: [(UIImage, CGAffineTransform)] = []

  override init(frame: CGRect) {
    super.init(frame: frame)
    styleName = TrailStyle.native
    isUserInteractionEnabled = false
    backgroundColor = .clear
    isOpaque = false
    clipsToBounds = true
    legend.styleName = TrailStyle.native
    legend.backgroundColor = UIColor(white: 0.07, alpha: 0.92)
    legend.textColor = .white
    legend.textAlignment = .center
    legend.numberOfLines = 2
    legend.font = .systemFont(ofSize: 12, weight: .semibold)
    legend.adjustsFontSizeToFitWidth = true
    legend.minimumScaleFactor = 0.75
    legend.layer.cornerRadius = 11
    legend.clipsToBounds = true
    addSubview(legend)
    for name in [Self.changed, UIApplication.didBecomeActiveNotification, UIApplication.significantTimeChangeNotification] {
      NotificationCenter.default.addObserver(self, selector: #selector(reproject), name: name, object: nil)
    }
    reproject()
  }

  required init?(coder: NSCoder) { fatalError() }

  override func layoutSubviews() {
    super.layoutSubviews()
    reproject()
  }

  @objc func reproject() {
    projected.removeAll(keepingCapacity: true)
    guard let field = Self.snapshot, field.fresh, let project else {
      isHidden = true
      if Self.snapshot?.fresh == false { Self.clear() }
      return
    }
    isHidden = false
    var paused = FrameworkHelper.isExploration3D()
    if !paused {
      for (tile, image) in field.images {
        guard let transform = tile.transform(project) else { paused = true; break }
        if bounds.intersects(CGRect(x: 0, y: 0, width: 1, height: 1).applying(transform)) {
          projected.append((image, transform))
        }
      }
    }
    if paused { projected.removeAll() }
    let hint = paused ? "Regresa a 2D para ver el radar" :
      (projected.isEmpty ? "Fuera del área consultada" : "Oscuro · Sin cobertura. Transparente ≠ seco")
    legend.text = "Radar · RainViewer · \(field.hour)\n\(hint)"
    setNeedsDisplay()
  }

  override func draw(_ rect: CGRect) {
    guard let context = UIGraphicsGetCurrentContext(), Self.isActive else { return }
    for (image, transform) in projected {
      context.saveGState()
      context.concatenate(transform)
      image.draw(in: CGRect(x: 0, y: 0, width: 1, height: 1), blendMode: .normal, alpha: 0.76)
      context.restoreGState()
    }
  }
}
#endif

final class DirtRoamRadar: DirtRoamPage {
  private let samples: [CLLocationCoordinate2D]
  private let status = UILabel()
  private let fetch = UIButton(type: .system)
  private let remove = UIButton(type: .system)

  init(samples: [CLLocationCoordinate2D]) {
    self.samples = samples
    super.init(nibName: nil, bundle: nil)
  }

  required init?(coder: NSCoder) { fatalError() }

  override func viewDidLoad() {
    super.viewDidLoad()
    title = "Radar de lluvia"
    view.styleName = TrailStyle.native
    view.backgroundColor = TrailStyle.bg
    let scroll = UIScrollView()
    scroll.translatesAutoresizingMaskIntoConstraints = false
    view.addSubview(scroll)
    let stack = UIStackView()
    stack.axis = .vertical
    stack.spacing = 16
    stack.translatesAutoresizingMaskIntoConstraints = false
    scroll.addSubview(stack)
    let guide = scroll.contentLayoutGuide
    NSLayoutConstraint.activate([
      scroll.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor),
      scroll.bottomAnchor.constraint(equalTo: view.bottomAnchor),
      scroll.leadingAnchor.constraint(equalTo: view.leadingAnchor),
      scroll.trailingAnchor.constraint(equalTo: view.trailingAnchor),
      stack.topAnchor.constraint(equalTo: guide.topAnchor, constant: 18),
      stack.bottomAnchor.constraint(equalTo: guide.bottomAnchor, constant: -18),
      stack.leadingAnchor.constraint(equalTo: guide.leadingAnchor, constant: 20),
      stack.trailingAnchor.constraint(equalTo: guide.trailingAnchor, constant: -20),
      stack.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor, constant: -40)
    ])
    func label(_ title: String, _ style: UIFont.TextStyle, _ text: UILabel = UILabel()) {
      text.styleName = TrailStyle.native
      text.textColor = TrailStyle.ink
      text.font = .preferredFont(forTextStyle: style)
      text.adjustsFontForContentSizeCategory = true
      text.numberOfLines = 0
      text.text = title
      stack.addArrangedSubview(text)
    }
    #if DEBUG
    label("Precipitación observada", .title2)
    label("Imagen regional de baja resolución. El azul indica ecos de radar. Las zonas oscurecidas carecen de cobertura y una zona transparente no descarta lluvia.", .body)
    label("Consulta manual para uso personal. La hora local indica cuándo se generó la imagen. Las mediciones pueden ser anteriores. Se oculta después de 30 minutos.", .footnote)
    label("", .headline, status)
    var config = UIButton.Configuration.filled()
    config.baseBackgroundColor = TrailStyle.orange
    config.baseForegroundColor = .black
    config.cornerStyle = .large
    config.title = "Consultar zona visible"
    fetch.configuration = config
    fetch.addTarget(self, action: #selector(confirm), for: .touchUpInside)
    remove.setTitle("Quitar radar del mapa", for: .normal)
    remove.tintColor = TrailStyle.ink
    remove.addAction(UIAction { [weak self] _ in
      DirtRoamRadarOverlay.clear()
      self?.update()
    }, for: .touchUpInside)
    for button in [fetch, remove] {
      button.styleName = TrailStyle.native
      button.heightAnchor.constraint(greaterThanOrEqualToConstant: 48).isActive = true
      stack.addArrangedSubview(button)
    }
    update()
    #else
    label("Radar disponible solo en la versión de prueba para uso personal.", .body)
    #endif
    let credit = UIButton(type: .system)
    credit.setTitle("Datos de radar de RainViewer ↗", for: .normal)
    credit.tintColor = TrailStyle.accent
    credit.addAction(UIAction { _ in
      if let url = URL(string: "https://www.rainviewer.com/") { UIApplication.shared.open(url) }
    }, for: .touchUpInside)
    stack.addArrangedSubview(credit)
  }

  #if DEBUG
  private static let session: URLSession = {
    let config = URLSessionConfiguration.ephemeral
    config.httpShouldSetCookies = false
    config.urlCache = URLCache(memoryCapacity: 12 * 1024 * 1024, diskCapacity: 0)
    config.timeoutIntervalForResource = 12
    return URLSession(configuration: config, delegate: RadarRedirectPolicy(), delegateQueue: nil)
  }()
  private static var nextLookup = Date.distantPast
  private var lookup: Task<Void, Never>?

  override func viewWillDisappear(_ animated: Bool) {
    super.viewWillDisappear(animated)
    lookup?.cancel()
  }

  private func update() {
    let tiles = RadarTile.visible(samples)
    fetch.isEnabled = !tiles.isEmpty && !FrameworkHelper.isExploration3D()
    remove.isHidden = !DirtRoamRadarOverlay.isActive
    if fetch.isEnabled, let center = tiles.first {
      let sector = tiles.count == 1 ? "1 sector" : "\(tiles.count) sectores"
      status.text = "Zona del mapa · \(sector) · Zoom \(center.z)"
    } else {
      status.text = "Vuelve al mapa en 2D y centra la zona."
    }
  }

  @objc private func confirm() {
    let tiles = RadarTile.visible(samples)
    guard lookup == nil, !tiles.isEmpty, !FrameworkHelper.isExploration3D() else { return }
    guard Date() >= Self.nextLookup else { status.text = "Espera un momento antes de volver a consultar."; return }
    let area = tiles.map { "\($0.z)/\($0.x)/\($0.y)" }.joined(separator: ", ")
    let message = "RainViewer recibirá tu IP y los sectores aproximados del mapa (zoom, columna y fila). " +
      "No se envían recorridos ni coordenadas GPS. Mover el mapa no hará más consultas.\n\n" + area
    let alert = UIAlertController(title: "¿Compartir esta zona una vez?", message: message, preferredStyle: .alert)
    alert.addAction(UIAlertAction(title: "Cancelar", style: .cancel))
    alert.addAction(UIAlertAction(title: "Compartir y consultar", style: .default) { [weak self] _ in
      self?.load(tiles)
    })
    present(alert, animated: true)
  }

  private enum Failure: Error { case unavailable, stale, limited }

  private static func data(_ address: String) async throws -> Data {
    try Task.checkCancellation()
    guard let url = URL(string: address) else { throw Failure.unavailable }
    let (data, response) = try await session.data(from: url)
    guard let http = response as? HTTPURLResponse else { throw Failure.unavailable }
    if http.statusCode == 429 { nextLookup = Date().addingTimeInterval(60); throw Failure.limited }
    guard http.statusCode == 200, !data.isEmpty, data.count < 1_000_000 else { throw Failure.unavailable }
    return data
  }

  private static func image(_ address: String) async throws -> UIImage {
    let bytes = try await data(address)
    guard bytes.starts(with: [137, 80, 78, 71, 13, 10, 26, 10]),
          let image = UIImage(data: bytes), image.size == CGSize(width: 256, height: 256) else { throw Failure.unavailable }
    return image
  }

  private static func retrieve(_ tiles: [RadarTile]) async throws -> RadarSnapshot {
    let bytes = try await data("https://api.rainviewer.com/public/weather-maps.json")
    let feed = try JSONDecoder().decode(RadarFeed.self, from: bytes)
    guard let frame = feed.recent(at: Date()) else { throw Failure.stale }
    var images: [RadarTile: UIImage] = [:]
    let format = UIGraphicsImageRendererFormat()
    format.scale = 1
    for tile in tiles {
      let radar = try await image("\(feed.host)\(frame.path)/\(tile.path)/2/1_1.png")
      let mask = try await image("\(feed.host)/v2/coverage/0/\(tile.path)/0/0_0.png")
      images[tile] = UIGraphicsImageRenderer(size: radar.size, format: format).image { _ in
        radar.draw(at: .zero)
        mask.draw(at: .zero, blendMode: .normal, alpha: 0.52)
      }
    }
    let field = RadarSnapshot(date: frame.date, images: images)
    guard field.fresh else { throw Failure.stale }
    return field
  }

  private func load(_ tiles: [RadarTile]) {
    guard lookup == nil, Date() >= Self.nextLookup else { return }
    // One manifest and at most four pairs of PNGs. Never refresh on pan, rotation or expiry.
    Self.nextLookup = Date().addingTimeInterval(20)
    fetch.isEnabled = false
    remove.isEnabled = false
    status.text = "Consultando radar y cobertura…"
    lookup = Task { [weak self] in
      defer {
        self?.lookup = nil
        self?.fetch.isEnabled = true
        self?.remove.isEnabled = true
      }
      do {
        let field = try await Self.retrieve(tiles)
        guard !Task.isCancelled, let self, view.window != nil else { return }
        DirtRoamRadarOverlay.display(field)
        returnToDirtRoamMap()
      } catch {
        if Task.isCancelled { return }
        switch error {
        case Failure.stale: self?.status.text = "No hay una imagen compatible de los últimos 30 minutos."
        case Failure.limited: self?.status.text = "RainViewer alcanzó su límite. Inténtalo en un minuto."
        default: self?.status.text = "No se pudo cargar el radar o la cobertura. Inténtalo más tarde."
        }
      }
    }
  }
  #endif
}

#if !DEBUG
final class DirtRoamRadarOverlay: UIView {
  static var isActive: Bool { false }
  static func clear() {}
  var project: ((CLLocationCoordinate2D) -> CGPoint?)?
  var legendFrame: CGRect = .zero
  func reproject() {}
  override func point(inside point: CGPoint, with event: UIEvent?) -> Bool { false }
}
#endif
