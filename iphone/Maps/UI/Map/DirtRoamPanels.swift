import CoreLocation
import UIKit
import SafariServices

/// Quick controls and the full layer list both read their state from the renderer.
@MainActor private enum TrailLayer {
  case topographic, outdoor, perspective, contours, trails, cycling

  var isOn: Bool {
    switch self {
    case .topographic: return UserDefaults.standard.bool(forKey: "DirtRoam.onlineTopo")
    case .outdoor: return MapOverlayManager.outdoorEnabled()
    case .perspective:
      return MWMRouter.isOnRoute() ? Settings.perspectiveViewEnabled() : FrameworkHelper.isExploration3D()
    case .contours: return MapOverlayManager.isoLinesEnabled()
    case .trails: return MapOverlayManager.hikingEnabled()
    case .cycling: return MapOverlayManager.cyclingEnabled()
    }
  }

  func toggle() {
    let enabled = !isOn
    switch self {
    case .topographic:
      UserDefaults.standard.set(enabled, forKey: "DirtRoam.onlineTopo")
      MapViewController.shared()?.updateDirtRoamTopo(enabled)
    case .outdoor: MapOverlayManager.setOutdoorEnabled(enabled)
    case .perspective:
      // Navigation controls its own camera. Changing layers must never change the camera or zoom.
      if MWMRouter.isOnRoute() {
        Settings.setPerspectiveViewEnabled(enabled)
      } else if !FrameworkHelper.setExploration3D(enabled) {
        Toast.show(withText: NSLocalizedString("dirtroam_camera_unavailable",
          value: "La vista 3D no está disponible en este momento.", comment: ""))
      }
    case .contours: MapOverlayManager.setIsoLinesEnabled(enabled)
    case .trails: MapOverlayManager.setHikingEnabled(enabled)
    case .cycling: MapOverlayManager.setCyclingEnabled(enabled)
    }
  }
}

final class DirtRoamPanels: DirtRoamTablePage {
  enum Panel: String {
    case settings = "Ajustes"
    case layers = "Capas"
    case tools = "Herramientas"
    case advanced = "Preferencias"
    case units = "Unidades"
    case altitude = "Altitud"
    case appearance = "Apariencia"
    case carplay = "CarPlay"
    case credits = "Créditos y licencias"
  }

  static func presentQuickLayers(from host: UIViewController, online: Bool) {
    let card = QuickLayers()
    // On the topographic raster, shading and contours are already part of the image.
    // Downloaded regions instead draw both from the local terrain files.
    card.reliefLayer = online ? .topographic : .contours
    card.host = host
    presentCard(card, from: host)
  }

  static func presentAltitude(from host: UIViewController, stats: TrackInfo? = nil) {
    presentCard(DirtRoamPanels(.altitude, stats: stats), from: host)
  }

  static func presentCard(_ page: UIViewController, from host: UIViewController) {
    guard host.viewIfLoaded?.window != nil, host.presentedViewController == nil,
          host.navigationController?.presentedViewController == nil,
          host.navigationController?.transitionCoordinator == nil else { return }
    if let navigation = host.navigationController, navigation.topViewController !== host { return }
    let navigation = UINavigationController(rootViewController: page)
    navigation.modalPresentationStyle = .pageSheet
    navigation.navigationBar.styleName = TrailStyle.native
    navigation.navigationBar.tintColor = TrailStyle.accent
    navigation.view.backgroundColor = TrailStyle.bg
    page.navigationItem.rightBarButtonItem = UIBarButtonItem(systemItem: .close, primaryAction: UIAction {
      [weak navigation] _ in navigation?.dismiss(animated: true)
    })
    if let sheet = navigation.sheetPresentationController {
      if #available(iOS 16, *), let quick = page as? QuickLayers {
        let compact = UISheetPresentationController.Detent.Identifier("DirtRoam.quickLayers")
        sheet.detents = [.custom(identifier: compact) { [weak quick] context in
          min(context.maximumDetentValue, quick?.contentHeight ?? 540)
        }]
      } else {
        sheet.detents = [.medium(), .large()]
        let expanded = host.traitCollection.preferredContentSizeCategory.isAccessibilityCategory
        sheet.selectedDetentIdentifier = expanded ? .large : .medium
      }
      sheet.prefersGrabberVisible = true
      sheet.prefersEdgeAttachedInCompactHeight = true
      sheet.preferredCornerRadius = 24
    }
    host.present(navigation, animated: true)
  }

  private struct Row {
    let symbol: String
    let label: String
    let value: String
    var toggle: Bool?
    var checked = false
    var action: (() -> Void)?

    init(_ symbol: String, _ label: String, _ value: String = "", toggle: Bool? = nil,
         checked: Bool = false, action: (() -> Void)? = nil) {
      self.symbol = symbol
      self.label = label
      self.value = value
      self.toggle = toggle
      self.checked = checked
      self.action = action
    }
  }

  private let panel: Panel
  private let stats: TrackInfo?
  private var sections: [(String, [Row], String)] = []
  private var timer: Timer?
  private let themes: [(String, String, MWMTheme)] = [("circle.lefthalf.filled", "Sistema", .auto),
                                                       ("sun.max", "Día", .day), ("moon.stars", "Noche", .night)]

  init(_ panel: Panel, stats: TrackInfo? = nil) {
    self.panel = panel
    self.stats = stats
    super.init(style: panel == .settings ? .grouped : .insetGrouped)
    title = panel.rawValue
  }

  required init?(coder: NSCoder) { fatalError() }

  override func viewDidLoad() {
    super.viewDidLoad()
    tableView.styleName = TrailStyle.native
    view.backgroundColor = TrailStyle.bg
    tableView.sectionHeaderTopPadding = 0
    tableView.tableHeaderView = UIView(frame: CGRect(x: 0, y: 0, width: 1, height: 1))
    tableView.separatorInset = UIEdgeInsets(top: 0, left: 54, bottom: 0, right: 14)
    tableView.sectionFooterHeight = 8
    tableView.estimatedSectionFooterHeight = 8
    navigationItem.backButtonDisplayMode = .minimal
    tableView.separatorColor = TrailStyle.ink.withAlphaComponent(0.12)
    tableView.rowHeight = UITableView.automaticDimension
    tableView.estimatedRowHeight = 54
    navigationItem.largeTitleDisplayMode = .never
    navigationItem.title = panel.rawValue
    if panel == .settings {
      tableView.separatorInset = UIEdgeInsets(top: 0, left: 18, bottom: 0, right: 18)
      tableView.estimatedRowHeight = 64
      tableView.tableHeaderView = UIView(frame: CGRect(x: 0, y: 0, width: 1, height: 14))
    }
  }

  override func viewWillAppear(_ animated: Bool) {
    super.viewWillAppear(animated)
    loadRows()
    if panel == .altitude {
      timer?.invalidate()
      timer = Timer.scheduledTimer(withTimeInterval: 2, repeats: true) { [weak self] _ in self?.loadRows() }
    }
  }

  override func viewDidDisappear(_ animated: Bool) {
    super.viewDidDisappear(animated)
    timer?.invalidate()
  }

  private func push(_ panel: Panel) {
    navigationController?.pushViewController(DirtRoamPanels(panel), animated: true)
  }

  private func openDownloads() {
    navigationController?.pushViewController(OfflineMaps(source: DownloadedMapsDataSource()), animated: true)
  }

  #if DEBUG
  // A diagnostic for development builds only. iOS enforces the entitlements of the signed app.
  private static let hasNavigationProfile: Bool = {
    guard let url = Bundle.main.url(forResource: "embedded", withExtension: "mobileprovision"),
          let data = try? Data(contentsOf: url),
          let start = data.range(of: Data("<?xml".utf8)),
          let end = data.range(of: Data("</plist>".utf8), in: start.upperBound..<data.endIndex),
          let plist = try? PropertyListSerialization.propertyList(from: data[start.lowerBound..<end.upperBound],
                                                                  options: [], format: nil) as? [String: Any],
          let entitlements = plist["Entitlements"] as? [String: Any] else { return false }
    return entitlements["com.apple.developer.carplay-maps"] as? Bool == true
  }()
  #endif

  private func openLink(_ string: String) {
    guard let url = URL(string: string) else { return }
    present(SFSafariViewController(url: url), animated: true)
  }

  // Sample the visible ground in screen order, including rotation and camera tilt.
  fileprivate static func mapSamples() -> [CLLocationCoordinate2D] {
    guard let map = MapViewController.shared() else { return [] }
    let rect = map.mapView.bounds.inset(by: map.mapView.safeAreaInsets)
    guard !rect.isEmpty else { return [] }
    var samples: [CLLocationCoordinate2D] = []
    for y in 0..<3 {
      for x in 0..<3 {
        let point = CGPoint(x: rect.minX + (CGFloat(x) + 0.5) * rect.width / 3,
                            y: rect.minY + (CGFloat(y) + 0.5) * rect.height / 3)
        let coordinate = map.dirtCoordinate(at: point)
        guard CLLocationCoordinate2DIsValid(coordinate) else { return [] }
        samples.append(coordinate)
      }
    }
    return samples
  }

  fileprivate static func reliefPage() -> DirtRoamRelief? {
    let samples = mapSamples()
    guard samples.count == 9 else {
      Toast.show(withText: "Centra el mapa y vuelve a intentarlo.")
      return nil
    }
    return DirtRoamRelief(center: samples[4], localElevation: {
      MapViewController.shared()?.dirtElevation(at: $0)?.doubleValue
    })
  }

  private func shareLocation() {
    guard let fix = CarPlayLocation.reliableFix(LocationManager.lastLocation()) else {
      Toast.show(withText: "Espera a que el GPS tenga una ubicación precisa.")
      return
    }
    let url = URL(string: "https://maps.apple.com/?ll=\(fix.coordinate.latitude),\(fix.coordinate.longitude)")!
    let share = UIActivityViewController(activityItems: [url], applicationActivities: nil)
    share.popoverPresentationController?.sourceView = view
    present(share, animated: true)
  }

  private func loadRows() {
    let download = Row("arrow.down.circle", "Mapas sin conexión") { [weak self] in
      self?.openDownloads()
    }
    let weather = Row("cloud.rain", "Capas de clima", DirtRoamWeatherOverlay.isActive ? "Capa activa · Ver o quitar" : "Precipitación, viento y ráfagas") { [weak self] in
      guard let self else { return }
      self.navigationController?.pushViewController(DirtRoamWeather(samples: Self.mapSamples()), animated: true)
    }
    var climateRows = [weather]
    #if DEBUG
    climateRows.append(Row("dot.radiowaves.left.and.right", "Radar de lluvia",
      DirtRoamRadarOverlay.isActive ? "Radar activo · Ver o quitar" : "RainViewer · Según cobertura") { [weak self] in
      guard let self else { return }
      self.navigationController?.pushViewController(DirtRoamRadar(samples: Self.mapSamples()), animated: true)
    })
    #endif
    let motion = Row("gauge", "Inclinación") { [weak self] in
      guard let self else { return }
      if self.panel == .altitude {
        // Keep the back button and the same sheet when switching instruments.
        self.navigationController?.pushViewController(DirtRoamMotion(), animated: true)
      } else {
        DirtRoamMotion.presentCard(from: self)
      }
    }
    switch panel {
    case .settings:
      let dark = traitCollection.userInterfaceStyle == .dark
      let gps: String
      if LocationManager.isLocationProhibited() {
        gps = "Permiso desactivado"
      } else if let fix = CarPlayLocation.reliableFix(LocationManager.lastLocation()) {
        #if targetEnvironment(simulator)
        gps = "GPS simulado"
        #else
        gps = "Precisión de " + DistanceFormatter.distanceString(fromMeters: fix.horizontalAccuracy)
        #endif
      } else {
        gps = "Sin lectura GPS reciente"
      }
      sections = [("Experiencia", [
        Row("car", "Vehículo", TrailStyle.vehicle) { [weak self] in
          self?.navigationController?.pushViewController(DirtRoamVehicles(), animated: true)
        },
        Row("display", "CarPlay", "Vista y controles") { [weak self] in self?.push(.carplay) },
        Row("square.3.layers.3d", "Capas del mapa") { [weak self] in self?.push(.layers) },
        download,
        Row(dark ? "sun.max" : "moon", dark ? "Cambiar a modo día" : "Cambiar a modo noche") { [weak self] in
          Settings.setTheme(dark ? .day : .night)
          DispatchQueue.main.async { self?.loadRows() }
        },
        Row("location.north", DirtRoamMap.northUp ? "Norte arriba" : "Rumbo arriba",
            "Toca para cambiar la orientación") { [weak self] in
          DirtRoamMap.toggleOrientation()
          self?.loadRows()
        },
        Row("location", "Ubicación", gps) { [weak self] in
          guard let self else { return }
          Self.presentAltitude(from: self)
        },
        motion
      ], ""), ("General", [
        Row("circle.lefthalf.filled", "Apariencia", themes.first { $0.2 == Settings.theme() }?.1 ?? "Sistema") {
          [weak self] in self?.push(.appearance)
        },
        Row("slider.horizontal.3", "Preferencias") { [weak self] in self?.push(.advanced) },
        Row("wrench.and.screwdriver", "Herramientas") { [weak self] in self?.push(.tools) },
        Row("info.circle", "Créditos y licencias", "Basado en Organic Maps Project") { [weak self] in
          self?.push(.credits)
        }
      ], "")]
    case .tools:
      sections = [("En campo", [
        Row("square.and.arrow.up", "Compartir mi ubicación") { [weak self] in self?.shareLocation() },
        Row("mountain.2", "Altitud GPS") { [weak self] in
          guard let self else { return }
          Self.presentAltitude(from: self)
        },
        motion
      ], ""), ("Clima", climateRows, "")]
    case .advanced:
      sections = [("Al conducir", [
        Row("ruler", "Unidades", Settings.measurementUnits() == .metric ? "Métricas" : "Imperiales") { [weak self] in
          self?.push(.units)
        },
        Row("arrow.up.left.and.arrow.down.right", "Zoom automático", toggle: Settings.autoZoomEnabled()) {
          Settings.setAutoZoomEnabled(!Settings.autoZoomEnabled())
        },
        Row("view.3d", "Perspectiva al navegar", toggle: Settings.perspectiveViewEnabled()) {
          Settings.setPerspectiveViewEnabled(!Settings.perspectiveViewEnabled())
        }
      ], ""), ("Mapa", [
        Row("textformat.size", "Etiquetas grandes", toggle: Settings.largeFontSize()) {
          Settings.setLargeFontSize(!Settings.largeFontSize())
        },
        Row("building.2", "Edificios 3D", toggle: Settings.map3dBuildingsEnabled()) {
          Settings.setMap3dBuildingsEnabled(!Settings.map3dBuildingsEnabled())
        },
        Row("globe", "Transliterar nombres", toggle: Settings.transliteration()) {
          Settings.setTransliteration(!Settings.transliteration())
        }
      ], ""), ("Privacidad", [
        Row("location", "Permisos de la app") {
          if let url = URL(string: UIApplication.openSettingsURLString) { UIApplication.shared.open(url) }
        },
        Row("clock", "Guardar búsquedas", toggle: Settings.searchHistoryEnabled()) {
          Settings.setSearchHistoryEnabled(!Settings.searchHistoryEnabled())
        }
      ], "")]
    case .units:
      sections = [("Distancias", [
        Row("ruler", "Métricas", "Kilómetros y metros", checked: Settings.measurementUnits() == .metric) {
          Settings.setMeasurementUnits(.metric)
        },
        Row("ruler", "Imperiales", "Millas y pies", checked: Settings.measurementUnits() == .imperial) {
          Settings.setMeasurementUnits(.imperial)
        }
      ], "")]
    case .credits:
      sections = [
        ("Proyecto de origen", [
          Row("arrow.up.right.square", "Organic Maps Project",
              "DirtRoam es un fork independiente basado en el código de Organic Maps.") { [weak self] in
            self?.openLink("https://organicmaps.app")
          },
          Row("doc.text", "Licencias y avisos", "Apache 2.0 y bibliotecas de terceros") { [weak self] in
            guard let url = Bundle.main.url(forResource: "copyright", withExtension: "html"),
                  let html = try? String(contentsOf: url, encoding: .utf8),
                  let controller = WebViewController(html: html, baseUrl: nil, title: "Licencias") else {
              self?.openLink("https://organicmaps.app/copyright/")
              return
            }
            controller.openInSafari = true
            self?.navigationController?.pushViewController(controller, animated: true)
          }
        ], ""),
        ("Mapas", [
          Row("map", "© OpenStreetMap contributors", "Open Database License (ODbL)") { [weak self] in
            self?.openLink("https://www.openstreetmap.org/copyright")
          },
          Row("mountain.2", "OpenTopoMap · CC BY-SA", "© OpenStreetMap contributors · SRTM") { [weak self] in
            self?.openLink("https://opentopomap.org/about#verwendung")
          }
        ], ""),
        ("Clima", [
          Row("dot.radiowaves.left.and.right", "RainViewer", "Radar meteorológico") { [weak self] in
            self?.openLink("https://www.rainviewer.com/")
          },
          Row("cloud.sun", "Open-Meteo", "Clima y elevación · CC BY 4.0") { [weak self] in
            self?.openLink("https://open-meteo.com/en/terms")
          }
        ], "")
      ]
    case .layers:
      sections = [
        ("Mapa en línea", [
          Row("map", "Relieve en línea", "Sombreado y curvas de OpenTopoMap", toggle: TrailLayer.topographic.isOn,
              action: TrailLayer.topographic.toggle)
        ], "En zonas sin descargar se consulta el área visible en OpenTopoMap. Si falta cobertura y no hay relieve en caché, verás el mapa estándar."),
        ("Clima", climateRows, ""),
        ("Mapas descargados", [
          Row("mountain.2", "Outdoor", "Caminos y senderos", toggle: TrailLayer.outdoor.isOn,
              action: TrailLayer.outdoor.toggle),
          Row("map", "Relieve sin conexión", "Sombreado y curvas de nivel", toggle: TrailLayer.contours.isOn,
              action: TrailLayer.contours.toggle)
        ], "El detalle depende del zoom y de los datos de terreno descargados."),
        ("Vista del mapa", [
          Row("view.3d", "Vista 3D", MWMRouter.isOnRoute() ? "Inclinar al navegar" : "Inclinar al explorar",
              toggle: TrailLayer.perspective.isOn, action: TrailLayer.perspective.toggle),
          Row("mountain.2.fill", "Modelo 3D", "Explorar el terreno en una vista aparte") { [weak self] in
            guard let page = Self.reliefPage() else { return }
            self?.navigationController?.pushViewController(page, animated: true)
          }
        ], ""),
        ("Senderos", [
          Row("figure.walk", "Senderismo", toggle: TrailLayer.trails.isOn, action: TrailLayer.trails.toggle),
          Row("bicycle", "Ciclismo", toggle: MapOverlayManager.cyclingEnabled()) {
            MapOverlayManager.setCyclingEnabled(!MapOverlayManager.cyclingEnabled())
          }
        ], ""),
        ("Sin conexión", [download], "")]
    case .appearance:
      sections = [("Mapa e interfaz", themes.map { icon, text, theme in
        Row(icon, text, checked: Settings.theme() == theme) { Settings.setTheme(theme) }
      }, "")]
    case .altitude:
      let current = PhoneAltitude.current()
      var caption = current?.age.map { "Última lectura hace \($0) s" } ??
        (current == nil ? "Esperando una medición precisa" : "Altitud actual sobre el nivel del mar")
      #if targetEnvironment(simulator)
      caption = current == nil ? "La ubicación simulada no aporta una altitud precisa." : "Lectura simulada de Xcode"
      #endif
      let source = TrackRecordingManager.shared
      let data = source.isActive() ? source.trackRecordingInfo : stats
      var rows = [Row("mountain.2", current.map { AltitudeFormatter.altitudeString(fromMeters: $0.meters) } ?? "Sin lectura GPS", caption)]
      if LocationManager.isLocationProhibited() {
        rows = [Row("location.slash", "Activa la ubicación", "Permite la ubicación precisa en Ajustes del iPhone.") {
          if let url = URL(string: UIApplication.openSettingsURLString) { UIApplication.shared.open(url) }
        }]
      } else if let reading = LocationManager.lastLocation(), current?.age == nil, current != nil {
        rows.append(Row("scope", "Precisión vertical", "±\(Int(reading.verticalAccuracy.rounded(.up))) m"))
      }
      sections = [("GPS", rows, "")]
      if let data, data.hasElevationInfo {
        let route = NSLocalizedString("dirtroam_selected_route", value: "Ruta seleccionada", comment: "")
        sections.append((source.isActive() ? "Grabación actual" : route, [
          Row("arrow.up.right", "Ascenso", data.ascent),
          Row("arrow.down.right", "Descenso", data.descent),
          Row("arrow.up.and.down", "Intervalo", "\(data.minElevation) – \(data.maxElevation)")
        ], ""))
      }
      sections.append(("Instrumentos", [motion], ""))
    case .carplay:
      let active = CarPlayService.shared.isCarplayActivated
      var state = active ? "CarPlay conectado" : "Sin conexión a CarPlay"
      var message = "Descarga el mapa de tu ruta antes de salir de cobertura."
      #if DEBUG
      if !active && !Self.hasNavigationProfile {
        state = "Permiso de navegación pendiente"
        message = "Esta compilación necesita un perfil de Apple con navegación CarPlay para aparecer en el coche."
      }
      #endif
      sections = [("Conexión", [Row("display", state, message)], "")]
      #if DEBUG
      sections.append(("Pruebas en el iPhone", [
        Row("play.rectangle", "Vista previa del recorrido", "Explora tus rutas, puntos y elevación") { [weak self] in
          self?.navigationController?.pushViewController(DirtRoamPreview(), animated: true)
        }
      ], "La vista previa funciona en el iPhone sin conectar el coche."))
      #endif
      sections.append(("Antes de salir", [download], ""))
    }
    tableView.reloadData()
  }

  override func numberOfSections(in tableView: UITableView) -> Int { sections.count }

  override func tableView(_ tableView: UITableView, numberOfRowsInSection section: Int) -> Int { sections[section].1.count }

  override func tableView(_ tableView: UITableView, viewForHeaderInSection section: Int) -> UIView? {
    let header = UIView()
    let label = UILabel()
    label.text = sections[section].0
    label.font = UIFontMetrics(forTextStyle: .subheadline).scaledFont(for: .systemFont(ofSize: 14, weight: .semibold))
    label.adjustsFontForContentSizeCategory = true
    label.textColor = TrailStyle.ink.withAlphaComponent(0.75)
    label.accessibilityTraits = .header
    label.numberOfLines = 0
    label.translatesAutoresizingMaskIntoConstraints = false
    if panel == .settings {
      label.styleName = TrailStyle.native
      label.attributedText = NSAttributedString(string: sections[section].0.uppercased(), attributes: [.kern: 1.0])
      label.font = UIFontMetrics(forTextStyle: .caption1).scaledFont(for: .systemFont(ofSize: 12, weight: .bold))
      label.textColor = TrailStyle.pageInk.withAlphaComponent(0.7)
    }
    header.addSubview(label)
    NSLayoutConstraint.activate([
      label.leadingAnchor.constraint(equalTo: header.leadingAnchor, constant: panel == .settings ? 18 : 8),
      label.topAnchor.constraint(equalTo: header.topAnchor, constant: 10),
      label.trailingAnchor.constraint(equalTo: header.trailingAnchor, constant: -8),
      label.bottomAnchor.constraint(equalTo: header.bottomAnchor, constant: -7)
    ])
    return header
  }

  override func tableView(_ tableView: UITableView, heightForHeaderInSection section: Int) -> CGFloat {
    UITableView.automaticDimension
  }

  override func tableView(_ tableView: UITableView, heightForFooterInSection section: Int) -> CGFloat {
    sections[section].2.isEmpty ? 6 : UITableView.automaticDimension
  }

  override func tableView(_ tableView: UITableView, titleForFooterInSection section: Int) -> String? {
    sections[section].2.isEmpty ? nil : sections[section].2
  }

  override func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
    let row = sections[indexPath.section].1[indexPath.row]
    let cell = UITableViewCell(style: .subtitle, reuseIdentifier: nil)
    cell.styleName = TrailStyle.native
    var content = cell.defaultContentConfiguration()
    content.text = row.label
    content.textProperties.color = TrailStyle.ink
    content.textProperties.font = UIFontMetrics(forTextStyle: .body).scaledFont(for: .systemFont(ofSize: 16, weight: .medium))
    if panel == .altitude && row.symbol == "mountain.2" {
      content.textProperties.font = UIFontMetrics(forTextStyle: .title1)
        .scaledFont(for: .monospacedDigitSystemFont(ofSize: 28, weight: .bold))
    }
    content.textProperties.numberOfLines = 0
    content.image = UIImage(systemName: row.symbol) ?? UIImage(systemName: "map")
    content.imageProperties.tintColor = TrailStyle.ink.withAlphaComponent(0.84)
    content.imageProperties.reservedLayoutSize = CGSize(width: 26, height: 28)
    content.secondaryText = row.value.isEmpty ? nil : row.value
    content.secondaryTextProperties.color = TrailStyle.ink.withAlphaComponent(0.74)
    content.secondaryTextProperties.font = .preferredFont(forTextStyle: .footnote)
    content.secondaryTextProperties.numberOfLines = 0
    content.imageToTextPadding = 12
    content.directionalLayoutMargins = .init(top: 12, leading: 14, bottom: 12, trailing: 10)
    if panel == .credits {
      content.textProperties.color = TrailStyle.pageInk
      content.imageProperties.tintColor = TrailStyle.pageIcon
      content.secondaryTextProperties.font = .preferredFont(forTextStyle: .subheadline)
      content.textToSecondaryTextVerticalPadding = 4
    }
    if panel == .settings {
      content.textProperties.color = TrailStyle.pageInk
      content.textProperties.font = UIFontMetrics(forTextStyle: .body).scaledFont(for: .systemFont(ofSize: 17, weight: .semibold))
      content.secondaryTextProperties.font = .preferredFont(forTextStyle: .subheadline)
      content.secondaryTextProperties.color = TrailStyle.pageInk.withAlphaComponent(0.72)
      content.imageProperties.tintColor = TrailStyle.pageIcon
      content.imageToTextPadding = 14
      content.directionalLayoutMargins = .init(top: row.value.isEmpty ? 17 : 11, leading: 18,
                                                bottom: row.value.isEmpty ? 17 : 11, trailing: 12)
    }
    cell.contentConfiguration = content
    cell.backgroundColor = panel == .settings ? TrailStyle.bg : TrailStyle.surface
    cell.tintColor = TrailStyle.accent
    if let enabled = row.toggle {
      let control = UISwitch()
      control.onTintColor = TrailStyle.orange
      control.accessibilityLabel = row.label
      control.isOn = enabled
      control.addAction(UIAction { [weak self] _ in row.action?(); self?.loadRows() }, for: .valueChanged)
      cell.accessoryView = control
    } else if row.checked {
      cell.accessoryType = .checkmark
    } else if row.action != nil && panel != .units && panel != .appearance {
      cell.accessoryType = .disclosureIndicator
    }
    if row.action == nil { cell.selectionStyle = .none }
    return cell
  }

  override func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
    tableView.deselectRow(at: indexPath, animated: true)
    let row = sections[indexPath.section].1[indexPath.row]
    row.action?()
    if row.toggle != nil || panel == .appearance || panel == .units { loadRows() }
  }
}

/// Switches apply in place. Destinations use the underlying navigation stack once the sheet is gone.
private final class QuickLayers: DirtRoamPage {
  var reliefLayer: TrailLayer = .contours
  weak var host: UIViewController?
  private let scroll = UIScrollView()
  private(set) var contentHeight: CGFloat = 540

  override func viewDidAppear(_ animated: Bool) {
    super.viewDidAppear(animated)
    fitContent()
  }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    fitContent()
  }

  private func fitContent() {
    guard #available(iOS 16, *), let navigation = navigationController, navigation.view.window != nil,
          let sheet = navigation.sheetPresentationController, scroll.contentSize.height > 0,
          scroll.bounds.height > 0 else { return }
    // The sheet includes the safe area outside the detent. Measure the visible scroll viewport
    // after presentation so the real navigation bar and grabber heights are accounted for.
    let height = ceil(navigation.view.bounds.height - navigation.view.safeAreaInsets.bottom
                      + scroll.contentSize.height - scroll.bounds.height)
    guard abs(contentHeight - height) > 1 else { return }
    contentHeight = height
    sheet.invalidateDetents()
  }

  override func viewDidLoad() {
    super.viewDidLoad()
    view.styleName = TrailStyle.native
    view.backgroundColor = TrailStyle.bg

    scroll.styleName = TrailStyle.native
    scroll.translatesAutoresizingMaskIntoConstraints = false
    scroll.contentInsetAdjustmentBehavior = .never
    view.addSubview(scroll)
    let stack = UIStackView()
    stack.axis = .vertical
    stack.spacing = 0
    stack.translatesAutoresizingMaskIntoConstraints = false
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
      stack.topAnchor.constraint(equalTo: content.topAnchor, constant: 12),
      stack.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -16)
    ])

    let heading = label(DirtRoamPanels.Panel.layers.rawValue, .title2, .bold)
    heading.accessibilityTraits = .header
    let titleItem = UIBarButtonItem(customView: heading)
    if #available(iOS 26.0, *) { titleItem.hidesSharedBackground = true }
    navigationItem.leftBarButtonItem = titleItem

    let terrain = UIStackView(arrangedSubviews: [
      tile(.outdoor, "DirtRoamLayerOutdoor", NSLocalizedString("dirtroam_outdoor", value: "Outdoor", comment: "")),
      tile(reliefLayer, "DirtRoamLayerContours", NSLocalizedString("dirtroam_relief", value: "Relieve", comment: "")),
      tile(.perspective, "DirtRoamLayerRelief", NSLocalizedString("dirtroam_view_3d", value: "Vista 3D", comment: ""))
    ])
    terrain.axis = traitCollection.preferredContentSizeCategory.isAccessibilityCategory ? .vertical : .horizontal
    terrain.distribution = .fillEqually
    terrain.spacing = 11
    stack.addArrangedSubview(terrain)
    stack.setCustomSpacing(15, after: terrain)

    addOption(to: stack, icon: "cloud.rain",
              title: NSLocalizedString("dirtroam_rain", value: "Lluvia", comment: ""),
              detail: NSLocalizedString("dirtroam_rain_detail", value: "Precipitación acumulada", comment: ""),
              isOn: { DirtRoamWeatherOverlay.shows(.rain) }) { [weak self] in self?.weather(.rain) }
    addOption(to: stack, icon: "wind", title: WeatherMode.wind.title,
              detail: NSLocalizedString("dirtroam_wind_detail", value: "Dirección y velocidad", comment: ""),
              isOn: { DirtRoamWeatherOverlay.shows(.wind) }) { [weak self] in self?.weather(.wind) }
    addOption(to: stack, icon: "figure.walk",
              title: NSLocalizedString("dirtroam_hiking", value: "Senderismo", comment: ""),
              detail: NSLocalizedString("dirtroam_hiking_detail", value: "Senderos a pie", comment: ""),
              isOn: { TrailLayer.trails.isOn }, toggle: TrailLayer.trails.toggle)
    addOption(to: stack, icon: "bicycle",
              title: NSLocalizedString("dirtroam_biking", value: "Ciclismo", comment: ""),
              detail: NSLocalizedString("dirtroam_biking_detail", value: "Rutas en bici", comment: ""),
              isOn: { TrailLayer.cycling.isOn }, toggle: TrailLayer.cycling.toggle)

    var config = UIButton.Configuration.filled()
    config.baseBackgroundColor = TrailStyle.surface
    config.baseForegroundColor = TrailStyle.ink
    config.cornerStyle = .large
    config.image = UIImage(systemName: "chevron.forward")
    config.imagePlacement = .trailing
    config.imagePadding = 8
    config.preferredSymbolConfigurationForImage = .init(pointSize: 13, weight: .bold)
    config.title = NSLocalizedString("dirtroam_all_layers", value: "Ver todas las capas", comment: "")
    config.titleLineBreakMode = .byWordWrapping
    let all = UIButton(configuration: config)
    all.styleName = TrailStyle.native
    all.addAction(UIAction { [weak self] _ in self?.open(DirtRoamPanels(.layers)) }, for: .touchUpInside)
    all.heightAnchor.constraint(greaterThanOrEqualToConstant: 50).isActive = true
    if let last = stack.arrangedSubviews.last { stack.setCustomSpacing(12, after: last) }
    stack.addArrangedSubview(all)
    NotificationCenter.default.addObserver(self, selector: #selector(refresh),
                                           name: DirtRoamWeatherOverlay.didChange, object: nil)
    refresh()
  }

  private var updates = [() -> Void]()
  @objc private func refresh() { updates.forEach { $0() } }

  private func weather(_ mode: WeatherMode) {
    guard !DirtRoamWeatherOverlay.toggleIfAvailable(mode) else { return }
    open(DirtRoamWeather(samples: DirtRoamPanels.mapSamples(), initialLayer: mode))
  }

  private func label(_ text: String, _ style: UIFont.TextStyle, _ weight: UIFont.Weight) -> UILabel {
    let label = UILabel()
    label.styleName = TrailStyle.native
    label.text = text
    let base = UIFont.preferredFont(forTextStyle: style, compatibleWith: UITraitCollection(preferredContentSizeCategory: .large))
    label.font = UIFontMetrics(forTextStyle: style).scaledFont(for: .systemFont(ofSize: base.pointSize, weight: weight))
    label.adjustsFontForContentSizeCategory = true
    label.textColor = TrailStyle.ink
    label.numberOfLines = 0
    return label
  }

  private func tile(_ layer: TrailLayer, _ asset: String, _ name: String) -> UIButton {
    let button = UIButton(type: .custom)
    button.styleName = TrailStyle.native
    button.accessibilityLabel = name
    button.accessibilityIdentifier = "layers." + asset
    switch layer {
    case .topographic: button.accessibilityHint = "Sombreado y curvas de nivel de OpenTopoMap"
    case .contours: button.accessibilityHint = "Sombreado y curvas del terreno descargado"
    case .perspective: button.accessibilityHint = "Alterna entre vista desde arriba y cámara inclinada"
    default: break
    }
    let image = UIImageView(image: UIImage(named: asset))
    image.styleName = TrailStyle.native
    image.contentMode = .scaleAspectFill
    image.clipsToBounds = true
    image.layer.cornerRadius = 14
    image.layer.cornerCurve = .continuous
    image.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
    let caption = label(name, .subheadline, .semibold)
    caption.textAlignment = .center
    let mark = UIImageView(image: UIImage(systemName: "checkmark",
                                          withConfiguration: UIImage.SymbolConfiguration(pointSize: 12, weight: .heavy)))
    mark.contentMode = .center
    mark.styleName = TrailStyle.native
    mark.tintColor = TrailStyle.pine
    mark.backgroundColor = TrailStyle.orange
    mark.layer.cornerRadius = 11
    mark.layer.borderWidth = 1.5
    mark.layer.borderColor = UIColor.white.cgColor
    mark.clipsToBounds = true
    for subview in [image, caption, mark] {
      subview.translatesAutoresizingMaskIntoConstraints = false
      button.addSubview(subview)
    }
    let aspect = image.heightAnchor.constraint(equalTo: image.widthAnchor, multiplier: 0.74)
    aspect.priority = .init(999)
    NSLayoutConstraint.activate([
      image.topAnchor.constraint(equalTo: button.topAnchor),
      image.leadingAnchor.constraint(equalTo: button.leadingAnchor),
      image.trailingAnchor.constraint(equalTo: button.trailingAnchor),
      image.heightAnchor.constraint(lessThanOrEqualToConstant: 128), aspect,
      caption.leadingAnchor.constraint(equalTo: button.leadingAnchor),
      caption.trailingAnchor.constraint(equalTo: button.trailingAnchor),
      caption.topAnchor.constraint(equalTo: image.bottomAnchor, constant: 7),
      caption.bottomAnchor.constraint(equalTo: button.bottomAnchor),
      mark.trailingAnchor.constraint(equalTo: image.trailingAnchor, constant: -7),
      mark.topAnchor.constraint(equalTo: image.topAnchor, constant: 7),
      mark.widthAnchor.constraint(equalToConstant: 22), mark.heightAnchor.constraint(equalToConstant: 22)
    ])
    updates.append { [weak button] in
      let active = layer.isOn
      mark.isHidden = !active
      image.layer.borderWidth = active ? 2.5 : 1
      image.layer.borderColor = (active ? TrailStyle.orange : UIColor.black.withAlphaComponent(0.14)).cgColor
      caption.textColor = active ? TrailStyle.ink : .secondaryLabel
      button?.accessibilityTraits = active ? [.button, .selected] : .button
    }
    button.addAction(UIAction { [weak self] _ in
      layer.toggle()
      self?.refresh()
    }, for: .touchUpInside)
    return button
  }

  private func addOption(to stack: UIStackView, icon: String, title: String, detail: String,
                         isOn: @escaping () -> Bool, toggle: @escaping () -> Void) {
    let line = UIView()
    line.backgroundColor = .separator
    line.heightAnchor.constraint(equalToConstant: 1 / max(1, traitCollection.displayScale)).isActive = true
    stack.addArrangedSubview(line)
    let symbol = UIImageView(image: UIImage(systemName: icon,
                                            withConfiguration: UIImage.SymbolConfiguration(pointSize: 19, weight: .medium)))
    symbol.styleName = TrailStyle.native
    symbol.contentMode = .center
    symbol.tintColor = TrailStyle.ink
    symbol.backgroundColor = TrailStyle.ink.withAlphaComponent(0.08)
    symbol.layer.cornerRadius = 11
    let subtitle = label(detail, .footnote, .regular)
    subtitle.textColor = .secondaryLabel
    let text = UIStackView(arrangedSubviews: [label(title, .callout, .semibold), subtitle])
    text.axis = .vertical
    text.spacing = 2
    text.isUserInteractionEnabled = false
    let control = UISwitch()
    control.styleName = TrailStyle.native
    control.onTintColor = TrailStyle.orange
    control.accessibilityLabel = title
    control.accessibilityHint = detail
    let row = UIStackView(arrangedSubviews: [symbol, text, control])
    row.spacing = 13
    row.alignment = .center
    row.isLayoutMarginsRelativeArrangement = true
    row.directionalLayoutMargins = .init(top: 9, leading: 1, bottom: 9, trailing: 1)
    row.accessibilityElements = [control]
    NSLayoutConstraint.activate([
      symbol.widthAnchor.constraint(equalToConstant: 36), symbol.heightAnchor.constraint(equalToConstant: 36),
      row.heightAnchor.constraint(greaterThanOrEqualToConstant: 61)
    ])
    updates.append { [weak control] in control?.isOn = isOn() }
    control.addAction(UIAction { [weak self] _ in
      toggle()
      self?.refresh()
    }, for: .valueChanged)
    stack.addArrangedSubview(row)
  }

  private func open(_ destination: UIViewController) {
    guard let host, let sheet = navigationController, !sheet.isBeingDismissed else { return }
    sheet.dismiss(animated: true) { [weak host] in
      guard let host, host.viewIfLoaded?.window != nil, let navigation = host.navigationController,
            navigation.topViewController === host, navigation.presentedViewController == nil else { return }
      navigation.pushViewController(destination, animated: true)
    }
  }
}

/// Keep the existing country catalog and storage policy, including terrain, cellular and disk checks.
final class OfflineMaps: DirtRoamTablePage, StorageObserver, UISearchBarDelegate {
  private enum Entry {
    case catalog
    case cancelTransfers
    case region(MapNodeAttributes, String?)
    case manage(MapNodeAttributes)
  }

  private let source: IDownloaderDataSource
  private let storage = Storage.shared()
  private let cancelTransfersTitle = NSLocalizedString("dirtroam_cancel_transfers",
    value: "Cancelar todas las descargas", comment: "")
  private var shortcuts: [Entry] = []
  private var matches: [MapSearchResult]?
  private var searchID = UUID()
  private var sectionOffset: Int { shortcuts.isEmpty ? 0 : 1 }
  private var installed: Bool { source is DownloadedMapsDataSource }
  private var reloadPending = false

  init(source: IDownloaderDataSource) {
    self.source = source
    super.init(style: .insetGrouped)
    title = source.isRoot && installed
      ? NSLocalizedString("dirtroam_offline", value: "Mapas sin conexión", comment: "")
      : source.title
  }

  required init?(coder: NSCoder) { fatalError() }

  override func viewDidLoad() {
    super.viewDidLoad()
    tableView.styleName = TrailStyle.native
    tableView.backgroundColor = TrailStyle.bg
    tableView.separatorColor = TrailStyle.ink.withAlphaComponent(0.12)
    tableView.separatorInset.left = 54
    tableView.keyboardDismissMode = .onDrag
    tableView.estimatedRowHeight = 64
    tableView.sectionHeaderTopPadding = 0
    if source.isRoot && !installed {
      let search = UISearchBar()
      search.searchBarStyle = .minimal
      search.placeholder = NSLocalizedString("dirtroam_find_region", value: "Buscar una región", comment: "")
      search.delegate = self
      search.tintColor = TrailStyle.accent
      search.sizeToFit()
      tableView.tableHeaderView = search
    }
  }

  override func viewWillAppear(_ animated: Bool) {
    super.viewWillAppear(animated)
    storage.add(self)
    reload()
  }

  override func viewDidDisappear(_ animated: Bool) {
    super.viewDidDisappear(animated)
    storage.remove(self)
  }

  private func reload() {
    source.reload()
    shortcuts.removeAll()
    if matches == nil {
      if installed {
        if source.isRoot, let id = storage.countryForViewportCenter() {
          let center = NSLocalizedString("dirtroam_map_center", value: "Centro del mapa", comment: "")
          shortcuts.append(.region(storage.attributes(forCountry: id), center))
        }
        shortcuts.append(.catalog)
      }
      if source.isRoot && storage.downloadInProgress() {
        shortcuts.append(.cancelTransfers)
      } else if !source.isRoot || (installed && source.parentAttributes().nodeStatus == .onDiskOutOfDate) {
        shortcuts.append(.manage(source.parentAttributes()))
      }
    }
    tableView.reloadData()
  }

  private func entry(at path: IndexPath) -> Entry {
    if let matches {
      let hit = matches[path.row]
      let node = storage.attributes(forCountry: hit.countryId)
      return .region(node, hit.matchedName == node.nodeName ? nil : hit.matchedName)
    }
    if path.section < sectionOffset { return shortcuts[path.row] }
    let key = IndexPath(row: path.row, section: path.section - sectionOffset)
    return .region(source.item(at: key), nil)
  }

  override func numberOfSections(in tableView: UITableView) -> Int {
    matches == nil ? source.numberOfSections() + sectionOffset : 1
  }

  override func tableView(_ tableView: UITableView, numberOfRowsInSection section: Int) -> Int {
    if let matches { return matches.count }
    return section < sectionOffset ? shortcuts.count : source.numberOfItems(in: section - sectionOffset)
  }

  override func tableView(_ tableView: UITableView, titleForHeaderInSection section: Int) -> String? {
    guard section >= sectionOffset else { return nil }
    if let matches { return matches.isEmpty ? L("search_not_found") : L("downloader_search_results") }
    if source.isEmpty { return L("downloader_no_downloaded_maps_title") }
    return source.title(for: section - sectionOffset)
  }

  private func status(_ node: MapNodeAttributes) -> (icon: String, text: String) {
    let size = formattedSize(node.downloadingSize)
    switch node.nodeStatus {
    case .onDisk: return ("checkmark.circle.fill", L("downloader_downloaded_subtitle") + " · " + formattedSize(node.downloadedSize))
    case .onDiskOutOfDate: return ("arrow.clockwise", L("downloader_status_outdated") + " · " + size)
    case .inQueue: return ("clock", L("downloader_queued"))
    case .applying: return ("arrow.triangle.2.circlepath", L("downloader_updating_ios"))
    case .downloading: return ("arrow.down.circle", L("downloader_loading_ios") + " · \(Int(node.downloadingProgress * 100)) %")
    case .error: return ("exclamationmark.circle", L("downloader_status_failed") + " · " + L("downloader_retry"))
    case .partly: return ("square.stack", "\(node.downloadedMwmCount) / \(node.totalMwmCount) · " + formattedSize(node.downloadedSize))
    default: return (node.hasChildren ? "map" : "arrow.down.circle", size)
    }
  }

  override func tableView(_ tableView: UITableView, cellForRowAt path: IndexPath) -> UITableViewCell {
    let cell = tableView.dequeueReusableCell(withIdentifier: "region") ??
      UITableViewCell(style: .subtitle, reuseIdentifier: "region")
    cell.styleName = TrailStyle.native
    cell.backgroundColor = TrailStyle.surface
    cell.accessoryType = .disclosureIndicator
    cell.accessibilityIdentifier = nil
    var content = cell.defaultContentConfiguration()
    content.textProperties.font = .preferredFont(forTextStyle: .headline)
    content.textProperties.color = TrailStyle.ink
    content.textProperties.numberOfLines = 0
    content.secondaryTextProperties.color = RouteStyle.muted
    content.secondaryTextProperties.font = .preferredFont(forTextStyle: .footnote)
    content.secondaryTextProperties.numberOfLines = 0
    content.imageProperties.tintColor = TrailStyle.accent
    content.imageProperties.reservedLayoutSize = CGSize(width: 26, height: 28)
    content.imageToTextPadding = 12
    content.directionalLayoutMargins = .init(top: 12, leading: 14, bottom: 12, trailing: 10)
    switch entry(at: path) {
    case .catalog:
      content.text = L("download_maps")
      content.image = UIImage(systemName: "plus.circle.fill")
      content.imageProperties.tintColor = TrailStyle.orange
    case .cancelTransfers:
      content.text = cancelTransfersTitle
      content.image = UIImage(systemName: "xmark.circle")
      content.imageProperties.tintColor = .systemRed
      cell.accessibilityIdentifier = storage.getRootId()
    case let .region(node, context):
      let detail = status(node)
      content.text = node.nodeName
      content.secondaryText = [context, detail.text].compactMap { $0 }.joined(separator: " · ")
      content.image = UIImage(systemName: detail.icon)
      cell.accessibilityIdentifier = node.countryId
    case let .manage(node):
      content.text = source.isRoot ? L("downloader_update_all_button") :
        NSLocalizedString("dirtroam_manage_region", value: "Gestionar región completa", comment: "")
      content.secondaryText = status(node).text
      content.image = UIImage(systemName: "square.stack.3d.up")
      cell.accessibilityIdentifier = node.countryId
    }
    cell.contentConfiguration = content
    return cell
  }

  override func tableView(_ tableView: UITableView, didSelectRowAt path: IndexPath) {
    tableView.deselectRow(at: path, animated: true)
    view.endEditing(true)
    switch entry(at: path) {
    case .catalog:
      let catalog = AvailableMapsDataSource(source.isRoot ? nil : source.getParentCountryId(),
                                            location: source.isRoot ? LocationManager.lastLocation()?.coordinate : nil)
      navigationController?.pushViewController(OfflineMaps(source: catalog), animated: true)
    case .cancelTransfers:
      confirmCancelTransfers()
    case let .region(node, _) where node.hasChildren:
      navigationController?.pushViewController(OfflineMaps(source: source.dataSourceFor(node.countryId)), animated: true)
    case let .region(node, _), let .manage(node):
      showActions(for: node.countryId, from: path)
    }
  }

  private func confirmCancelTransfers() {
    guard source.isRoot, storage.downloadInProgress() else { reload(); return }
    let message = NSLocalizedString("dirtroam_cancel_transfers_message",
      value: "Se detendrán las descargas y actualizaciones en curso y en cola.", comment: "")
    let confirm = UIAlertController(title: cancelTransfersTitle, message: message, preferredStyle: .alert)
    confirm.addAction(UIAlertAction(title: L("cancel"), style: .cancel))
    confirm.addAction(UIAlertAction(title: cancelTransfersTitle, style: .destructive) { [weak self] _ in
      guard let self else { return }
      if self.storage.downloadInProgress() {
        self.storage.cancelDownloadNode(self.storage.getRootId())
      }
      self.reload()
    })
    present(confirm, animated: true)
  }

  private func showActions(for id: String, from path: IndexPath) {
    let root = id == storage.getRootId()
    let node = root ? storage.attributesForRoot() : storage.attributes(forCountry: id)
    // A queued update may finish between drawing the row and tapping it. The
    // catalog root must never become a "download all regions" operation.
    guard !root || node.nodeStatus == .onDiskOutOfDate else { reload(); return }
    let prompt = UIAlertController(title: root ? title : node.nodeName, message: status(node).text,
                                   preferredStyle: .actionSheet)
    prompt.popoverPresentationController?.sourceView = tableView
    prompt.popoverPresentationController?.sourceRect = tableView.rectForRow(at: path)
    if !root && node.downloadedMwmCount > 0 {
      prompt.addAction(UIAlertAction(title: L("zoom_to_country"), style: .default) { [weak self] _ in
        self?.returnToDirtRoamMap { Storage.shared().showNode(id) }
      })
    }
    // One outdated child can mask missing siblings in the aggregate status.
    let missingChildren = node.hasChildren && node.downloadedMwmCount < node.totalMwmCount
    if !root && (node.nodeStatus == .notDownloaded || node.nodeStatus == .partly ||
                 (node.nodeStatus == .onDiskOutOfDate && missingChildren)) {
      let name = node.hasChildren ? L("downloader_download_all_button") : L("downloader_download_map")
      let size = formattedSize(storage.downloadSize(forCountry: id))
      prompt.addAction(UIAlertAction(title: name + " · " + size, style: .default) { _ in
        Storage.shared().downloadNode(id)
      })
    }
    switch node.nodeStatus {
    case .onDiskOutOfDate:
      prompt.addAction(UIAlertAction(title: L("downloader_status_outdated"), style: .default) { _ in
        Storage.shared().updateNode(id)
      })
    case .downloading, .inQueue, .applying:
      prompt.addAction(UIAlertAction(title: L("cancel_download"), style: .destructive) { _ in
        Storage.shared().cancelDownloadNode(id)
      })
    case .error:
      prompt.addAction(UIAlertAction(title: L("downloader_retry"), style: .default) { _ in
        Storage.shared().retryDownloadNode(withAlerts: id)
      })
    default: break
    }
    if !root && node.downloadedMwmCount > 0 &&
      [.onDisk, .onDiskOutOfDate, .partly, .error].contains(node.nodeStatus) {
      prompt.addAction(UIAlertAction(title: L("downloader_delete_map"), style: .destructive) { [weak self] _ in
        let confirm = UIAlertController(title: node.nodeName, message: L("downloader_delete_map_dialog"),
                                        preferredStyle: .alert)
        confirm.addAction(UIAlertAction(title: L("cancel"), style: .cancel))
        confirm.addAction(UIAlertAction(title: L("downloader_delete_map"), style: .destructive) { _ in
          Storage.shared().deleteNode(id)
        })
        self?.present(confirm, animated: true)
      })
    }
    prompt.addAction(UIAlertAction(title: L("cancel"), style: .cancel))
    present(prompt, animated: true)
  }

  func processCountryEvent(_ countryId: String) {
    guard !reloadPending else { return }
    reloadPending = true
    DispatchQueue.main.async { [weak self] in
      guard let self else { return }
      self.reloadPending = false
      if self.viewIfLoaded?.window != nil { self.reload() }
    }
  }

  func processCountry(_ countryId: String, progress: StorageProgress) {
    let total = progress.mwmTotal + progress.twmTotal
    guard total > 0 else { return }
    let percent = Int(100 * Double(progress.mwmDownloaded + progress.twmDownloaded) / Double(total))
    for cell in tableView.visibleCells where cell.accessibilityIdentifier == countryId {
      guard var content = cell.contentConfiguration as? UIListContentConfiguration else { continue }
      content.secondaryText = L("downloader_loading_ios") + " · \(percent) %"
      cell.contentConfiguration = content
    }
  }

  func searchBar(_ searchBar: UISearchBar, textDidChange searchText: String) {
    searchID = UUID()
    let query = searchText.trimmingCharacters(in: .whitespacesAndNewlines)
    guard !query.isEmpty else {
      matches = nil
      reload()
      return
    }
    // Keep the table's results immutable between reloads, even during incremental searches.
    let locale = searchBar.textInputMode?.primaryLanguage ?? ""
    FrameworkHelper.search(inDownloader: query, inputLocale: locale) { [weak self, searchID] results, finished in
      guard let self, self.searchID == searchID, finished || !results.isEmpty else { return }
      self.matches = results
      self.reload()
    }
  }

  func searchBarSearchButtonClicked(_ searchBar: UISearchBar) {
    searchBar.resignFirstResponder()
  }
}
