#if DEBUG
import UIKit
import CoreLocation

/// Visual playback of a saved track, isolated from Core Location and the CarPlay navigation session.
final class DirtRoamPreview: DirtRoamPage {
  private let panel = UIView()
  private let mapHost = UIView()
  private let play = UIButton(type: .system)
  private let speed = UIButton(type: .system)
  private let frameButton = UIButton(type: .system)
  private let imageryButton = UIButton(type: .system)
  private let stopsButton = UIButton(type: .system)
  private let slider = UISlider()
  private let nextLabel = UILabel()
  private let nextBadge = UIImageView()
  private let nextName = UILabel()
  private let nextReport = UILabel()
  private var displayedStopID: UInt64?
  private var hasReports = false
  private let heightLabel = UILabel()
  private let altitude = UILabel()
  private let progress = UILabel()
  private let source = UILabel()
  private let graph = UIView()
  private let marker = UIView()
  private var profile: [ElevationHeightPoint] = []
  private var terrainTask: Task<Void, Never>?
  private var currentMap: RouteDetailMap?
  private var replay: RouteReplay?
  private var stops: [(point: DirtRoamPoint, distance: Double)] = []
  private var timer: Timer?
  private var lastTime: CFTimeInterval = 0
  private var multiplier = 4
  private var follow = false
  private var meters = 0.0
  private var estimated = false
  var selectedTrackID: MWMTrackID?

  deinit {
    timer?.invalidate()
    terrainTask?.cancel()
  }

  override func viewDidLoad() {
    super.viewDidLoad()
    view.styleName = TrailStyle.native
    view.backgroundColor = TrailStyle.pine
    panel.backgroundColor = TrailStyle.pine
    view.addSubview(panel)
    view.addSubview(mapHost)
    for widget in [play, speed, slider, nextLabel, nextBadge, nextName, nextReport, heightLabel, altitude, progress, source, graph] {
      widget.styleName = TrailStyle.native
      panel.addSubview(widget)
    }
    for label in [nextLabel, nextName, nextReport, heightLabel, altitude, progress, source] {
      label.textColor = TrailStyle.paper
      label.font = .systemFont(ofSize: 14, weight: .semibold)
      label.adjustsFontSizeToFitWidth = true
      label.minimumScaleFactor = 0.75
    }
    nextLabel.textColor = TrailStyle.orange
    nextBadge.contentMode = .scaleAspectFit
    nextBadge.tintColor = TrailStyle.paper
    nextName.font = .systemFont(ofSize: 23, weight: .bold)
    nextName.numberOfLines = 2
    nextReport.font = .monospacedDigitSystemFont(ofSize: 13, weight: .medium)
    nextReport.textColor = .init(white: 0.88, alpha: 1)
    heightLabel.textColor = .lightGray
    progress.font = .monospacedDigitSystemFont(ofSize: 15, weight: .semibold)
    source.textColor = .lightGray
    source.font = .systemFont(ofSize: 12, weight: .medium)
    play.backgroundColor = TrailStyle.orange
    play.tintColor = TrailStyle.pine
    play.layer.cornerRadius = 15
    play.addTarget(self, action: #selector(toggle), for: .touchUpInside)
    speed.backgroundColor = UIColor.white.withAlphaComponent(0.12)
    speed.tintColor = TrailStyle.paper
    speed.layer.cornerRadius = 15
    speed.titleLabel?.font = .systemFont(ofSize: 16, weight: .bold)
    speed.accessibilityLabel = DRL("dirtroam_r_playback_speed")
    speed.showsMenuAsPrimaryAction = true
    updateSpeed()
    slider.minimumTrackTintColor = TrailStyle.orange
    slider.maximumTrackTintColor = .darkGray
    slider.accessibilityLabel = DRL("dirtroam_r_playback_progress")
    slider.addTarget(self, action: #selector(scrub), for: .valueChanged)
    slider.addTarget(self, action: #selector(pause), for: .touchDown)
    marker.backgroundColor = .white
    graph.isUserInteractionEnabled = true
    graph.addGestureRecognizer(UITapGestureRecognizer(target: self, action: #selector(seekGraph(_:))))
    graph.addGestureRecognizer(UIPanGestureRecognizer(target: self, action: #selector(seekGraph(_:))))
    for button in [frameButton, stopsButton, imageryButton] {
      button.styleName = TrailStyle.native
      button.backgroundColor = TrailStyle.pine.withAlphaComponent(0.94)
      button.tintColor = .white
      button.layer.cornerRadius = 14
      mapHost.addSubview(button)
    }
    frameButton.addTarget(self, action: #selector(changeView), for: .touchUpInside)
    imageryButton.addTarget(self, action: #selector(changeImagery), for: .touchUpInside)
    imageryButton.setImage(UIImage(systemName: "globe.americas.fill"), for: .normal)
    imageryButton.setImage(UIImage(systemName: "map.fill"), for: .selected)
    imageryButton.accessibilityLabel = DRL("dirtroam_r_satellite")
    stopsButton.showsMenuAsPrimaryAction = true
    stopsButton.setImage(UIImage(systemName: "flag.fill"), for: .normal)
    NotificationCenter.default.addObserver(self, selector: #selector(pause), name: UIApplication.willResignActiveNotification, object: nil)
    load(selectedTrackID)
  }

  override func viewWillDisappear(_ animated: Bool) {
    super.viewWillDisappear(animated)
    pause()
  }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    let safe = view.safeAreaLayoutGuide.layoutFrame
    let wide = safe.width > safe.height
    let width = min(285, max(219, safe.width * 0.30))
    let height = min(354, safe.height * 0.51)
    let frame = wide ? CGRect(x: safe.minX, y: safe.minY, width: width, height: safe.height)
                     : CGRect(x: safe.minX, y: safe.maxY - height, width: safe.width, height: height)
    panel.frame = frame
    mapHost.frame = wide ? CGRect(x: frame.maxX, y: safe.minY, width: view.bounds.maxX - frame.maxX, height: view.bounds.maxY - safe.minY)
                         : CGRect(x: safe.minX, y: safe.minY, width: safe.width, height: frame.minY - safe.minY)
    currentMap?.frame = mapHost.bounds
    let w = panel.bounds.width, h = panel.bounds.height
    let pad: CGFloat = 16
    let compact = h < 310
    let content = w - 2 * pad
    nextLabel.frame = CGRect(x: pad, y: 9, width: content, height: 19)
    let iconSpace: CGFloat = nextBadge.image == nil ? 0 : 37
    // Reserve space per route so the elevation profile stays still as the next stop changes.
    let nameHeight: CGFloat = compact ? 27 : 52
    let reportHeight: CGFloat = hasReports ? 20 : 0
    nextName.numberOfLines = compact ? 1 : 2
    nextReport.isHidden = nextReport.text == nil
    nextName.frame = CGRect(x: pad + iconSpace, y: 29, width: content - iconSpace,
                            height: nameHeight + (nextReport.isHidden ? reportHeight : 0))
    nextBadge.frame = CGRect(x: pad, y: nextName.frame.midY - 15, width: 30, height: 30)
    nextReport.frame = CGRect(x: pad, y: 29 + nameHeight, width: content, height: reportHeight)
    let row = nextReport.frame.maxY + 3
    // On short displays keep the report and elevation clear of the playback slider.
    let inline = row + 54 > h - 115
    let labelWidth = inline ? content * 0.55 : content
    heightLabel.frame = CGRect(x: pad, y: row, width: labelWidth, height: inline ? 24 : 17)
    altitude.textAlignment = inline ? .right : .left
    altitude.font = .monospacedDigitSystemFont(ofSize: inline ? 19 : 31, weight: .bold)
    altitude.frame = inline ? CGRect(x: pad + labelWidth, y: row, width: content - labelWidth, height: 24)
                            : CGRect(x: pad, y: row + 17, width: content, height: 37)
    let plotTop = altitude.frame.maxY + 1
    graph.frame = CGRect(x: 0, y: plotTop, width: w, height: max(0, h - 112 - plotTop))
    graph.isHidden = graph.bounds.height < 38 || profile.isEmpty
    if let plot = graph.subviews.first { plot.frame = graph.bounds }
    marker.frame = CGRect(x: pad + content * CGFloat(slider.value), y: 5, width: 2, height: max(0, graph.bounds.height - 10))
    progress.frame = CGRect(x: pad, y: h - 115, width: content, height: 20)
    slider.frame = CGRect(x: pad, y: h - 95, width: content, height: 41)
    play.frame = CGRect(x: pad, y: h - 54, width: 54, height: 44)
    speed.frame = CGRect(x: play.frame.maxX + 8, y: h - 54, width: 49, height: 44)
    source.frame = CGRect(x: speed.frame.maxX + 9, y: h - 54, width: max(0, w - speed.frame.maxX - pad - 9), height: 44)
    source.numberOfLines = 2
    frameButton.frame = CGRect(x: safe.maxX - mapHost.frame.minX - 58, y: 12, width: 46, height: 46)
    stopsButton.frame = frameButton.frame.offsetBy(dx: 0, dy: 54)
    imageryButton.frame = stopsButton.frame.offsetBy(dx: 0, dy: 54)
  }

  private func load(_ selected: MWMTrackID?) {
    pause()
    terrainTask?.cancel()
    let manager = BookmarksManager.shared()
    let tracks = manager.sortedUserCategories().flatMap { $0.tracks }
    guard let track = tracks.first(where: { $0.trackId == selected }) ?? tracks.first else {
      title = DRL("dirtroam_r_preview")
      nextName.text = DRL("dirtroam_r_preview_import")
      [slider, play, speed, stopsButton, frameButton, imageryButton].forEach { $0.isHidden = true }
      return
    }
    let id = track.trackId
    let lines = MWMRouter.dirtRouteLines(id)
    let name = track.trackName.isEmpty ? DRL("dirtroam_r_untitled") : track.trackName
    let chooser = tracks.map { candidate in
      UIAction(title: candidate.trackName, state: candidate.trackId == id ? .on : .off) { [weak self] _ in
        self?.load(candidate.trackId)
      }
    }
    navigationItem.rightBarButtonItem = UIBarButtonItem(image: UIImage(systemName: "list.bullet"),
      menu: UIMenu(title: DRL("dirtroam_r_change_route"), children: chooser))
    navigationItem.rightBarButtonItem?.accessibilityLabel = DRL("dirtroam_r_change_route")
    title = DRL("dirtroam_r_preview_name", name)
    currentMap?.removeFromSuperview()
    currentMap = nil
    replay = nil
    graph.subviews.forEach { $0.removeFromSuperview() }
    profile = []
    meters = 0
    follow = false
    slider.value = 0
    estimated = false
    nextBadge.image = nil
    displayedStopID = nil
    hasReports = false
    nextReport.accessibilityLabel = nil
    [slider, play, speed, stopsButton, frameButton, imageryButton].forEach { $0.isHidden = true }
    [nextLabel, nextName, nextReport, heightLabel, altitude, progress, source].forEach { $0.text = nil }
    guard let route = RouteReplay(lines: lines),
          let map = RouteDetailMap(lines: lines, trackID: id, name: name, replay: true) else {
      nextName.text = DRL("dirtroam_r_track_unavailable")
      return
    }
    [slider, play, speed, stopsButton, frameButton, imageryButton].forEach { $0.isHidden = false }
    replay = route
    currentMap = map
    if imageryButton.isSelected { map.replayImagery(true) }
    mapHost.insertSubview(map, at: 0)
    let group = manager.category(forTrackId: id)
    let ids = group.trackCount == 1 ? Set(group.bookmarks.map(\.bookmarkId))
      : Set((manager.routePointIds(for: id)["owned"] ?? []).map(\.uint64Value))
    stops = DirtRoamPoints.pins(visibleOnly: false).compactMap { point -> (DirtRoamPoint, Double)? in
      guard ids.contains(point.id) else { return nil }
      let location = route.nearest(to: point.coordinate)
      guard location.offset <= 100 else { return nil }
      return (point, location.distance)
    }.sorted { $0.1 < $1.1 }
    let jump = stops.map { spot in
      let subtitle = [station(spot.distance), spot.point.trailSummary].compactMap { $0 }.joined(separator: " · ")
      return UIAction(title: spot.point.name, subtitle: subtitle, image: spot.point.compactBadge) { [weak self] _ in
        self?.seek(to: max(0, spot.distance - 160))
      }
    }
    let start = UIAction(title: DRL("dirtroam_r_start"), image: UIImage(systemName: "location.fill")) { [weak self] _ in self?.seek(to: 0) }
    let end = UIAction(title: DRL("dirtroam_r_end"), image: UIImage(systemName: "flag.checkered")) { [weak self] _ in self?.seek(to: route.length) }
    hasReports = stops.contains { $0.point.trailSummary != nil }
    let menuTitle = hasReports ? DRL("dirtroam_r_reported_conditions") : DRL("dirtroam_r_preview_arrivals")
    stopsButton.menu = UIMenu(title: menuTitle, children: [start] + jump + [end])
    stopsButton.accessibilityLabel = DRL("dirtroam_r_jump_waypoint")
    if let recorded = MWMRouter.trackElevation(id), recorded.points.count > 1 {
      showProfile(recorded.points)
    } else {
      heightLabel.text = DRL("dirtroam_r_finding_elevation")
      terrainTask = Task { [weak self] in
        let data = try? await RouteTerrain.profile(lines)
        guard !Task.isCancelled, let self else { return }
        guard let data else { self.heightLabel.text = DRL("dirtroam_r_no_profile"); return }
        self.estimated = true
        self.showProfile(data.points)
        self.source.text = data.fromTiles ? DRL("dirtroam_r_mapzen_terrain") : DRL("dirtroam_r_local_terrain")
        self.update()
      }
    }
    update()
    view.setNeedsLayout()
  }

  private func showProfile(_ samples: [ElevationHeightPoint]) {
    guard let curve = RoutePlot.profilePath(samples: samples) else { return }
    profile = samples
    let plot = RoutePlot(path: curve, profile: true, description: DRL("dirtroam_r_profile"))
    plot.isUserInteractionEnabled = false
    graph.addSubview(plot)
    graph.addSubview(marker)
    heightLabel.text = estimated ? DRL("dirtroam_r_estimated_altitude") : DRL("dirtroam_r_track_altitude")
    source.text = DRL("dirtroam_r_simulated_position")
    view.setNeedsLayout()
  }

  private func distance(_ meters: Double) -> String { DistanceFormatter.distanceString(fromMeters: meters) }

  private func station(_ meters: Double) -> String {
    let formatted = distance(meters)
    guard meters >= 1000, formatted.hasSuffix("km") else { return formatted }
    return DRL("dirtroam_r_kilometers", String(format: "%.2f", locale: Locale.current, meters / 1000))
  }

  private func estimate(_ fraction: Double) -> Double? {
    guard let last = profile.last else { return nil }
    let target = last.distance * fraction
    var lo = 0, hi = profile.count - 1
    while lo < hi {
      let mid = (lo + hi) / 2
      if profile[mid].distance < target { lo = mid + 1 } else { hi = mid }
    }
    let a = profile[max(0, lo - 1)], b = profile[lo]
    guard b.distance > a.distance else { return b.altitude }
    return a.altitude + (b.altitude - a.altitude) * (target - a.distance) / (b.distance - a.distance)
  }

  private func update(animated: Bool = false) {
    guard let replay else { return }
    let fraction = meters / replay.length
    let current = replay.sample(at: meters)
    currentMap?.replayPosition(current.coordinate, heading: current.heading, follow: follow, animated: animated)
    frameButton.setImage(UIImage(systemName: follow ? "arrow.up.left.and.arrow.down.right" : "location.fill"), for: .normal)
    frameButton.accessibilityLabel = follow ? DRL("dirtroam_r_show_route") : DRL("dirtroam_r_follow_position")
    let stop = stops.first { $0.distance >= meters - 4 }
    let remaining = max(0, (stop?.distance ?? replay.length) - meters)
    let done = meters >= replay.length
    let destination = stop == nil ? DRL("dirtroam_r_arrival") : DRL("dirtroam_r_next")
    nextLabel.text = done ? DRL("dirtroam_r_preview_end") : destination + "  ·  " + distance(remaining)
    let point = done ? nil : stop?.point
    if nextName.text == nil || displayedStopID != point?.id {
      displayedStopID = point?.id
      nextName.text = point?.name ?? DRL("dirtroam_r_destination")
      nextBadge.image = point?.compactBadge
      nextReport.text = point?.trailSummary.map { DRL("dirtroam_r_report", $0) }
      nextReport.accessibilityLabel = point?.mapReportDescription
      view.setNeedsLayout()
    }
    let height = current.altitude ?? estimate(fraction)
    altitude.text = height.map { AltitudeFormatter.altitudeString(fromMeters: $0) } ?? "—"
    progress.text = DRL("dirtroam_r_progress", station(meters), station(replay.length))
    slider.value = Float(fraction)
    slider.accessibilityValue = progress.text
    marker.center.x = 16 + max(0, graph.bounds.width - 32) * CGFloat(fraction)
    if done { pause() }
  }

  private func seek(to value: Double) {
    guard let replay else { return }
    pause()
    meters = max(0, min(value, replay.length))
    follow = true
    update()
  }

  @objc private func scrub() { seek(to: Double(slider.value) * (replay?.length ?? 0)) }

  @objc private func seekGraph(_ gesture: UIGestureRecognizer) {
    let fraction = (gesture.location(in: graph).x - 16) / max(1, graph.bounds.width - 32)
    seek(to: Double(fraction) * (replay?.length ?? 0))
  }

  @objc private func changeImagery() {
    imageryButton.isSelected.toggle()
    imageryButton.accessibilityLabel = imageryButton.isSelected ? DRL("dirtroam_r_map") : DRL("dirtroam_r_satellite")
    currentMap?.replayImagery(imageryButton.isSelected)
  }

  @objc private func changeView() {
    follow.toggle()
    update()
  }

  private func updateSpeed() {
    speed.setTitle("\(multiplier)×", for: .normal)
    speed.menu = UIMenu(title: DRL("dirtroam_r_speed_menu"), children: [1, 4, 10, 25].map { scale in
      UIAction(title: "\(scale)×", state: scale == multiplier ? .on : .off) { [weak self] _ in
        self?.multiplier = scale
        self?.updateSpeed()
      }
    })
  }

  @objc private func pause() {
    timer?.invalidate()
    timer = nil
    play.setImage(UIImage(systemName: "play.fill"), for: .normal)
    play.accessibilityLabel = DRL("dirtroam_r_play")
  }

  @objc private func toggle() {
    guard let replay else { return }
    if timer != nil { pause(); return }
    if meters >= replay.length { meters = 0 }
    follow = true
    lastTime = CACurrentMediaTime()
    play.setImage(UIImage(systemName: "pause.fill"), for: .normal)
    play.accessibilityLabel = DRL("dirtroam_r_pause")
    update()
    timer = Timer.scheduledTimer(withTimeInterval: 0.1, repeats: true) { [weak self] _ in
      guard let self else { return }
      let now = CACurrentMediaTime()
      self.meters = min(replay.length, self.meters + min(now - self.lastTime, 0.5) * 5 * Double(self.multiplier))
      self.lastTime = now
      self.update(animated: true)
    }
  }
}
#endif
