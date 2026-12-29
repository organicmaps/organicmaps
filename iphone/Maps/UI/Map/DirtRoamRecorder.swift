import UIKit
import CoreApi

/// Only the recorder owns the session. Dismissing this sheet always leaves it intact.
final class DirtRoamRecorder: DirtRoamPage, UISheetPresentationControllerDelegate {
  private struct Saved {
    let id: MWMTrackID?
    let name: String
    let info: TrackInfo
    let elapsed: String
  }

  private static let compact = UISheetPresentationController.Detent.Identifier("DirtRoam.recorder")
  private let recorder = TrackRecordingManager.shared
  private weak var host: UIViewController?
  private let scroll = UIScrollView()
  private let stack = UIStackView()
  private let gps = RouteStyle.label("", .subheadline, secondary: true)
  private let distance = RouteStyle.label("", .title2)
  private let duration = RouteStyle.label("", .title2)
  private let speed = RouteStyle.label("", .headline)
  private let altitude = RouteStyle.label("", .headline)
  private let ascent = RouteStyle.label("", .headline)
  private let descent = RouteStyle.label("", .headline)
  private let details = UIStackView()
  private let profile = UIStackView()
  private let hint = RouteStyle.label("", .subheadline, secondary: true)
  private var collapsedDetent = UISheetPresentationController.Detent.Identifier.medium
  private var toggle: UIButton?
  private var timer: Timer?
  private var mode: Mode?
  private var saving = false
  private var saved: Saved?
  private var profileDirty = true
  private var lastPlot = Date.distantPast

  private enum Mode {
    case ready, recording, paused
  }

  static func presentCard(from host: UIViewController) {
    guard host.presentedViewController == nil else { return }
    let card = DirtRoamRecorder()
    card.host = host
    card.modalPresentationStyle = .pageSheet
    if let sheet = card.sheetPresentationController {
      sheet.delegate = card
      sheet.prefersGrabberVisible = true
      sheet.preferredCornerRadius = 28
      sheet.prefersEdgeAttachedInCompactHeight = true
      sheet.prefersScrollingExpandsWhenScrolledToEdge = true
      if #available(iOS 16.0, *), !host.traitCollection.preferredContentSizeCategory.isAccessibilityCategory {
        let compact = UISheetPresentationController.Detent.custom(identifier: Self.compact) { context in
          min(context.maximumDetentValue, 226)
        }
        card.collapsedDetent = Self.compact
        sheet.detents = [compact, .large()]
        sheet.selectedDetentIdentifier = Self.compact
        sheet.largestUndimmedDetentIdentifier = Self.compact
      } else {
        sheet.detents = [.medium(), .large()]
        sheet.selectedDetentIdentifier = .medium
        sheet.largestUndimmedDetentIdentifier = .medium
      }
    }
    host.present(card, animated: true)
  }

  override func viewDidLoad() {
    super.viewDidLoad()
    view.styleName = TrailStyle.native
    view.backgroundColor = TrailStyle.bg
    scroll.translatesAutoresizingMaskIntoConstraints = false
    view.addSubview(scroll)
    stack.axis = .vertical
    stack.spacing = 14
    stack.translatesAutoresizingMaskIntoConstraints = false
    scroll.addSubview(stack)
    let safe = view.safeAreaLayoutGuide
    let content = scroll.contentLayoutGuide
    NSLayoutConstraint.activate([
      scroll.topAnchor.constraint(equalTo: safe.topAnchor),
      scroll.leadingAnchor.constraint(equalTo: safe.leadingAnchor),
      scroll.trailingAnchor.constraint(equalTo: safe.trailingAnchor),
      scroll.bottomAnchor.constraint(equalTo: view.bottomAnchor),
      stack.topAnchor.constraint(equalTo: content.topAnchor, constant: saved == nil ? 22 : 12),
      stack.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 18),
      stack.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -18),
      stack.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -16),
      stack.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor, constant: -36)
    ])

    if let saved {
      showSummary(saved)
      return
    }
    details.axis = .vertical
    details.spacing = 14
    profile.axis = .vertical
    recorder.addObserver(self) { [weak self] state, info, _ in
      guard let self, !saving else { return }
      let next: Mode = state == .active ? (recorder.isPaused ? .paused : .recording) : .ready
      if mode != next { showControls(next) }
      distance.text = info.distance
      ascent.text = info.hasElevationInfo ? info.ascent : "—"
      descent.text = info.hasElevationInfo ? info.descent : "—"
      profileDirty = true
      updateReadings()
    }
  }

  deinit {
    recorder.removeObserver(self)
    timer?.invalidate()
  }

  override func viewWillAppear(_ animated: Bool) {
    super.viewWillAppear(animated)
    if let saved {
      // A user may delete the track from its detail page before returning here.
      if let id = saved.id, !BookmarksManager.shared().hasTrack(id) {
        stack.arrangedSubviews.forEach { $0.removeFromSuperview() }
        stack.addArrangedSubview(RouteStyle.label(DRL("dirtroam_r_recording_removed"), .body))
        addMapButton()
      }
      return
    }
    timer?.invalidate()
    timer = Timer.scheduledTimer(withTimeInterval: 1, repeats: true) { [weak self] _ in self?.updateReadings() }
    updateReadings()
  }

  override func viewDidDisappear(_ animated: Bool) {
    super.viewDidDisappear(animated)
    timer?.invalidate()
    timer = nil
  }

  private var expanded: Bool { sheetPresentationController?.selectedDetentIdentifier == .large }

  func sheetPresentationControllerDidChangeSelectedDetentIdentifier(_ sheetPresentationController: UISheetPresentationController) {
    updateDetails()
  }

  private func updateDetails() {
    details.isHidden = !expanded
    toggle?.configuration?.title = expanded ? DRL("dirtroam_r_fewer_details") : DRL("dirtroam_r_more_details")
    toggle?.configuration?.image = UIImage(systemName: expanded ? "chevron.down" : "chevron.up")
    if expanded { updateReadings() }
  }

  private func toggleDetails() {
    guard let sheet = sheetPresentationController else { return }
    let destination = expanded ? collapsedDetent : .large
    sheet.animateChanges {
      sheet.selectedDetentIdentifier = destination
      self.updateDetails()
    }
  }

  private func updateReadings() {
    let fix = CarPlayLocation.reliableFix(LocationManager.lastLocation())
    if LocationManager.isLocationProhibited() {
      gps.text = DRL("dirtroam_r_location_off")
    } else if let fix {
      gps.text = DRL("dirtroam_r_gps_accuracy", String(Int(ceil(fix.horizontalAccuracy))))
    } else {
      gps.text = DRL("dirtroam_r_finding_gps")
    }
    guard recorder.isActive() else { return }
    duration.text = recorder.elapsedText
    guard !details.isHidden else { return }
    altitude.text = CarPlayLocation.altitude(fix).map { AltitudeFormatter.altitudeString(fromMeters: $0) } ?? "—"
    if let value = fix?.speed, value.isFinite, value >= 0 {
      let measure = Measure(asSpeed: value)
      speed.text = "\(measure.valueAsString) \(measure.unit)"
    } else {
      speed.text = "—"
    }
    // Elevation extraction copies the whole track. Only do it for a visible, changed profile.
    guard profileDirty, -lastPlot.timeIntervalSinceNow >= 3 else { return }
    lastPlot = Date()
    profileDirty = false
    profile.arrangedSubviews.forEach { $0.removeFromSuperview() }
    if recorder.trackRecordingInfo.hasElevationInfo, let data = recorder.trackRecordingElevationProfileData,
       let path = RoutePlot.profilePath(data) {
      profile.addArrangedSubview(RoutePlot(path: path, profile: true, description: DRL("dirtroam_r_profile")))
    } else {
      profile.addArrangedSubview(RouteStyle.label(DRL("dirtroam_r_no_elevation"), .subheadline, secondary: true))
    }
  }

  private func header(_ text: String) -> UIStackView {
    let name = RouteStyle.label(text, .headline)
    name.accessibilityTraits = .header
    let labels = UIStackView(arrangedSubviews: [name, gps])
    labels.axis = .vertical
    labels.spacing = 3
    let close = UIButton(type: .system)
    close.styleName = TrailStyle.native
    close.setImage(UIImage(systemName: "xmark.circle.fill"), for: .normal)
    close.setPreferredSymbolConfiguration(.init(pointSize: 28), forImageIn: .normal)
    close.tintColor = RouteStyle.muted
    close.accessibilityLabel = DRL("dirtroam_r_close")
    close.widthAnchor.constraint(equalToConstant: 44).isActive = true
    close.heightAnchor.constraint(equalToConstant: 44).isActive = true
    close.addAction(UIAction { [weak self] _ in self?.dismiss(animated: true) }, for: .touchUpInside)
    let row = UIStackView(arrangedSubviews: [labels, close])
    row.alignment = .center
    row.spacing = 8
    return row
  }

  private func metrics(_ values: [(UILabel, String)]) -> UIStackView {
    let row = UIStackView()
    row.axis = traitCollection.preferredContentSizeCategory.isAccessibilityCategory ? .vertical : .horizontal
    row.distribution = .fillEqually
    row.spacing = 8
    for (label, caption) in values {
      label.font = UIFontMetrics(forTextStyle: .headline)
        .scaledFont(for: .monospacedDigitSystemFont(ofSize: label === duration || label === distance ? 22 : 19,
                                                    weight: .semibold))
      label.numberOfLines = 1
      label.adjustsFontSizeToFitWidth = true
      label.minimumScaleFactor = 0.65
      let group = UIStackView(arrangedSubviews: [RouteStyle.label(caption, .caption1, secondary: true), label])
      group.axis = .vertical
      group.spacing = 3
      group.shouldGroupAccessibilityChildren = true
      row.addArrangedSubview(group)
    }
    return row
  }

  private func showControls(_ next: Mode) {
    mode = next
    stack.arrangedSubviews.forEach { $0.removeFromSuperview() }
    details.arrangedSubviews.forEach { $0.removeFromSuperview() }
    toggle = nil
    if next == .ready {
      stack.addArrangedSubview(header(DRL("dirtroam_r_record_track")))
      let car = UIImageView(image: DirtRoamVehicles.illustration)
      car.contentMode = .scaleAspectFit
      car.widthAnchor.constraint(equalToConstant: 94).isActive = true
      car.heightAnchor.constraint(equalToConstant: 48).isActive = true
      let vehicle = UIStackView(arrangedSubviews: [car, RouteStyle.label(TrailStyle.vehicle, .headline)])
      vehicle.alignment = .center
      vehicle.spacing = 14
      stack.addArrangedSubview(vehicle)
      let start = RouteStyle.button(DRL("dirtroam_r_start_recording"), symbol: "record.circle", primary: true)
      start.addAction(UIAction { [weak self] _ in self?.start() }, for: .touchUpInside)
      stack.addArrangedSubview(start)
      hint.text = DRL("dirtroam_r_recording_hint")
      details.addArrangedSubview(hint)
    } else {
      let paused = next == .paused
      stack.addArrangedSubview(header(paused ? DRL("dirtroam_r_paused") : DRL("dirtroam_r_recording")))
      let pause = RouteStyle.button("", symbol: paused ? "play.fill" : "pause.fill", primary: true)
      pause.accessibilityLabel = paused ? DRL("dirtroam_r_resume_recording") : DRL("dirtroam_r_pause_recording")
      pause.configuration?.imagePadding = 0
      pause.widthAnchor.constraint(equalToConstant: 56).isActive = true
      pause.addAction(UIAction { [weak self] _ in self?.recorder.togglePause() }, for: .touchUpInside)
      let data = metrics([(duration, DRL("dirtroam_r_time")), (distance, DRL("dirtroam_r_distance"))])
      let row = UIStackView(arrangedSubviews: [data, pause])
      row.alignment = .center
      row.spacing = 8
      stack.addArrangedSubview(row)
      let more = RouteStyle.button(DRL("dirtroam_r_more_details"), symbol: "chevron.up")
      more.addAction(UIAction { [weak self] _ in self?.toggleDetails() }, for: .touchUpInside)
      toggle = more
      let stop = RouteStyle.button(DRL("dirtroam_r_finish"), symbol: "stop.fill", primary: paused)
      stop.addAction(UIAction { [weak self] _ in self?.confirmSave() }, for: .touchUpInside)
      let actions = UIStackView(arrangedSubviews: [more, stop])
      actions.axis = traitCollection.preferredContentSizeCategory.isAccessibilityCategory ? .vertical : .horizontal
      actions.distribution = .fillEqually
      actions.spacing = 10
      stack.addArrangedSubview(actions)
      details.addArrangedSubview(metrics([(speed, DRL("dirtroam_r_current_speed")), (altitude, DRL("dirtroam_r_current_altitude"))]))
      details.addArrangedSubview(metrics([(ascent, DRL("dirtroam_r_ascent")), (descent, DRL("dirtroam_r_descent"))]))
      details.addArrangedSubview(RouteStyle.label(DRL("dirtroam_r_profile"), .headline))
      details.addArrangedSubview(profile)
      details.addArrangedSubview(RouteStyle.label(TrailStyle.vehicle, .body, secondary: true))
      lastPlot = .distantPast
      profileDirty = true
    }
    stack.addArrangedSubview(details)
    updateDetails()
  }

  private func start() {
    guard !recorder.isActive() else { return }
    if !LocationManager.isStarted() { LocationManager.start() }
    recorder.start { [weak self] result in
      if case .failure = result {
        self?.showHint(DRL("dirtroam_r_grant_location"))
      }
    }
  }

  private func showHint(_ message: String) {
    hint.text = message
    if !expanded { toggleDetails() }
  }

  private func confirmSave() {
    guard recorder.isActive(), !saving else { return }
    let prompt = UIAlertController(title: DRL("dirtroam_r_finish_recording"),
                                   message: DRL("dirtroam_r_required_fixes"),
                                   preferredStyle: .alert)
    let name = DRL("dirtroam_r_default_recording_name", DateFormatter.localizedString(from: Date(), dateStyle: .medium, timeStyle: .short))
    prompt.addTextField { field in
      field.placeholder = name
      field.autocapitalizationType = .sentences
      field.accessibilityLabel = DRL("dirtroam_r_route_name")
    }
    prompt.addAction(UIAlertAction(title: DRL("dirtroam_r_cancel"), style: .cancel))
    prompt.addAction(UIAlertAction(title: DRL("dirtroam_r_save"), style: .default) { [weak self, weak prompt] _ in
      let value = prompt?.textFields?.first?.text?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
      self?.save(name: value.isEmpty ? name : String(value.prefix(160)))
    })
    present(prompt, animated: true)
  }

  private func trackIDs() -> Set<MWMTrackID> {
    let manager = BookmarksManager.shared()
    return Set(manager.sortedUserCategories().flatMap { manager.trackIds(forCategory: $0.categoryId).map(\.uint64Value) })
  }

  private func save(name: String) {
    guard recorder.isActive(), !saving else { return }
    saving = true
    // The save API clears live statistics and returns no track ID.
    let before = trackIDs()
    let live = recorder.trackRecordingInfo
    let elapsed = recorder.elapsedText
    recorder.stopAndSave(withName: name) { [weak self] result in
      guard let self else { return }
      saving = false
      switch result {
      case .trackIsEmpty:
        showControls(.ready)
        showHint(DRL("dirtroam_r_insufficient_fixes"))
      case .success:
        let added = trackIDs().subtracting(before)
        let id = added.count == 1 ? added.first : nil
        if !MWMRouter.isOnRoute() { MapViewController.shared()?.dismissPlacePage() }
        let info = id.flatMap { MWMRouter.trackStatistics($0) } ?? live
        let page = DirtRoamRecorder()
        page.saved = Saved(id: id, name: name, info: info, elapsed: elapsed)
        let navigation = host?.navigationController
        dismiss(animated: true) { [weak navigation] in navigation?.pushViewController(page, animated: true) }
      }
    }
  }

  private func addMapButton() {
    let map = RouteStyle.button(DRL("dirtroam_r_back_to_map"), symbol: "map")
    map.addAction(UIAction { [weak self] _ in self?.returnToDirtRoamMap() }, for: .touchUpInside)
    stack.addArrangedSubview(map)
  }

  private func showSummary(_ saved: Saved) {
    title = DRL("dirtroam_r_summary")
    let info = saved.info
    stack.addArrangedSubview(RouteStyle.label(DRL("dirtroam_r_saved"), .subheadline, secondary: true))
    stack.addArrangedSubview(RouteStyle.label(saved.name, .title2))
    let id = saved.id.flatMap { BookmarksManager.shared().hasTrack($0) ? $0 : nil }
    if let id, let path = MWMRouter.trackOutline(id, size: RoutePlot.plotSize) {
      stack.addArrangedSubview(RoutePlot(path: path, profile: false, description: DRL("dirtroam_r_recorded_track")))
    }
    stack.addArrangedSubview(RouteStyle.metrics([(DRL("dirtroam_r_distance"), info.distance), (DRL("dirtroam_r_active_time"), saved.elapsed)]))
    if info.hasElevationInfo {
      stack.addArrangedSubview(RouteStyle.metrics([(DRL("dirtroam_r_ascent"), info.ascent), (DRL("dirtroam_r_descent"), info.descent)]))
      if let id, let data = MWMRouter.trackElevation(id), let path = RoutePlot.profilePath(data) {
        stack.addArrangedSubview(RouteStyle.label(DRL("dirtroam_r_profile"), .headline))
        stack.addArrangedSubview(RoutePlot(path: path, profile: true, description: DRL("dirtroam_r_profile")))
      }
      stack.addArrangedSubview(RouteStyle.metrics([
        (DRL("dirtroam_r_min_altitude"), info.minElevation), (DRL("dirtroam_r_max_altitude"), info.maxElevation)
      ]))
    }
    if let id {
      let button = RouteStyle.button(DRL("dirtroam_r_show_details"), symbol: "chart.xyaxis.line", primary: true)
      button.addAction(UIAction { [weak self] _ in
        let manager = BookmarksManager.shared()
        guard manager.hasTrack(id) else { return }
        let track = manager.track(withId: id)
        self?.navigationController?.pushViewController(DirtRoamRoutes(track: track), animated: true)
      }, for: .touchUpInside)
      stack.addArrangedSubview(button)
    } else {
      let routes = RouteStyle.button(DRL("dirtroam_r_library"), symbol: "map", primary: true)
      routes.addAction(UIAction { [weak self] _ in
        self?.navigationController?.pushViewController(DirtRoamRoutes(), animated: true)
      }, for: .touchUpInside)
      stack.addArrangedSubview(routes)
    }
    addMapButton()
  }
}
