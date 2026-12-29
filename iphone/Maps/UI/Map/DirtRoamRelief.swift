import CoreLocation
import UIKit

/// Samples a fixed area independently of the map camera, without consulting location services or routes.
private struct ReliefGrid {
  let side: Int
  let center: CLLocationCoordinate2D
  let points: [CLLocationCoordinate2D]
  static let width = 960.0

  init?(center: CLLocationCoordinate2D, local: Bool) {
    guard CLLocationCoordinate2DIsValid(center), abs(center.latitude) <= 84.9 else { return nil }
    func rounded(_ value: Double) -> Double { local ? value : (value * 1000).rounded() / 1000 }
    let lat = rounded(center.latitude)
    let lon = rounded(center.longitude)
    self.center = CLLocationCoordinate2D(latitude: lat, longitude: lon)
    side = local ? 17 : 9
    let step = Self.width / Double(side - 1) / 111_320
    var coordinates = [CLLocationCoordinate2D]()
    for y in 0..<side {
      for x in 0..<side {
        let latitude = lat + Double(side / 2 - y) * step
        var longitude = lon + Double(x - side / 2) * step / cos(lat * .pi / 180)
        if longitude > 180 { longitude -= 360 }
        if longitude < -180 { longitude += 360 }
        coordinates.append(CLLocationCoordinate2D(latitude: latitude, longitude: longitude))
      }
    }
    points = coordinates
  }

  func accepts(_ values: [Double]) -> Bool {
    values.count == points.count && values.allSatisfy { $0.isFinite && (-500...9000).contains($0) }
  }

  #if DEBUG
  // Copernicus GLO-90, one request of at most 100 pairs. https://open-meteo.com/en/docs/elevation-api
  var url: URL? {
    guard side == 9, points.count == 81 else { return nil }
    func format(_ value: Double) -> String { String(format: "%.5f", locale: Locale(identifier: "en_US_POSIX"), value) }
    var url = URLComponents(string: "https://api.open-meteo.com/v1/elevation")
    url?.queryItems = [
      URLQueryItem(name: "latitude", value: points.map { format($0.latitude) }.joined(separator: ",")),
      URLQueryItem(name: "longitude", value: points.map { format($0.longitude) }.joined(separator: ","))
    ]
    return url?.url
  }
  #endif
}

#if DEBUG
private final class ReliefRedirectPolicy: NSObject, URLSessionTaskDelegate {
  func urlSession(_ session: URLSession, task: URLSessionTask, willPerformHTTPRedirection response: HTTPURLResponse,
                  newRequest request: URLRequest, completionHandler: @escaping (URLRequest?) -> Void) {
    completionHandler(nil)
  }
}
#endif

final class DirtRoamRelief: DirtRoamPage {
  private let center: CLLocationCoordinate2D
  private let localElevation: (@MainActor (CLLocationCoordinate2D) -> Double?)?
  private let terrain = TerrainCanvas()
  private let status = UILabel()
  private let source = UILabel()
  private let controls = UIStackView()
  private let exaggeration = UISegmentedControl(items: ["1×", "2×", "4×"])
  private let online = UIButton(type: .system)
  private let credit = UIButton(type: .system)
  private var request: URLSessionDataTask?
  private let accent = UIColor(red: 1, green: 0.46, blue: 0.17, alpha: 1)

  init(center: CLLocationCoordinate2D, localElevation: (@MainActor (CLLocationCoordinate2D) -> Double?)? = nil) {
    self.center = center
    self.localElevation = localElevation
    super.init(nibName: nil, bundle: nil)
  }

  required init?(coder: NSCoder) { fatalError() }

  override func viewDidLoad() {
    super.viewDidLoad()
    title = "Relieve 3D"
    navigationItem.largeTitleDisplayMode = .never
    view.backgroundColor = .systemGroupedBackground
    let scroll = UIScrollView()
    scroll.translatesAutoresizingMaskIntoConstraints = false
    scroll.alwaysBounceVertical = false
    view.addSubview(scroll)
    let stack = UIStackView()
    stack.axis = .vertical
    stack.spacing = 14
    stack.translatesAutoresizingMaskIntoConstraints = false
    scroll.addSubview(stack)
    NSLayoutConstraint.activate([
      scroll.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor),
      scroll.leadingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.leadingAnchor),
      scroll.trailingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.trailingAnchor),
      scroll.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor),
      stack.topAnchor.constraint(equalTo: scroll.contentLayoutGuide.topAnchor, constant: 18),
      stack.bottomAnchor.constraint(equalTo: scroll.contentLayoutGuide.bottomAnchor, constant: -18),
      stack.leadingAnchor.constraint(equalTo: scroll.contentLayoutGuide.leadingAnchor, constant: 18),
      stack.trailingAnchor.constraint(equalTo: scroll.contentLayoutGuide.trailingAnchor, constant: -18),
      stack.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor, constant: -36)
    ])
    func text(_ label: UILabel, _ value: String, _ style: UIFont.TextStyle, into parent: UIStackView) {
      label.numberOfLines = 0
      label.text = value
      label.font = .preferredFont(forTextStyle: style)
      label.adjustsFontForContentSizeCategory = true
      label.textColor = style == .footnote ? .secondaryLabel : .label
      parent.addArrangedSubview(label)
    }
    text(status, "Buscando terreno descargado…", .headline, into: stack)
    terrain.isHidden = true
    terrain.layer.cornerRadius = 22
    terrain.layer.cornerCurve = .continuous
    terrain.clipsToBounds = true
    let height = terrain.heightAnchor.constraint(equalToConstant: 325)
    height.priority = .defaultHigh
    height.isActive = true
    stack.addArrangedSubview(terrain)
    controls.isHidden = true
    controls.axis = .vertical
    controls.spacing = 9
    stack.addArrangedSubview(controls)
    text(UILabel(), "Escala vertical", .headline, into: controls)
    exaggeration.selectedSegmentIndex = 0
    exaggeration.selectedSegmentTintColor = accent
    exaggeration.setTitleTextAttributes([.foregroundColor: UIColor.black], for: .selected)
    exaggeration.accessibilityLabel = "Escala vertical"
    exaggeration.addTarget(self, action: #selector(scaleChanged), for: .valueChanged)
    controls.addArrangedSubview(exaggeration)
    text(UILabel(), "Arrastra para girar e inclinar. Usa dos dedos para desplazar o acercar. El punto naranja marca el centro de la zona.", .footnote, into: controls)
    text(source, "Zona de 960 × 960 m alrededor del centro del mapa.", .footnote, into: stack)
    online.isHidden = true
    credit.isHidden = true
    #if DEBUG
    var config = UIButton.Configuration.filled()
    config.title = "Consultar elevaciones en línea"
    config.baseBackgroundColor = accent
    config.baseForegroundColor = .black
    config.buttonSize = .large
    online.configuration = config
    online.addTarget(self, action: #selector(confirmOnline), for: .touchUpInside)
    stack.addArrangedSubview(online)
    credit.setTitle("Copernicus DEM · Open-Meteo ↗", for: .normal)
    credit.setTitleColor(.label, for: .normal)
    credit.titleLabel?.numberOfLines = 0
    credit.addTarget(self, action: #selector(openCredit), for: .touchUpInside)
    stack.addArrangedSubview(credit)
    #endif
    guard let grid = ReliefGrid(center: center, local: true) else {
      status.text = "Esta zona queda fuera de la cobertura de la vista 3D."
      return
    }
    readLocal(grid, heights: [])
  }

  override func viewDidDisappear(_ animated: Bool) {
    super.viewDidDisappear(animated)
    if isMovingFromParent || navigationController?.isBeingDismissed == true || isBeingDismissed {
      request?.cancel()
      request = nil
    }
  }

  private func readLocal(_ grid: ReliefGrid, heights: [Double]) {
    guard let localElevation else { missingLocal(); return }
    var values = heights
    for point in grid.points[values.count..<(values.count + grid.side)] {
      guard let value = localElevation(point) else { missingLocal(); return }
      values.append(value)
    }
    if values.count == grid.points.count {
      guard grid.accepts(values) else { missingLocal(); return }
      show(values, grid: grid, local: true)
    } else {
      // Yield between rows so the main-thread map provider never has a full grid of work queued.
      let partial = values
      DispatchQueue.main.async { [weak self] in self?.readLocal(grid, heights: partial) }
    }
  }

  private func missingLocal() {
    status.text = "Faltan datos de terreno en esta zona."
    source.text = "Descarga el relieve de la región o centra el mapa en una zona con cobertura."
    #if DEBUG
    online.isHidden = false
    credit.isHidden = false
    source.text = "Puedes consultar una zona de 960 × 960 m con Open-Meteo. Se pedirá permiso antes de enviar la cuadrícula."
    #endif
  }

  private func show(_ values: [Double], grid: ReliefGrid, local: Bool) {
    guard let low = values.min(), let high = values.max() else { return }
    status.text = "960 × 960 m  ·  \(Int(low.rounded())) a \(Int(high.rounded())) m de altitud"
    source.text = local
      ? "Modelo descargado · 289 muestras cada 60 m. La resolución de origen depende de la zona."
      : "Copernicus DEM GLO-90 (2021) vía Open-Meteo · Resolución aproximada de 90 m. 81 muestras cada 120 m alrededor del centro redondeado."
    source.text?.append(" La superficie une las muestras y no permite evaluar obstáculos individuales.")
    terrain.set(values, side: grid.side)
    terrain.isHidden = false
    controls.isHidden = false
    online.isHidden = true
    navigationItem.rightBarButtonItem = UIBarButtonItem(title: "Restablecer", style: .plain, target: self, action: #selector(reset))
  }

  @objc private func reset() {
    exaggeration.selectedSegmentIndex = 0
    terrain.resetView()
  }

  @objc private func scaleChanged() {
    terrain.factor = [1, 2, 4][exaggeration.selectedSegmentIndex]
  }

  #if DEBUG
  @objc private func openCredit() {
    if let url = URL(string: "https://open-meteo.com/en/docs/elevation-api") { UIApplication.shared.open(url) }
  }

  @objc private func confirmOnline() {
    guard request == nil, let grid = ReliefGrid(center: center, local: false), let url = grid.url else { return }
    let area = String(format: "%.3f, %.3f", grid.center.latitude, grid.center.longitude)
    let message = "Open-Meteo recibirá 81 coordenadas alrededor del centro redondeado del mapa (\(area)) y tu dirección IP. No se envían rutas, puntos guardados ni lecturas del GPS."
    let alert = UIAlertController(title: "¿Compartir esta zona una vez?", message: message, preferredStyle: .alert)
    alert.addAction(UIAlertAction(title: "Cancelar", style: .cancel))
    alert.addAction(UIAlertAction(title: "Enviar cuadrícula", style: .default) { [weak self] _ in
      self?.fetch(url, grid: grid)
    })
    present(alert, animated: true)
  }

  // The free API is for noncommercial development only. https://open-meteo.com/en/terms
  private func fetch(_ url: URL, grid: ReliefGrid) {
    guard request == nil else { return }
    struct Response: Decodable { let elevation: [Double] }
    online.isEnabled = false
    status.text = "Consultando elevaciones…"
    let config = URLSessionConfiguration.ephemeral
    config.urlCache = nil
    config.httpShouldSetCookies = false
    config.timeoutIntervalForResource = 15
    let session = URLSession(configuration: config, delegate: ReliefRedirectPolicy(), delegateQueue: nil)
    let task = session.dataTask(with: url) { [weak self] data, response, error in
      DispatchQueue.main.async { [weak self] in
        guard let self, self.request != nil else { return }
        self.request = nil
        self.online.isEnabled = true
        guard error == nil, (response as? HTTPURLResponse)?.statusCode == 200,
              let data, data.count < 16_384, let result = try? JSONDecoder().decode(Response.self, from: data),
              grid.accepts(result.elevation) else {
          self.status.text = "No se obtuvo una cuadrícula completa. Revisa tu conexión o inténtalo más tarde."
          return
        }
        self.show(result.elevation, grid: grid, local: false)
      }
    }
    request = task
    task.resume()
    session.finishTasksAndInvalidate()
  }
  #endif
}

/// Orthographic projection of the square elevation grid. North is the first row.
/// Equal horizontal and vertical units are used before the chosen exaggeration.
private struct ReliefProjection {
  let vertices: [CGPoint]
  let base: [CGPoint]
  let cells: [Int]
  let heights: [Double]
  let side: Int
  let step: Double
  let factor: Double

  init(values: [Double], side: Int, yaw: Double, tilt: Double, factor: Double, zoom: Double, bounds: CGRect) {
    self.side = side
    self.factor = factor
    heights = values
    let pitch = ReliefGrid.width / Double(side - 1)
    step = pitch
    let low = values.min() ?? 0
    let high = values.max() ?? low
    let elevationRange = (high - low) * factor
    let radius = ReliefGrid.width * sqrt(2.0)
    let wall = 46.0
    let widthScale = (Double(bounds.width) - 26) / radius
    let heightScale = (Double(bounds.height) - 60) / (radius * sin(tilt) + (elevationRange + wall) * cos(tilt))
    let scale = max(0, min(widthScale, heightScale)) * zoom
    var surface = [CGPoint]()
    var floor = [CGPoint]()
    var depth = [Double]()
    var order = [Int]()
    let c = cos(yaw), s = sin(yaw)
    for i in values.indices {
      let col = i % side, row = i / side
      let x = Double(col - side / 2) * pitch
      let y = Double(row - side / 2) * pitch
      let d = x * s + y * c
      let u = bounds.midX + (x * c - y * s) * scale
      let v = bounds.midY + 8 + (d * sin(tilt) + (elevationRange + wall) * 0.5 * cos(tilt)) * scale
      let h = wall + (values[i] - low) * factor
      surface.append(CGPoint(x: u, y: v - h * cos(tilt) * scale))
      floor.append(CGPoint(x: u, y: v))
      depth.append(d)
      if col < side - 1 && row < side - 1 { order.append(i) }
    }
    vertices = surface
    base = floor
    cells = order.sorted { depth[$0] < depth[$1] }
  }

  func draw(_ ctx: CGContext) {
    func polygon(_ points: [CGPoint], _ gray: CGFloat) {
      ctx.addLines(between: points)
      ctx.closePath()
      ctx.setFillColor(CGColor(gray: gray, alpha: 1))
      ctx.setStrokeColor(CGColor(gray: 0.12, alpha: 0.36))
      ctx.setLineWidth(0.5)
      ctx.drawPath(using: .fillStroke)
    }
    func triangle(_ a: Int, _ b: Int, _ c: Int) {
      let x = (heights[b] - heights[a]) * factor / step
      let y = (heights[c] - heights[a]) * factor / step
      let sign = a < b ? 1.0 : -1.0
      let sun = (0.72 + sign * (0.43 * x + 0.54 * y)) / sqrt(1 + x * x + y * y)
      polygon([vertices[a], vertices[b], vertices[c]], min(0.98, max(0.28, 0.44 + 0.54 * sun)))
    }
    func wall(_ a: Int, _ b: Int) {
      if base[b].x < base[a].x {
        polygon([vertices[a], vertices[b], base[b], base[a]], a % side == b % side ? 0.32 : 0.42)
      }
    }
    for a in cells {
      let b = a + 1, c = a + side, d = c + 1
      triangle(a, b, c)
      triangle(d, c, b)
      if a < side { wall(a, b) }
      if b % side == side - 1 { wall(b, d) }
      if c / side == side - 1 { wall(d, c) }
      if a % side == 0 { wall(c, a) }
    }
    let center = vertices[vertices.count / 2]
    ctx.setFillColor(CGColor(gray: 0.10, alpha: 1))
    ctx.fillEllipse(in: CGRect(x: center.x - 6, y: center.y - 6, width: 12, height: 12))
    ctx.setFillColor(CGColor(red: 1, green: 0.46, blue: 0.17, alpha: 1))
    ctx.fillEllipse(in: CGRect(x: center.x - 4, y: center.y - 4, width: 8, height: 8))
  }
}

private final class TerrainCanvas: UIView {
  private var values = [Double]()
  private var side = 0
  private var yaw = -0.55
  private var tilt = 0.64
  private var zoom = 1.0
  private var offset = CGPoint.zero
  var factor = 1.0 { didSet { setNeedsDisplay() } }

  func set(_ values: [Double], side: Int) {
    self.values = values
    self.side = side
    backgroundColor = UIColor(white: 0.105, alpha: 1)
    contentMode = .redraw
    isAccessibilityElement = true
    accessibilityLabel = "Relieve tridimensional de la zona"
    accessibilityTraits = .image
    isMultipleTouchEnabled = true
    let pan = UIPanGestureRecognizer(target: self, action: #selector(orbit(_:)))
    pan.maximumNumberOfTouches = 1
    addGestureRecognizer(pan)
    let drag = UIPanGestureRecognizer(target: self, action: #selector(translateTerrain(_:)))
    drag.minimumNumberOfTouches = 2
    addGestureRecognizer(drag)
    addGestureRecognizer(UIPinchGestureRecognizer(target: self, action: #selector(pinch(_:))))
    setNeedsDisplay()
  }

  func resetView() {
    yaw = -0.55
    tilt = 0.64
    zoom = 1
    offset = .zero
    factor = 1
  }

  @objc private func orbit(_ gesture: UIPanGestureRecognizer) {
    let delta = gesture.translation(in: self)
    yaw += delta.x * 0.011
    tilt = min(1.4, max(0.16, tilt - delta.y * 0.007))
    gesture.setTranslation(.zero, in: self)
    setNeedsDisplay()
  }

  @objc private func pinch(_ gesture: UIPinchGestureRecognizer) {
    zoom = min(3.2, max(0.75, zoom * gesture.scale))
    clampOffset()
    gesture.scale = 1
    setNeedsDisplay()
  }

  @objc private func translateTerrain(_ gesture: UIPanGestureRecognizer) {
    let delta = gesture.translation(in: self)
    offset.x += delta.x
    offset.y += delta.y
    clampOffset()
    gesture.setTranslation(.zero, in: self)
    setNeedsDisplay()
  }

  private func clampOffset() {
    let extent = min(bounds.width, bounds.height) * 0.32 * zoom
    offset.x = min(extent, max(-extent, offset.x))
    offset.y = min(extent, max(-extent, offset.y))
  }

  override func draw(_ rect: CGRect) {
    guard let ctx = UIGraphicsGetCurrentContext(), !values.isEmpty else { return }
    let mesh = ReliefProjection(values: values, side: side, yaw: yaw, tilt: tilt, factor: factor, zoom: zoom, bounds: bounds)
    ctx.saveGState()
    ctx.translateBy(x: offset.x, y: offset.y)
    mesh.draw(ctx)
    ctx.restoreGState()
    ctx.saveGState()
    ctx.translateBy(x: 25, y: 25)
    ctx.setFillColor(CGColor(gray: 0.05, alpha: 0.8))
    ctx.fillEllipse(in: CGRect(x: -17, y: -17, width: 34, height: 34))
    ctx.rotate(by: atan2(sin(yaw), cos(yaw) * sin(tilt)))
    ctx.setFillColor(UIColor.white.cgColor)
    ctx.addLines(between: [CGPoint(x: 0, y: -12), CGPoint(x: 7, y: 9), CGPoint(x: 0, y: 5), CGPoint(x: -7, y: 9)])
    ctx.fillPath()
    ctx.restoreGState()
  }
}
