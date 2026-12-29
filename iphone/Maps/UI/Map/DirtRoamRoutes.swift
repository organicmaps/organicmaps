import MapKit
import UIKit

/// The library and CarPlay share the same bookmarks database. A route card can also open a detail directly.
@objc(DirtRoamRoutes)
final class DirtRoamRoutes: DirtRoamPage {
  private struct Entry {
    let track: Track
    let pointCount: Int
    let groupTitle: String
    let shared: Bool
    let visible: Bool
  }

  private let selectedTrack: Track?
  private let manager = BookmarksManager.shared()
  private let table = UITableView(frame: .zero, style: .plain)
  private let status = RouteStyle.label("", .subheadline, secondary: true)
  private let importButton = RouteStyle.button(DRL("dirtroam_r_import_gpx"), symbol: "square.and.arrow.down", primary: true)
  private let createButton = RouteStyle.button(DRL("dirtroam_r_create"), symbol: "plus")
  private let libraryActions = UIStackView()
  private let libraryHeader = UIStackView()
  private let libraryFooter = UIStackView()
  private let emptyState = UIStackView()
  private let previews = NSCache<NSNumber, UIImage>()
  private var entries: [Entry] = []
  private var detailPointButton: UIButton?
  private let waypointCount = RouteStyle.label("—", .title3)
  private let ascentValue = RouteStyle.label("—", .title3)
  private let descentValue = RouteStyle.label("", .footnote, secondary: true)
  private weak var detailMap: RouteDetailMap?
  private var terrainTask: Task<Void, Never>?
  private var priorIDs: Set<MWMTrackID>?
  private var reloadScheduled = false
  private var initiallyLoading = true

  init(track: Track? = nil) {
    selectedTrack = track
    super.init(nibName: nil, bundle: nil)
  }

  @available(*, unavailable)
  required init?(coder: NSCoder) { fatalError() }

  override func viewDidLoad() {
    super.viewDidLoad()
    view.styleName = TrailStyle.native
    view.backgroundColor = TrailStyle.bg
    navigationItem.largeTitleDisplayMode = .never
    navigationItem.backButtonDisplayMode = .minimal
    if let selectedTrack {
      navigationItem.configureDirtRoamRoot(title: DRL("dirtroam_r_details"))
      let close = UIBarButtonItem(systemItem: .close, primaryAction: UIAction { [weak self] _ in
        self?.navigationController?.popViewController(animated: true)
      })
      close.accessibilityLabel = DRL("dirtroam_r_close_details")
      #if DEBUG
      let playback = UIBarButtonItem(image: UIImage(systemName: "play.circle"), primaryAction: UIAction { [weak self] _ in
        let preview = DirtRoamPreview()
        preview.selectedTrackID = selectedTrack.trackId
        self?.navigationController?.pushViewController(preview, animated: true)
      })
      playback.accessibilityLabel = DRL("dirtroam_r_preview_route")
      navigationItem.rightBarButtonItems = [close, UIBarButtonItem(customView: menuButton(selectedTrack)), playback]
      #else
      navigationItem.rightBarButtonItems = [close, UIBarButtonItem(customView: menuButton(selectedTrack))]
      #endif
      showDetail(selectedTrack)
    } else {
      title = DRL("dirtroam_r_library")
      configureLibrary()
      DirtRoamTabs.attach(to: self, selected: .routes)
      manager.add(self)
      refreshLibrary()
    }
  }

  deinit {
    terrainTask?.cancel()
    if selectedTrack == nil { manager.remove(self) }
  }

  override func viewDidAppear(_ animated: Bool) {
    super.viewDidAppear(animated)
    view.backgroundColor = TrailStyle.bg
    if let selectedTrack, manager.hasTrack(selectedTrack.trackId) {
      configurePoints(detailPointButton, track: selectedTrack)
      detailMap?.refreshWaypoints(for: selectedTrack.trackId)
    } else if selectedTrack == nil {
      table.styleName = TrailStyle.native
      table.backgroundColor = TrailStyle.bg
      table.backgroundView?.backgroundColor = TrailStyle.bg
      table.visibleCells.forEach(styleRow)
    }
  }

  private func configureLibrary() {
    previews.countLimit = 30
    previews.totalCostLimit = 32 * 1024 * 1024
    navigationItem.configureDirtRoamRoot(title: DRL("dirtroam_r_library"))
    importButton.addTarget(self, action: #selector(pickFile), for: .touchUpInside)
    createButton.addTarget(self, action: #selector(createRoute), for: .touchUpInside)
    createButton.configuration?.baseBackgroundColor = RouteStyle.surface
    for button in [importButton, createButton] {
      button.configuration?.titleTextAttributesTransformer = UIConfigurationTextAttributesTransformer { attributes in
        var style = attributes
        style.font = UIFontMetrics(forTextStyle: .body).scaledFont(for: .systemFont(ofSize: 16, weight: .semibold))
        return style
      }
    }
    libraryActions.spacing = 10
    libraryActions.addArrangedSubview(importButton)
    libraryActions.addArrangedSubview(createButton)
    createButton.setContentHuggingPriority(.defaultHigh, for: .horizontal)
    status.textAlignment = .center
    status.isHidden = true
    table.styleName = TrailStyle.native
    table.translatesAutoresizingMaskIntoConstraints = false
    table.backgroundColor = TrailStyle.bg
    table.rowHeight = UITableView.automaticDimension
    table.estimatedRowHeight = 280
    table.backgroundView = UIView()
    table.backgroundView?.backgroundColor = TrailStyle.bg
    table.separatorStyle = .none
    table.contentInsetAdjustmentBehavior = .never
    table.sectionHeaderTopPadding = 0
    table.sectionHeaderHeight = 0
    table.sectionFooterHeight = 0
    table.dataSource = self
    table.delegate = self
    table.register(RouteRow.self, forCellReuseIdentifier: "DirtRoamRoute")
    view.addSubview(table)

    let image = UIImageView(image: UIImage(systemName: "map", withConfiguration: UIImage.SymbolConfiguration(pointSize: 35)))
    image.tintColor = TrailStyle.accent
    image.contentMode = .center
    let empty = RouteStyle.label(DRL("dirtroam_r_empty"), .title2)
    let hint = RouteStyle.label(DRL("dirtroam_r_empty_hint"), .body, secondary: true)
    hint.textAlignment = .center
    empty.textAlignment = .center
    emptyState.axis = .vertical
    emptyState.spacing = 12
    emptyState.isHidden = true
    emptyState.isLayoutMarginsRelativeArrangement = true
    emptyState.directionalLayoutMargins = .init(top: 28, leading: 10, bottom: 20, trailing: 10)
    [image, empty, hint].forEach { emptyState.addArrangedSubview($0) }

    let offline = RouteStyle.button(DRL("dirtroam_r_offline_maps"), symbol: "arrow.down.circle")
    offline.configuration?.baseBackgroundColor = TrailStyle.pageIcon.withAlphaComponent(0.07)
    offline.configuration?.baseForegroundColor = TrailStyle.pageInk
    offline.addAction(UIAction { [weak self] _ in
      self?.navigationController?.pushViewController(OfflineMaps(source: DownloadedMapsDataSource()), animated: true)
    }, for: .touchUpInside)
    for stack in [libraryHeader, libraryFooter] {
      stack.axis = .vertical
      stack.spacing = 14
      stack.isLayoutMarginsRelativeArrangement = true
      stack.directionalLayoutMargins = .init(top: 12, leading: 20, bottom: 14, trailing: 20)
    }
    [libraryActions, status, emptyState].forEach { libraryHeader.addArrangedSubview($0) }
    libraryFooter.addArrangedSubview(offline)
    // Install the header and footer after measuring them at the table's actual width.
    // UIKit would otherwise add required zero-size constraints to both stacks.

    let safe = view.safeAreaLayoutGuide
    let fullWidth = table.widthAnchor.constraint(equalTo: safe.widthAnchor)
    fullWidth.priority = .defaultHigh
    NSLayoutConstraint.activate([
      table.centerXAnchor.constraint(equalTo: safe.centerXAnchor),
      table.widthAnchor.constraint(lessThanOrEqualToConstant: 680),
      fullWidth,
      table.topAnchor.constraint(equalTo: safe.topAnchor),
      table.bottomAnchor.constraint(equalTo: safe.bottomAnchor)
    ])
  }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    guard selectedTrack == nil, table.bounds.width > 0 else { return }
    let width = table.bounds.width
    let stacked = traitCollection.preferredContentSizeCategory > .extraLarge || width < 338
    libraryActions.axis = stacked ? .vertical : .horizontal
    for stack in [libraryHeader, libraryFooter] {
      let target = CGSize(width: width, height: UIView.layoutFittingCompressedSize.height)
      let height = stack.systemLayoutSizeFitting(target, withHorizontalFittingPriority: .required,
                                                verticalFittingPriority: .fittingSizeLevel).height.rounded(.up)
      guard stack.frame.height != height || stack.frame.width != width else { continue }
      stack.frame.size = CGSize(width: width, height: height)
      if stack === libraryHeader { table.tableHeaderView = stack }
      else { table.tableFooterView = stack }
    }
  }

  @objc private func createRoute() {
    guard priorIDs == nil else { return }
    returnToDirtRoamMap {
      NotificationCenter.default.post(name: .init("DirtRoam.action"), object: "plan")
    }
  }

  @objc private func pickFile() {
    guard priorIDs == nil else { return }
    // The shared picker uses UIDocumentPickerViewController(asCopy: true), including iCloud files.
    DocumentPicker.shared.present(from: self, fileTypes: [.gpx]) { [weak self] urls in
      guard let self, let url = urls.first else { return }
      priorIDs = Set(entries.map { $0.track.trackId })
      importButton.isEnabled = false
      createButton.isEnabled = false
      status.isHidden = false
      status.text = DRL("dirtroam_r_importing")
      emptyState.isHidden = true
      view.setNeedsLayout()
      manager.loadBookmarkFile(url)
    }
  }

  private func refreshLibrary(finished: Bool = false) {
    guard manager.areBookmarksLoaded() else {
      importButton.isEnabled = false
      status.text = DRL("dirtroam_r_loading")
      status.isHidden = false
      view.setNeedsLayout()
      return
    }
    entries = manager.sortedUserCategories().flatMap { group in
      let count = group.bookmarksCount
      let visible = group.isVisible
      let shared = group.trackCount > 1
      let groupTitle = group.title
      return group.tracks.map { Entry(track: $0, pointCount: count, groupTitle: groupTitle, shared: shared,
                                      visible: visible && $0.isVisible) }
    }
    if finished, let priorIDs {
      let added = entries.filter { !priorIDs.contains($0.track.trackId) }
      self.priorIDs = nil
      status.text = added.isEmpty ? DRL("dirtroam_r_nothing_added") : nil
      if added.count == 1, let route = added.first, navigationController?.topViewController === self {
        openDetail(route.track)
      }
    } else if initiallyLoading, priorIDs == nil {
      status.text = nil
    }
    initiallyLoading = false
    importButton.isEnabled = priorIDs == nil
    status.isHidden = status.text?.isEmpty != false
    createButton.isEnabled = priorIDs == nil
    emptyState.isHidden = !entries.isEmpty || priorIDs != nil
    view.setNeedsLayout()
    table.reloadData()
  }

  private func openDetail(_ track: Track) {
    guard manager.hasTrack(track.trackId) else {
      refreshLibrary()
      return
    }
    navigationController?.pushViewController(DirtRoamRoutes(track: track), animated: true)
  }

  private func showDetail(_ track: Track) {
    let scroll = UIScrollView()
    scroll.styleName = TrailStyle.native
    scroll.backgroundColor = TrailStyle.bg
    let stack = UIStackView()
    stack.axis = .vertical
    stack.spacing = 12
    scroll.translatesAutoresizingMaskIntoConstraints = false
    stack.translatesAutoresizingMaskIntoConstraints = false
    view.addSubview(scroll)
    scroll.addSubview(stack)
    let safe = view.safeAreaLayoutGuide
    let content = scroll.contentLayoutGuide
    NSLayoutConstraint.activate([
      scroll.topAnchor.constraint(equalTo: safe.topAnchor),
      scroll.leadingAnchor.constraint(equalTo: safe.leadingAnchor),
      scroll.trailingAnchor.constraint(equalTo: safe.trailingAnchor),
      scroll.bottomAnchor.constraint(equalTo: view.bottomAnchor),
      stack.topAnchor.constraint(equalTo: content.topAnchor, constant: 16),
      stack.leadingAnchor.constraint(equalTo: content.leadingAnchor, constant: 20),
      stack.trailingAnchor.constraint(equalTo: content.trailingAnchor, constant: -20),
      stack.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -24),
      stack.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor, constant: -40)
    ])

    let id = track.trackId
    guard manager.hasTrack(id), let stats = MWMRouter.trackStatistics(id) else {
      stack.addArrangedSubview(RouteStyle.label(DRL("dirtroam_r_unavailable"), .headline))
      return
    }
    let name = track.trackName.isEmpty ? DRL("dirtroam_r_untitled") : track.trackName
    let heading = RouteStyle.label(name, .title1)
    heading.font = UIFontMetrics(forTextStyle: .title1).scaledFont(for: .systemFont(ofSize: 27, weight: .bold))
    heading.accessibilityTraits = .header
    heading.textColor = TrailStyle.pageInk
    let routeLines = MWMRouter.dirtRouteLines(id)
    if let overview = RouteDetailMap(lines: routeLines, trackID: id, name: name) {
      detailMap = overview
      stack.addArrangedSubview(overview)
    }
    stack.addArrangedSubview(heading)
    if stats.hasElevationInfo {
      ascentValue.text = stats.ascent
      descentValue.text = "↓ " + stats.descent
      descentValue.accessibilityLabel = DRL("dirtroam_r_descent_value", stats.descent)
    }
    let shared = manager.category(forTrackId: id).trackCount > 1
    let summary = detailMetrics(distance: stats.distance, shared: shared)
    stack.addArrangedSubview(summary)
    let panel = UIStackView()
    panel.axis = .vertical
    panel.spacing = 5
    stack.addArrangedSubview(panel)

    let map = RouteStyle.button(DRL("dirtroam_r_show_on_map"), symbol: "map", primary: true)
    map.addAction(UIAction { [weak self] _ in self?.openTrack(track, reverse: nil) }, for: .touchUpInside)
    let start = RouteStyle.button(DRL("dirtroam_r_start_route"), symbol: "location")
    start.menu = UIMenu(title: DRL("dirtroam_r_choose_direction"), children: [false, true].map { reverse in
      UIAction(title: reverse ? DRL("dirtroam_r_from_end") : DRL("dirtroam_r_from_start"),
               image: UIImage(systemName: reverse ? "arrow.uturn.left" : "arrow.forward")) { [weak self] _ in
        self?.openTrack(track, reverse: reverse)
      }
    })
    start.showsMenuAsPrimaryAction = true
    let points = RouteStyle.button(DRL("dirtroam_r_waypoints"), symbol: "mappin.and.ellipse")
    detailPointButton = points
    configurePoints(points, track: track)
    points.addAction(UIAction { [weak self] _ in self?.showPoints(track) }, for: .touchUpInside)
    for button in [map, start, points] {
      if button !== map {
        button.configuration?.baseBackgroundColor = TrailStyle.pageIcon.withAlphaComponent(0.08)
      }
      button.configuration?.baseForegroundColor = button === map ? TrailStyle.pine : TrailStyle.pageInk
      button.configuration?.titleTextAttributesTransformer = UIConfigurationTextAttributesTransformer { base in
        var text = base
        text.font = UIFont.preferredFont(forTextStyle: .headline)
        return text
      }
      stack.addArrangedSubview(button)
    }
    if let elevation = MWMRouter.trackElevation(id),
       addProfile(elevation.points, low: stats.minElevation, high: stats.maxElevation,
                  gaps: !elevation.segmentDistances.isEmpty, in: panel, scroll: scroll) {
      return
    }
    loadTerrain(routeLines, panel: panel, scroll: scroll)
  }

  private func detailMetrics(distance: String, shared: Bool) -> UIStackView {
    let columns = UIStackView()
    let stacked = traitCollection.preferredContentSizeCategory.isAccessibilityCategory
    columns.axis = stacked ? .vertical : .horizontal
    columns.distribution = .fillEqually
    columns.spacing = 12
    let pointTitle = shared ? DRL("dirtroam_r_in_collection") : DRL("dirtroam_r_waypoints")
    let items = [(RouteStyle.label(distance, .title3), DRL("dirtroam_r_distance")),
                 (ascentValue, DRL("dirtroam_r_ascent")), (waypointCount, pointTitle)]
    for (index, item) in items.enumerated() {
      let (value, title) = item
      value.textColor = TrailStyle.pageInk
      value.font = UIFontMetrics(forTextStyle: .title3).scaledFont(for: .systemFont(ofSize: 22, weight: .bold))
      value.numberOfLines = stacked ? 0 : 1
      value.adjustsFontSizeToFitWidth = !stacked
      value.minimumScaleFactor = 0.65
      let caption = RouteStyle.label(title, .footnote, secondary: true)
      let group = UIStackView(arrangedSubviews: [value, caption])
      group.axis = .vertical
      group.spacing = 2
      if index > 0 && !stacked {
        let line = UIView()
        line.backgroundColor = .separator
        line.translatesAutoresizingMaskIntoConstraints = false
        group.addSubview(line)
        NSLayoutConstraint.activate([
          line.topAnchor.constraint(equalTo: group.topAnchor), line.bottomAnchor.constraint(equalTo: group.bottomAnchor),
          line.leadingAnchor.constraint(equalTo: group.leadingAnchor, constant: -8),
          line.widthAnchor.constraint(equalToConstant: 0.5)
        ])
      }
      columns.addArrangedSubview(group)
    }
    func rule() -> UIView {
      let view = UIView()
      view.backgroundColor = .separator
      view.heightAnchor.constraint(equalToConstant: 0.5).isActive = true
      return view
    }
    let stack = UIStackView(arrangedSubviews: [rule(), columns, rule()])
    stack.axis = .vertical
    stack.spacing = 13
    return stack
  }

  private func addProfile(_ points: [ElevationHeightPoint], low: String, high: String, gaps: Bool,
                          in panel: UIStackView, scroll: UIScrollView) -> Bool {
    let title = RouteStyle.label(DRL("dirtroam_r_profile_heading"), .caption1, secondary: true)
    title.attributedText = NSAttributedString(string: DRL("dirtroam_r_profile_heading"), attributes: [.kern: 1.2])
    title.font = UIFontMetrics(forTextStyle: .caption1).scaledFont(for: .systemFont(ofSize: 12, weight: .bold))
    title.accessibilityTraits = .header
    let hint = RouteStyle.label(DRL("dirtroam_r_profile_hint"),
                                .footnote, secondary: true)
    hint.textAlignment = .right
    hint.isAccessibilityElement = false
    guard let profile = RoutePlot.interactiveProfile(samples: points, in: scroll, reading: hint, onScrub: { [weak self] fraction in
      self?.detailMap?.showPosition(fraction)
    }) else { return false }
    let header = UIStackView(arrangedSubviews: [title, hint])
    header.axis = traitCollection.preferredContentSizeCategory > .large ? .vertical : .horizontal
    header.spacing = 6
    panel.arrangedSubviews.forEach { $0.removeFromSuperview() }
    panel.addArrangedSubview(header)
    panel.addArrangedSubview(profile)
    let minimum = RouteStyle.label(DRL("dirtroam_r_minimum_value", low), .footnote, secondary: true)
    let maximum = RouteStyle.label(DRL("dirtroam_r_maximum_value", high), .footnote, secondary: true)
    maximum.textAlignment = .right
    descentValue.textAlignment = .center
    let range = UIStackView(arrangedSubviews: [minimum, descentValue, maximum])
    range.axis = traitCollection.preferredContentSizeCategory > .extraLarge ? .vertical : .horizontal
    range.spacing = 3
    range.distribution = .fillEqually
    panel.addArrangedSubview(range)
    if gaps { panel.addArrangedSubview(RouteStyle.label(DRL("dirtroam_r_gap"), .footnote, secondary: true)) }
    return true
  }

  private func loadTerrain(_ lines: [[CLLocation]], panel: UIStackView, scroll: UIScrollView) {
    terrainTask?.cancel()
    panel.arrangedSubviews.forEach { $0.removeFromSuperview() }
    let message = RouteStyle.label(DRL("dirtroam_r_calculating_profile"), .subheadline, secondary: true)
    panel.addArrangedSubview(message)
    terrainTask = Task { [weak self, weak panel, weak scroll] in
      do {
        let terrain = try await RouteTerrain.profile(lines)
        try Task.checkCancellation()
        guard let self, let panel, let scroll else { return }
        let heights = terrain.points.map(\.altitude)
        func meters(_ height: Double) -> String { AltitudeFormatter.altitudeString(fromMeters: height.rounded()) }
        guard let low = heights.min(), let high = heights.max(),
              self.addProfile(terrain.points, low: meters(low), high: meters(high), gaps: terrain.hasGaps,
                              in: panel, scroll: scroll) else { throw URLError(.cannotDecodeContentData) }
        self.ascentValue.text = meters(Double(terrain.ascent))
        let descent = meters(Double(terrain.descent))
        self.descentValue.text = "↓ " + descent
        self.descentValue.accessibilityLabel = DRL("dirtroam_r_descent_value", descent)
        if terrain.fromTiles {
          let credits = UIButton(type: .system)
          credits.setTitle(DRL("dirtroam_r_terrain_credits"), for: .normal)
          credits.titleLabel?.font = .preferredFont(forTextStyle: .footnote)
          credits.titleLabel?.numberOfLines = 0
          credits.tintColor = RouteStyle.muted
          credits.heightAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
          credits.addAction(UIAction { _ in
            if let url = URL(string: "https://github.com/tilezen/joerd/blob/master/docs/attribution.md") {
              UIApplication.shared.open(url)
            }
          }, for: .touchUpInside)
          panel.addArrangedSubview(credits)
        } else {
          panel.addArrangedSubview(RouteStyle.label(DRL("dirtroam_r_terrain_downloaded"), .footnote, secondary: true))
        }
      } catch {
        guard !Task.isCancelled, let panel else { return }
        message.text = DRL("dirtroam_r_terrain_missing")
        let retry = RouteStyle.button(DRL("dirtroam_r_retry"), symbol: "arrow.clockwise")
        retry.addAction(UIAction { [weak self, weak scroll, weak panel] _ in
          guard let panel, let scroll else { return }
          self?.loadTerrain(lines, panel: panel, scroll: scroll)
        }, for: .touchUpInside)
        panel.addArrangedSubview(retry)
      }
    }
  }

  private func openTrack(_ track: Track, reverse: Bool?) {
    let message: String?
    if !manager.hasTrack(track.trackId) {
      message = DRL("dirtroam_r_unavailable")
    } else if let reverse {
      // Start native route preparation. Guidance remains gated by the standard location and routing checks.
      let result = MWMRouter.navigateVehicleTrack(track.trackId, reverse: reverse)
      if result == .ok, manager.hasTrack(track.trackId) {
        let group = manager.category(forTrackId: track.trackId)
        if !group.isVisible { manager.setCategory(group.categoryId, isVisible: true) }
        if !track.isVisible { manager.setTrack(track.trackId, isVisible: true) }
      }
      message = result == .ok ? nil : (result == .busy ? DRL("dirtroam_r_finish_to_start") : DRL("dirtroam_r_track_failed"))
    } else {
      message = MWMRouter.showTrackOverview(track.trackId) ? nil : DRL("dirtroam_r_finish_to_show")
    }
    if let message {
      let alert = UIAlertController(title: DRL("dirtroam_r_library"), message: message, preferredStyle: .alert)
      alert.addAction(UIAlertAction(title: DRL("dirtroam_r_close"), style: .cancel))
      present(alert, animated: true)
      return
    }
    let displayed = manager.track(withId: track.trackId)
    returnToDirtRoamMap {
      NotificationCenter.default.post(name: Notification.Name("DirtRoam.track"), object: displayed)
    }
  }
}

extension DirtRoamRoutes: UITableViewDataSource, UITableViewDelegate {
  func tableView(_ tableView: UITableView, numberOfRowsInSection section: Int) -> Int {
    entries.count
  }

  private func pointCountText(_ count: Int) -> String {
    count == 1 ? DRL("dirtroam_r_waypoint_one") : DRL("dirtroam_r_waypoint_count", String(count))
  }

  private func configurePoints(_ button: UIButton?, track: Track) {
    let group = manager.category(forTrackId: track.trackId)
    let count = group.bookmarksCount
    waypointCount.text = String(count)
    button?.isHidden = count == 0
    button?.configuration?.title = group.trackCount > 1 ? DRL("dirtroam_r_collection_waypoints") : DRL("dirtroam_r_waypoints")
    button?.accessibilityValue = pointCountText(count)
    button?.isEnabled = count > 0
  }

  private func showPoints(_ track: Track) {
    guard manager.hasTrack(track.trackId) else { actionFinished(); return }
    let category = manager.category(forTrackId: track.trackId)
    let points = DirtRoamPoints(categoryID: category.categoryId)
    navigationController?.pushViewController(points, animated: true)
  }

  private func confirmDeletion(_ track: Track) {
    DirtRoamRouteActions.confirmDeletion(for: track, from: self) { [weak self] in self?.actionFinished() }
  }

  private func menuButton(_ track: Track) -> UIButton {
    let button = UIButton(type: .system)
    button.frame = CGRect(x: 0, y: 0, width: 44, height: 44)
    button.setImage(UIImage(systemName: "ellipsis.circle"), for: .normal)
    button.tintColor = TrailStyle.accent
    button.accessibilityLabel = DRL("dirtroam_r_options_for", track.trackName)
    button.addAction(UIAction { [weak self, weak button] _ in
      guard let button else { return }
      self?.options(track, source: button)
    }, for: .touchUpInside)
    return button
  }

  private func options(_ track: Track, source: UIView) {
    DirtRoamRouteActions.present(for: track, from: self, source: source) { [weak self] in self?.actionFinished() }
  }

  private func actionFinished() {
    if selectedTrack == nil {
      refreshLibrary()
    } else if navigationController?.topViewController === self {
      navigationController?.popViewController(animated: true)
    }
  }

  private func styleRow(_ cell: UITableViewCell) {
    cell.styleName = TrailStyle.native
    cell.backgroundColor = TrailStyle.bg
    cell.contentView.backgroundColor = .clear
    cell.backgroundConfiguration = .clear()
  }

  override func traitCollectionDidChange(_ previousTraitCollection: UITraitCollection?) {
    super.traitCollectionDidChange(previousTraitCollection)
    guard isViewLoaded, selectedTrack == nil,
          traitCollection.hasDifferentColorAppearance(comparedTo: previousTraitCollection) ||
          traitCollection.preferredContentSizeCategory != previousTraitCollection?.preferredContentSizeCategory else { return }
    previews.removeAllObjects()
    table.reloadData()
  }

  func tableView(_ tableView: UITableView, willDisplay cell: UITableViewCell, forRowAt indexPath: IndexPath) {
    styleRow(cell)
    guard let cell = cell as? RouteRow, entries.indices.contains(indexPath.row) else { return }
    cell.loadPreview(for: entries[indexPath.row].track.trackId, cache: previews)
  }

  func tableView(_ tableView: UITableView, didEndDisplaying cell: UITableViewCell, forRowAt indexPath: IndexPath) {
    (cell as? RouteRow)?.cancelPreview()
  }

  func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
    let cell = tableView.dequeueReusableCell(withIdentifier: "DirtRoamRoute", for: indexPath) as! RouteRow
    let entry = entries[indexPath.row]
    let track = entry.track
    let distance = DistanceFormatter.distanceString(fromMeters: Double(track.trackLengthMeters))
    let count = pointCountText(entry.pointCount)
    let points = entry.shared && entry.pointCount > 0 ? DRL("dirtroam_r_collection_count", count) : count
    cell.configure(title: track.trackName.isEmpty ? DRL("dirtroam_r_untitled") : track.trackName, group: entry.groupTitle,
                   distance: distance, points: points, hasPoints: entry.pointCount > 0, visible: entry.visible)
    cell.onPoints = { [weak self] in self?.showPoints(track) }
    cell.onDelete = { [weak self] in self?.confirmDeletion(track) }
    cell.onOptions = { [weak self] source in self?.options(track, source: source) }
    return cell
  }

  func tableView(_ tableView: UITableView, trailingSwipeActionsConfigurationForRowAt indexPath: IndexPath) -> UISwipeActionsConfiguration? {
    guard entries.indices.contains(indexPath.row) else { return nil }
    let entry = entries[indexPath.row]
    let remove = UIContextualAction(style: .destructive, title: DRL("dirtroam_r_delete")) { [weak self] _, _, done in
      done(false)
      self?.confirmDeletion(entry.track)
    }
    remove.image = UIImage(systemName: "trash")
    let options = UIContextualAction(style: .normal, title: DRL("dirtroam_r_options")) { [weak self] _, _, done in
      done(false)
      guard let self else { return }
      let cell = tableView.cellForRow(at: indexPath)
      DirtRoamRouteActions.present(for: entry.track, from: self, source: cell ?? tableView) { [weak self] in
        self?.refreshLibrary()
      }
    }
    options.image = UIImage(systemName: "ellipsis.circle")
    options.backgroundColor = TrailStyle.pine
    let swipe = UISwipeActionsConfiguration(actions: [remove, options])
    swipe.performsFirstActionWithFullSwipe = false
    return swipe
  }

  func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
    tableView.deselectRow(at: indexPath, animated: true)
    guard entries.indices.contains(indexPath.row) else { return }
    openDetail(entries[indexPath.row].track)
  }
}

extension DirtRoamRoutes: BookmarksObserver {
  func onBookmarksLoadFinished() {
    DispatchQueue.main.async { [weak self] in self?.refreshLibrary(finished: true) }
  }

  func onBookmarksChanged() {
    guard !reloadScheduled, manager.areBookmarksLoaded() else { return }
    previews.removeAllObjects()
    reloadScheduled = true
    DispatchQueue.main.async { [weak self] in
      self?.reloadScheduled = false
      self?.refreshLibrary()
    }
  }

  func onBookmarksFileLoadError() {
    guard priorIDs != nil else { return }
    priorIDs = nil
    importButton.isEnabled = true
    createButton.isEnabled = true
    emptyState.isHidden = !entries.isEmpty
    view.setNeedsLayout()
    status.text = DRL("dirtroam_r_invalid_gpx")
    status.isHidden = false
  }
}

/// Keep scrolling cheap: cells display a bitmap, while the detail screen owns the interactive map.
@MainActor
private struct RouteThumbnail {
  private static let size = CGSize(width: 400, height: 200)
  private let rect: MKMapRect
  private let segments: [[MKMapPoint]]
  private let points: [DirtRoamPoint]

  init?(id: MWMTrackID) {
    let paths = RouteDetailMap.routePaths(MWMRouter.dirtRouteLines(id))
    guard !paths.isEmpty else { return nil }
    let bounds = paths.reduce(MKMapRect.null) { $0.union($1.boundingMapRect) }
    // Keep space for the collection label, options button and map attribution.
    let scale = max(1, bounds.size.width / 340, bounds.size.height / 120)
    let width = Double(Self.size.width) * scale, height = Double(Self.size.height) * scale
    rect = MKMapRect(x: bounds.midX - width / 2, y: bounds.midY - height * 0.56, width: width, height: height)
    segments = paths.map { path in
      let samples = path.points()
      let last = path.pointCount - 1
      let step = max(1, last / 1500)
      return stride(from: 0, to: last, by: step).map { samples[$0] } + [samples[last]]
    }
    points = RouteDetailMap.waypoints(for: id)
  }

  func snapshotter(traits: UITraitCollection) -> MKMapSnapshotter {
    let options = MKMapSnapshotter.Options()
    options.size = Self.size
    options.traitCollection = UITraitCollection(traitsFrom: [traits, UITraitCollection(displayScale: 2)])
    options.mapRect = rect
    if #available(iOS 17.0, *) {
      options.preferredConfiguration = RouteDetailMap.configuration(replay: false)
    } else {
      options.mapType = .mutedStandard
      options.pointOfInterestFilter = .excludingAll
    }
    return MKMapSnapshotter(options: options)
  }

  func render(on snapshot: MKMapSnapshotter.Snapshot?) -> UIImage {
    let size = Self.size
    let bounds = CGRect(origin: .zero, size: size)
    func project(_ point: MKMapPoint) -> CGPoint {
      if let snapshot { return snapshot.point(for: point.coordinate) }
      return CGPoint(x: (point.x - rect.minX) / rect.size.width * size.width,
                     y: (point.y - rect.minY) / rect.size.height * size.height)
    }
    let format = UIGraphicsImageRendererFormat()
    format.scale = 2
    format.opaque = true
    return UIGraphicsImageRenderer(size: size, format: format).image { renderer in
      let c = renderer.cgContext
      if let snapshot {
        snapshot.image.draw(in: bounds)
      } else {
        // Draw the saved route immediately, even before a basemap is available offline.
        RoutePlot.drawGrid(in: c, bounds: bounds, step: 28)
      }
      let path = CGMutablePath()
      for segment in segments {
        guard let first = segment.first else { continue }
        path.move(to: project(first))
        for point in segment.dropFirst() { path.addLine(to: project(point)) }
      }
      c.addPath(path)
      c.setLineJoin(.round)
      c.setLineCap(.round)
      c.setLineWidth(7)
      c.setStrokeColor(UIColor.black.withAlphaComponent(0.62).cgColor)
      c.strokePath()
      RoutePlot.drawTrail(path, in: c, width: 4)
      var occupied = [CGRect]()
      for pin in points where CLLocationCoordinate2DIsValid(pin.coordinate) {
        let location = project(MKMapPoint(pin.coordinate))
        let box = CGRect(x: location.x - 11, y: location.y - 11, width: 22, height: 22)
        guard bounds.contains(box), !occupied.contains(where: { $0.intersects(box) }) else { continue }
        pin.compactBadge.draw(in: box)
        occupied.append(box)
      }
    }
  }
}

private final class RouteRow: UITableViewCell {
  var onPoints: (() -> Void)?
  var onDelete: (() -> Void)?
  var onOptions: ((UIView) -> Void)?

  private let name = RouteStyle.label("", .headline)
  private let groupLabel = RouteStyle.label("", .caption1)
  private let groupBadge = UIStackView()
  private let thumbnail = UIImageView()
  private let distance = RouteStyle.label("", .subheadline, secondary: true)
  private let hiddenLabel = RouteStyle.label(DRL("dirtroam_r_hidden"), .footnote, secondary: true)
  private let pointsButton = UIButton(type: .system)
  private let more = UIButton(type: .system)
  private var snapshotter: MKMapSnapshotter?
  private var request: UUID?

  override init(style: UITableViewCell.CellStyle, reuseIdentifier: String?) {
    super.init(style: style, reuseIdentifier: reuseIdentifier)
    styleName = TrailStyle.native
    name.font = UIFontMetrics(forTextStyle: .headline).scaledFont(for: .systemFont(ofSize: 21, weight: .bold))
    name.numberOfLines = 2
    name.textColor = TrailStyle.pageInk
    name.lineBreakMode = .byTruncatingTail

    let cover = UIView()
    cover.layer.cornerRadius = 20
    cover.layer.cornerCurve = .continuous
    cover.clipsToBounds = true
    thumbnail.backgroundColor = RouteStyle.panel
    thumbnail.tintColor = RouteStyle.muted
    groupBadge.backgroundColor = TrailStyle.pine.withAlphaComponent(0.84)
    groupBadge.layer.cornerRadius = 10
    groupBadge.isLayoutMarginsRelativeArrangement = true
    groupBadge.directionalLayoutMargins = .init(top: 6, leading: 10, bottom: 6, trailing: 10)
    groupLabel.font = UIFontMetrics(forTextStyle: .caption1).scaledFont(for: .systemFont(ofSize: 13, weight: .semibold))
    groupLabel.numberOfLines = 1
    groupLabel.lineBreakMode = .byTruncatingTail
    groupLabel.textColor = .white
    groupBadge.addArrangedSubview(groupLabel)
    more.accessibilityLabel = DRL("dirtroam_r_options")
    more.setImage(UIImage(systemName: "ellipsis", withConfiguration: UIImage.SymbolConfiguration(pointSize: 17, weight: .bold)), for: .normal)
    more.tintColor = .white
    more.backgroundColor = groupBadge.backgroundColor
    more.layer.cornerRadius = 22
    more.addAction(UIAction { [weak self] _ in self?.showOptions() }, for: .touchUpInside)
    for item in [thumbnail, groupBadge, more] {
      item.translatesAutoresizingMaskIntoConstraints = false
      cover.addSubview(item)
    }
    pointsButton.titleLabel?.font = .preferredFont(forTextStyle: .subheadline)
    pointsButton.titleLabel?.adjustsFontForContentSizeCategory = true
    pointsButton.titleLabel?.numberOfLines = 0
    pointsButton.contentHorizontalAlignment = .leading
    pointsButton.setTitleColor(RouteStyle.muted, for: .normal)
    pointsButton.setTitleColor(RouteStyle.muted, for: .disabled)
    pointsButton.addAction(UIAction { [weak self] _ in self?.onPoints?() }, for: .touchUpInside)
    let summary = UIStackView(arrangedSubviews: [distance, pointsButton, UIView()])
    summary.alignment = .firstBaseline
    summary.spacing = 5
    distance.setContentHuggingPriority(.required, for: .horizontal)
    distance.setContentCompressionResistancePriority(.required, for: .horizontal)
    let details = UIStackView(arrangedSubviews: [name, summary, hiddenLabel])
    details.axis = .vertical
    let arrow = UIImageView(image: UIImage(systemName: "chevron.right",
                                          withConfiguration: UIImage.SymbolConfiguration(pointSize: 17, weight: .semibold)))
    arrow.contentMode = .scaleAspectFit
    arrow.widthAnchor.constraint(equalToConstant: 15).isActive = true
    arrow.tintColor = TrailStyle.pageInk
    arrow.setContentCompressionResistancePriority(.required, for: .horizontal)
    let info = UIStackView(arrangedSubviews: [details, arrow])
    info.alignment = .center
    info.spacing = 10
    let stack = UIStackView(arrangedSubviews: [cover, info])
    stack.axis = .vertical
    stack.spacing = 11
    stack.translatesAutoresizingMaskIntoConstraints = false
    contentView.addSubview(stack)
    NSLayoutConstraint.activate([
      cover.heightAnchor.constraint(equalTo: cover.widthAnchor, multiplier: 0.5),
      thumbnail.topAnchor.constraint(equalTo: cover.topAnchor),
      thumbnail.bottomAnchor.constraint(equalTo: cover.bottomAnchor),
      thumbnail.leadingAnchor.constraint(equalTo: cover.leadingAnchor),
      thumbnail.trailingAnchor.constraint(equalTo: cover.trailingAnchor),
      more.topAnchor.constraint(equalTo: cover.topAnchor, constant: 8),
      more.trailingAnchor.constraint(equalTo: cover.trailingAnchor, constant: -8),
      more.widthAnchor.constraint(equalToConstant: 44),
      more.heightAnchor.constraint(equalToConstant: 44),
      groupBadge.leadingAnchor.constraint(equalTo: cover.leadingAnchor, constant: 12),
      groupBadge.trailingAnchor.constraint(lessThanOrEqualTo: more.leadingAnchor, constant: -10),
      groupBadge.centerYAnchor.constraint(equalTo: more.centerYAnchor),
      stack.leadingAnchor.constraint(equalTo: contentView.leadingAnchor, constant: 20),
      stack.trailingAnchor.constraint(equalTo: contentView.trailingAnchor, constant: -20),
      stack.topAnchor.constraint(equalTo: contentView.topAnchor, constant: 6),
      stack.bottomAnchor.constraint(equalTo: contentView.bottomAnchor, constant: -14)
    ])
    isAccessibilityElement = true
    accessibilityTraits = .button
  }

  required init?(coder: NSCoder) { fatalError() }

  override func prepareForReuse() {
    super.prepareForReuse()
    cancelPreview()
    thumbnail.image = nil
  }

  func cancelPreview() {
    request = nil
    snapshotter?.cancel()
    snapshotter = nil
  }

  func loadPreview(for id: MWMTrackID, cache: NSCache<NSNumber, UIImage>) {
    cancelPreview()
    let key = NSNumber(value: id)
    if let cached = cache.object(forKey: key) {
      thumbnail.contentMode = .scaleAspectFill
      thumbnail.image = cached
      return
    }
    let token = UUID()
    request = token
    // Wait for fast scrolling to settle before reading GPX geometry on the bookmarks thread.
    DispatchQueue.main.asyncAfter(deadline: .now() + 0.09) { [weak self] in
      guard let self, request == token, BookmarksManager.shared().hasTrack(id),
            let preview = RouteThumbnail(id: id) else { return }
      thumbnail.contentMode = .scaleAspectFill
      thumbnail.image = preview.render(on: nil)
      let loader = preview.snapshotter(traits: traitCollection)
      snapshotter = loader
      loader.start { [weak self] snapshot, _ in
        guard let self, self.request == token else { return }
        self.snapshotter = nil
        guard let snapshot else { return }
        let image = preview.render(on: snapshot)
        let cost = image.cgImage.map { $0.bytesPerRow * $0.height } ?? 0
        cache.setObject(image, forKey: key, cost: cost)
        self.thumbnail.image = image
      }
    }
  }

  private func showOptions() { onOptions?(more) }

  func configure(title: String, group: String, distance: String, points: String, hasPoints: Bool, visible: Bool) {
    cancelPreview()
    thumbnail.image = UIImage(systemName: "map")
    thumbnail.contentMode = .center
    name.text = title
    let trimmed = group.trimmingCharacters(in: .whitespacesAndNewlines)
    let plain: (String) -> String = { text in
      text.folding(options: [.diacriticInsensitive, .caseInsensitive], locale: .current)
        .filter { $0.isLetter || $0.isNumber }
    }
    let groupName = plain(trimmed)
    // The importer adds a numeric suffix when an identically named collection already exists.
    let routeName = plain(title)
    let duplicate = [routeName, routeName + "gpx"].contains { base in
      !base.isEmpty && groupName.hasPrefix(base) && groupName.dropFirst(base.count).allSatisfy(\.isNumber)
    }
    groupBadge.isHidden = groupName.isEmpty || duplicate
    groupLabel.text = trimmed
    self.distance.text = distance + " ·"
    hiddenLabel.isHidden = visible
    pointsButton.setTitle(points, for: .normal)
    pointsButton.isEnabled = hasPoints
    accessibilityLabel = title
    accessibilityValue = [groupBadge.isHidden ? nil : trimmed, distance, points, visible ? nil : hiddenLabel.text]
      .compactMap { $0 }.joined(separator: ", ")
    var actions = [UIAccessibilityCustomAction]()
    if hasPoints {
      actions.append(UIAccessibilityCustomAction(name: DRL("dirtroam_r_show_points")) { [weak self] _ in
        self?.onPoints?()
        return true
      })
    }
    actions.append(UIAccessibilityCustomAction(name: DRL("dirtroam_r_options")) { [weak self] _ in
      self?.showOptions()
      return true
    })
    actions.append(UIAccessibilityCustomAction(name: DRL("dirtroam_r_delete_route")) { [weak self] _ in
      self?.onDelete?()
      return true
    })
    accessibilityCustomActions = actions
  }
}

enum RouteStyle {
  static let pine = TrailStyle.pine
  static let accent = TrailStyle.orange
  static let canvas = TrailStyle.bg
  static let surface = TrailStyle.surface
  static let text = TrailStyle.ink
  static let muted = adaptive(0x5A6068, 0xB4BCC4)
  static let panel = adaptive(0xF1F3F5, 0x2B2E33)

  static func rgb(_ hex: Int) -> UIColor {
    UIColor(red: CGFloat(hex >> 16) / 255, green: CGFloat(hex >> 8 & 255) / 255,
            blue: CGFloat(hex & 255) / 255, alpha: 1)
  }

  static func adaptive(_ day: Int, _ dark: Int) -> UIColor {
    UIColor { rgb($0.userInterfaceStyle == .dark ? dark : day) }
  }

  static func label(_ title: String, _ style: UIFont.TextStyle, secondary: Bool = false) -> UILabel {
    let label = UILabel()
    label.styleName = TrailStyle.native
    label.text = title
    label.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
    label.font = .preferredFont(forTextStyle: style)
    label.adjustsFontForContentSizeCategory = true
    label.textColor = secondary ? muted : text
    label.numberOfLines = 0
    return label
  }

  static func button(_ title: String, symbol: String, primary: Bool = false) -> UIButton {
    var config = UIButton.Configuration.filled()
    config.title = title
    config.image = UIImage(systemName: symbol)
    config.imagePadding = 9
    config.baseBackgroundColor = primary ? accent : panel
    config.titleLineBreakMode = .byWordWrapping
    config.titleAlignment = .center
    config.baseForegroundColor = primary ? pine : text
    config.cornerStyle = .fixed
    config.background.cornerRadius = 16
    config.contentInsets = .init(top: 14, leading: 12, bottom: 14, trailing: 12)
    let button = UIButton(configuration: config)
    button.heightAnchor.constraint(greaterThanOrEqualToConstant: 52).isActive = true
    return button
  }

  static func metrics(_ values: [(String, String)]) -> UIStackView {
    let strip = UIStackView()
    strip.spacing = 5
    strip.backgroundColor = panel
    strip.layer.cornerRadius = 16
    strip.isLayoutMarginsRelativeArrangement = true
    strip.directionalLayoutMargins = .init(top: 12, leading: 8, bottom: 12, trailing: 8)
    strip.distribution = .fillEqually
    strip.axis = UIApplication.shared.preferredContentSizeCategory.isAccessibilityCategory ? .vertical : .horizontal
    for (key, value) in values {
      let measure = label(value, .headline)
      measure.font = UIFontMetrics(forTextStyle: .headline).scaledFont(for: .monospacedDigitSystemFont(ofSize: 19, weight: .bold))
      let caption = label(key, .caption1, secondary: true)
      measure.textAlignment = .center
      caption.textAlignment = .center
      let group = UIStackView(arrangedSubviews: [measure, caption])
      group.axis = .vertical
      group.spacing = 4
      group.isAccessibilityElement = true
      group.accessibilityLabel = key
      group.accessibilityValue = value
      strip.addArrangedSubview(group)
    }
    return strip
  }
}

final class RoutePlot: UIView {
  static let plotSize = CGSize(width: 320, height: 148)
  private let path: UIBezierPath
  private let profile: Bool
  private var profileArea: UIBezierPath?

  private static func profileBounds(_ bounds: CGRect) -> CGRect {
    bounds.insetBy(dx: 5.5, dy: 10)
  }

  init(path: UIBezierPath, profile: Bool, description: String) {
    self.path = path
    self.profile = profile
    super.init(frame: .zero)
    styleName = TrailStyle.native
    backgroundColor = RouteStyle.pine
    layer.cornerRadius = 17
    clipsToBounds = true
    contentMode = .redraw
    isAccessibilityElement = true
    accessibilityLabel = description
    accessibilityTraits = .image
    heightAnchor.constraint(equalToConstant: profile ? 108 : 180).isActive = true
  }

  @available(*, unavailable)
  required init?(coder: NSCoder) { fatalError() }

  private struct Profile {
    let points: [ElevationHeightPoint]
    let length: Double
    let low: Double
    let high: Double

    init?(samples: [ElevationHeightPoint]) {
      guard samples.count > 1, let length = samples.last?.distance, length > 0 else { return nil }
      var previous = 0.0
      var low = Double.infinity
      var high = -Double.infinity
      for point in samples {
        guard point.distance.isFinite, point.distance >= previous, point.altitude.isFinite else { return nil }
        previous = point.distance
        low = min(low, point.altitude)
        high = max(high, point.altitude)
      }
      points = samples
      self.length = length
      self.low = low
      self.high = high
    }

    func fractionY(_ altitude: Double) -> CGFloat {
      high == low ? 0.5 : CGFloat((high - altitude) / (high - low))
    }

    func path(filled: Bool = false) -> UIBezierPath {
      let line = UIBezierPath()
      // Close each GPX segment at the baseline, leaving gaps in the stroke intact.
      let baseline = RoutePlot.plotSize.height + 10
      func finishSegment() {
        guard filled, !line.isEmpty else { return }
        line.addLine(to: CGPoint(x: line.currentPoint.x, y: baseline))
        line.close()
      }
      var previous = -1.0
      for point in points {
        let sample = CGPoint(x: CGFloat(point.distance / length) * RoutePlot.plotSize.width,
                             y: fractionY(point.altitude) * RoutePlot.plotSize.height)
        if point.distance == previous || line.isEmpty {
          finishSegment()
          line.move(to: filled ? CGPoint(x: sample.x, y: baseline) : sample)
          if filled { line.addLine(to: sample) }
        } else {
          line.addLine(to: sample)
        }
        previous = point.distance
      }
      finishSegment()
      return line
    }

    // Adjacent GPX segments share a cumulative distance. At a cut use the previous
    // segment's endpoint, then interpolate from the new start immediately after it.
    func altitude(at distance: Double) -> Double {
      var lo = 0
      var hi = points.count - 1
      while lo < hi {
        let mid = (lo + hi) / 2
        if points[mid].distance < distance { lo = mid + 1 } else { hi = mid }
      }
      let end = points[lo]
      guard lo > 0, distance < end.distance else { return end.altitude }
      let start = points[lo - 1]
      let fraction = (distance - start.distance) / (end.distance - start.distance)
      return start.altitude + (end.altitude - start.altitude) * fraction
    }
  }

  static func profilePath(_ data: ElevationProfileData) -> UIBezierPath? {
    profilePath(samples: data.points)
  }

  static func profilePath(samples: [ElevationHeightPoint]) -> UIBezierPath? {
    Profile(samples: samples)?.path()
  }

  static func interactiveProfile(samples: [ElevationHeightPoint], in scroll: UIScrollView,
                                 reading: UILabel? = nil, onScrub: @escaping (CGFloat) -> Void) -> UIView? {
    guard let profile = Profile(samples: samples) else { return nil }
    let chart = RoutePlot(path: profile.path(), profile: true, description: DRL("dirtroam_r_profile"))
    chart.isAccessibilityElement = false
    chart.profileArea = profile.path(filled: true)
    chart.backgroundColor = .clear
    chart.isOpaque = false
    chart.layer.cornerRadius = 0
    let cursor = ProfileCursor(profile, in: scroll)
    cursor.reading = reading
    cursor.onScrub = onScrub
    cursor.translatesAutoresizingMaskIntoConstraints = false
    chart.addSubview(cursor)
    NSLayoutConstraint.activate([
      cursor.leadingAnchor.constraint(equalTo: chart.leadingAnchor),
      cursor.trailingAnchor.constraint(equalTo: chart.trailingAnchor),
      cursor.topAnchor.constraint(equalTo: chart.topAnchor),
      cursor.bottomAnchor.constraint(equalTo: chart.bottomAnchor)
    ])
    return UIStackView(arrangedSubviews: [chart])
  }

  /// A separate cursor leaves the full track path cached during scrubbing.
  private final class ProfileCursor: UIView {
    weak var reading: UILabel?
    private var hasSelection = false
    private let profile: Profile
    var onScrub: ((CGFloat) -> Void)?
    private var progress: CGFloat = 0
    private var y: CGFloat = 0

    init(_ profile: Profile, in scroll: UIScrollView) {
      self.profile = profile
      super.init(frame: .zero)
      styleName = TrailStyle.native
      backgroundColor = .clear
      isOpaque = false
      contentMode = .redraw
      isAccessibilityElement = true
      accessibilityTraits = .adjustable
      accessibilityLabel = DRL("dirtroam_r_profile")
      let pan = UIPanGestureRecognizer(target: self, action: #selector(scrub(_:)))
      pan.maximumNumberOfTouches = 1
      addGestureRecognizer(pan)
      scroll.panGestureRecognizer.require(toFail: pan)
      addGestureRecognizer(UITapGestureRecognizer(target: self, action: #selector(scrub(_:))))
      moveCursor(to: 0, selected: false)
    }

    required init?(coder: NSCoder) { fatalError() }

    override func gestureRecognizerShouldBegin(_ recognizer: UIGestureRecognizer) -> Bool {
      guard let pan = recognizer as? UIPanGestureRecognizer else {
        return super.gestureRecognizerShouldBegin(recognizer)
      }
      let translation = pan.translation(in: self)
      return abs(translation.x) > abs(translation.y)
    }

    override func accessibilityIncrement() { moveCursor(to: progress + 0.01) }
    override func accessibilityDecrement() { moveCursor(to: progress - 0.01) }

    @objc private func scrub(_ gesture: UIGestureRecognizer) {
      let plot = RoutePlot.profileBounds(bounds)
      guard plot.width > 0, gesture.state != .cancelled else { return }
      moveCursor(to: (gesture.location(in: self).x - plot.minX) / plot.width)
    }

    private func moveCursor(to fraction: CGFloat, selected: Bool = true) {
      progress = min(max(fraction, 0), 1)
      let distance = Double(progress) * profile.length
      let altitude = profile.altitude(at: distance)
      y = profile.fractionY(altitude)
      let along = DistanceFormatter.distanceString(fromMeters: distance)
      let height = AltitudeFormatter.altitudeString(fromMeters: altitude)
      hasSelection = selected
      reading?.text = along + " · " + height
      reading?.textColor = TrailStyle.pageInk
      accessibilityValue = DRL("dirtroam_r_profile_reading", along, height)
      onScrub?(progress)
      setNeedsDisplay()
    }

    override func draw(_ rect: CGRect) {
      guard let context = UIGraphicsGetCurrentContext() else { return }
      context.clear(rect)
      guard hasSelection else { return }
      let plot = RoutePlot.profileBounds(bounds)
      let x = plot.minX + progress * plot.width
      let center = CGPoint(x: x, y: plot.minY + y * plot.height)
      context.setStrokeColor(TrailStyle.pageInk.withAlphaComponent(0.65).cgColor)
      context.setLineWidth(1.5)
      context.move(to: CGPoint(x: x, y: 8))
      context.addLine(to: CGPoint(x: x, y: bounds.maxY - 8))
      context.strokePath()
      context.setFillColor(RouteStyle.accent.cgColor)
      context.setStrokeColor(TrailStyle.paper.cgColor)
      context.setLineWidth(2.5)
      context.addEllipse(in: CGRect(x: center.x - 5.5, y: center.y - 5.5, width: 11, height: 11))
      context.drawPath(using: .fillStroke)
    }
  }

  fileprivate static func drawGrid(in context: CGContext, bounds: CGRect, step: CGFloat, profile: Bool = false) {
    context.setFillColor(RouteStyle.pine.cgColor)
    context.fill(bounds)
    context.setLineWidth(0.7)
    context.setStrokeColor(UIColor.white.withAlphaComponent(0.11).cgColor)
    for y in stride(from: CGFloat(0), through: bounds.height, by: step) {
      context.move(to: CGPoint(x: 0, y: y))
      context.addLine(to: CGPoint(x: bounds.width, y: y))
    }
    if !profile {
      for x in stride(from: CGFloat(0), through: bounds.width, by: step) {
        context.move(to: CGPoint(x: x, y: 0))
        context.addLine(to: CGPoint(x: x, y: bounds.height))
      }
    }
    context.strokePath()
  }

  // Use the same symbols at both sizes. A loop gets one shared start/finish marker.
  fileprivate static func drawTrail(_ path: CGPath, in context: CGContext, width: CGFloat) {
    guard !path.isEmpty else { return }
    context.addPath(path)
    context.setLineCap(.round)
    context.setLineJoin(.round)
    context.setLineWidth(width)
    context.setStrokeColor(RouteStyle.accent.cgColor)
    context.strokePath()
    var origin: CGPoint?
    path.applyWithBlock { element in
      if origin == nil, element.pointee.type == .moveToPoint { origin = element.pointee.points[0] }
    }
    guard let start = origin else { return }
    let end = path.currentPoint
    let r = width * 1.85
    func marker(_ point: CGPoint, _ fill: UIColor, square: Bool) {
      let rect = CGRect(x: point.x - r, y: point.y - r, width: r * 2, height: r * 2)
      let shape = UIBezierPath(roundedRect: rect, cornerRadius: square ? 2 : r)
      context.addPath(shape.cgPath)
      context.setStrokeColor(RouteStyle.pine.cgColor)
      context.setLineWidth(1.5)
      context.setFillColor(fill.cgColor)
      context.drawPath(using: .fillStroke)
    }
    if hypot(end.x - start.x, end.y - start.y) > 2 * r {
      marker(end, .white, square: true)
    }
    marker(start, .white, square: false)
    context.setFillColor(RouteStyle.accent.cgColor)
    context.fillEllipse(in: CGRect(x: start.x - width, y: start.y - width, width: 2 * width, height: 2 * width))
  }

  override func draw(_ rect: CGRect) {
    guard let context = UIGraphicsGetCurrentContext() else { return }
    if profileArea == nil {
      Self.drawGrid(in: context, bounds: bounds, step: 24, profile: profile)
    } else {
      context.clear(rect)
    }
    let plot = profileArea == nil ? bounds.insetBy(dx: 16, dy: 16) : Self.profileBounds(bounds)
    let sx = plot.width / Self.plotSize.width
    let sy = plot.height / Self.plotSize.height
    let scale = min(sx, sy)
    var transform = CGAffineTransform(translationX: bounds.midX, y: bounds.midY)
      .scaledBy(x: profile ? sx : scale, y: profile ? sy : scale)
      .translatedBy(x: -Self.plotSize.width / 2, y: -Self.plotSize.height / 2)
    guard let projected = path.cgPath.copy(using: &transform) else { return }
    if profile {
      if let area = profileArea?.cgPath.copy(using: &transform) {
        context.addPath(area)
        context.setFillColor(RouteStyle.accent.withAlphaComponent(0.17).cgColor)
        context.fillPath()
      }
      context.addPath(projected)
      context.setLineCap(.round)
      context.setLineJoin(.round)
      context.setLineWidth(2.6)
      context.setStrokeColor(RouteStyle.accent.cgColor)
      context.strokePath()
    } else {
      Self.drawTrail(projected, in: context, width: 4)
    }
  }
}

/// The local track and pins render independently of the availability of MapKit's basemap.
final class RouteDetailMap: UIView, MKMapViewDelegate {
  private final class Pin: MKPointAnnotation {
    var glyph: UIImage?
    var badge: UIImage?
    var color = TrailStyle.pine
    var isEndpoint = false
    var reportDetail: String?
  }

  private let map = MKMapView()
  private var routeBounds = MKMapRect.null
  private var showAllPins = false
  private var positions = [(distance: Double, point: MKMapPoint)]()
  private let cursor = MKPointAnnotation()
  #if DEBUG
  private let replayCursor = MKPointAnnotation()
  private var replayHeading: CGFloat = 0
  private var following: Bool?
  private var lastCameraChange: CFTimeInterval = 0

  func replayImagery(_ enabled: Bool) {
    if #available(iOS 16.0, *) {
      if enabled {
        let hybrid = MKHybridMapConfiguration(elevationStyle: .realistic)
        hybrid.pointOfInterestFilter = .excludingAll
        map.preferredConfiguration = hybrid
      } else {
        let standard = MKStandardMapConfiguration(elevationStyle: .realistic)
        standard.pointOfInterestFilter = .excludingAll
        map.preferredConfiguration = standard
      }
    } else {
      map.mapType = enabled ? .hybrid : .mutedStandard
    }
  }

  /// This cursor only reflects GPX playback. MapKit user tracking stays disabled.
  func replayPosition(_ coordinate: CLLocationCoordinate2D, heading: Double, follow: Bool, animated: Bool) {
    guard CLLocationCoordinate2DIsValid(coordinate) else { return }
    let first = following == nil
    let changed = following != follow
    following = follow
    if heading.isFinite { replayHeading = CGFloat(heading * .pi / 180) }
    if first {
      replayCursor.coordinate = coordinate
      map.addAnnotation(replayCursor)
    } else {
      UIView.animate(withDuration: animated ? 0.1 : 0, delay: 0, options: [.beginFromCurrentState, .curveLinear]) {
        self.replayCursor.coordinate = coordinate
        self.map.view(for: self.replayCursor)?.transform = CGAffineTransform(rotationAngle: self.replayHeading)
      }
    }
    guard map.bounds.width > 120, map.bounds.height > 120 else { return }
    if changed {
      frameReplay(animated: animated && !first)
    } else if follow {
      // Keep the user's zoom. Only nudge the camera after leaving the central area.
      let now = CACurrentMediaTime()
      guard !animated || now - lastCameraChange > 0.7 else { return }
      let center = map.bounds.insetBy(dx: map.bounds.width * 0.32, dy: map.bounds.height * 0.32)
      if !center.contains(map.convert(coordinate, toPointTo: map)) {
        map.setCenter(coordinate, animated: animated)
        lastCameraChange = now
      }
    }
  }

  private func frameReplay(animated: Bool) {
    guard following == true else { fitRoute(animated: animated); return }
    let height = 1100 * map.bounds.height / map.bounds.width
    map.setRegion(MKCoordinateRegion(center: replayCursor.coordinate, latitudinalMeters: height,
                                     longitudinalMeters: 1100), animated: animated)
    lastCameraChange = CACurrentMediaTime()
  }

  private func makeArrow() -> MKAnnotationView {
    let view = MKAnnotationView(annotation: replayCursor, reuseIdentifier: nil)
    view.image = UIGraphicsImageRenderer(size: CGSize(width: 44, height: 44)).image { _ in
      let path = UIBezierPath()
      path.move(to: CGPoint(x: 22, y: 3))
      path.addLine(to: CGPoint(x: 37, y: 37))
      path.addLine(to: CGPoint(x: 22, y: 30))
      path.addLine(to: CGPoint(x: 7, y: 37))
      path.close()
      path.lineJoinStyle = .round
      path.lineWidth = 5
      UIColor.white.setStroke()
      path.stroke()
      RouteStyle.pine.setFill()
      path.fill()
      path.apply(CGAffineTransform(a: 0.55, b: 0, c: 0, d: 0.55, tx: 9.9, ty: 9.9))
      TrailStyle.orange.setFill()
      path.fill()
    }
    view.transform = CGAffineTransform(rotationAngle: replayHeading)
    view.layer.shadowOffset = CGSize(width: 0, height: 2)
    view.layer.shadowRadius = 3
    view.layer.shadowOpacity = 0.45
    view.displayPriority = .required
    view.zPriority = .max
    view.isEnabled = false
    return view
  }
  #endif

  func showPosition(_ fraction: CGFloat) {
    guard let last = positions.last, last.distance > 0 else { return }
    let target = Double(fraction) * last.distance
    var lo = 0, hi = positions.count - 1
    while lo < hi {
      let mid = (lo + hi) / 2
      if positions[mid].distance < target { lo = mid + 1 } else { hi = mid }
    }
    let a = positions[max(0, lo - 1)], b = positions[lo]
    let t = a.distance == b.distance ? 1 : (target - a.distance) / (b.distance - a.distance)
    let position = MKMapPoint(x: a.point.x + (b.point.x - a.point.x) * t, y: a.point.y + (b.point.y - a.point.y) * t)
    cursor.coordinate = position.coordinate
    if !map.annotations.contains(where: { $0 === cursor }) { map.addAnnotation(cursor) }
  }

  fileprivate static func routePaths(_ lines: [[CLLocation]]) -> [MKPolyline] {
    lines.compactMap { line -> MKPolyline? in
      let coordinates = line.map(\.coordinate)
      guard coordinates.count > 1, coordinates.allSatisfy(CLLocationCoordinate2DIsValid) else { return nil }
      return MKPolyline(coordinates: coordinates, count: coordinates.count)
    }
  }

  static func waypoints(for trackID: MWMTrackID) -> [DirtRoamPoint] {
    let manager = BookmarksManager.shared()
    let group = manager.category(forTrackId: trackID)
    guard group.bookmarksCount > 0 else { return [] }
    let points = DirtRoamPoints.pins(visibleOnly: false, categoryID: group.categoryId)
    guard group.trackCount > 1 else { return points }
    // A collection can contain unrelated routes. Never match waypoints by name.
    let owned = Set((manager.routePointIds(for: trackID)["owned"] ?? []).map(\.uint64Value))
    return points.filter { owned.contains($0.id) }
  }

  @available(iOS 16.0, *)
  fileprivate static func configuration(replay: Bool) -> MKStandardMapConfiguration {
    let configuration = MKStandardMapConfiguration(elevationStyle: .realistic, emphasisStyle: replay ? .default : .muted)
    configuration.pointOfInterestFilter = .excludingAll
    return configuration
  }

  init?(lines: [[CLLocation]], trackID: MWMTrackID, name: String, replay: Bool = false) {
    let paths = Self.routePaths(lines)
    guard let first = paths.first, let last = paths.last else { return nil }
    super.init(frame: .zero)
    styleName = TrailStyle.native
    if !replay {
      layer.cornerRadius = 18
      layer.cornerCurve = .continuous
      let aspect = heightAnchor.constraint(equalTo: widthAnchor, multiplier: 0.5)
      aspect.priority = .defaultHigh
      NSLayoutConstraint.activate([aspect, heightAnchor.constraint(greaterThanOrEqualToConstant: 168),
                                   heightAnchor.constraint(lessThanOrEqualToConstant: 300)])
    }
    clipsToBounds = true
    map.accessibilityLabel = DRL("dirtroam_r_map_of", name)
    map.isRotateEnabled = false
    map.isPitchEnabled = false
    map.showsBuildings = false
    if #available(iOS 16.0, *) {
      map.preferredConfiguration = Self.configuration(replay: replay)
    } else {
      map.mapType = .mutedStandard
      map.pointOfInterestFilter = .excludingAll
    }
    map.delegate = self
    addSubview(map)
    var distance = 0.0
    for path in paths {
      routeBounds = routeBounds.union(path.boundingMapRect)
      if replay { continue }
      let points = path.points()
      for index in 0..<path.pointCount {
        if index > 0 { distance += points[index - 1].distance(to: points[index]) }
        positions.append((distance, points[index]))
      }
    }
    map.addOverlays(paths, level: .aboveRoads)
    endpoints = (first.points()[0], last.points()[last.pointCount - 1])
    refreshWaypoints(for: trackID)
  }

  private var endpoints: (MKMapPoint, MKMapPoint)?
  private var renderedPoints: [UInt64: [String]]?

  func refreshWaypoints(for trackID: MWMTrackID) {
    guard let (start, end) = endpoints else { return }
    let waypoints = Self.waypoints(for: trackID)
    let signature = Dictionary(uniqueKeysWithValues: waypoints.map {
      ($0.id, [$0.name, $0.kind.rawValue, $0.mapReportDescription ?? "",
               String($0.coordinate.latitude), String($0.coordinate.longitude)])
    })
    guard signature != renderedPoints else { return }
    renderedPoints = signature
    map.removeAnnotations(map.annotations.compactMap { $0 as? Pin })
    var pins = [Pin]()
    for waypoint in waypoints where CLLocationCoordinate2DIsValid(waypoint.coordinate) {
      let pin = Pin()
      pin.coordinate = waypoint.coordinate
      pin.title = waypoint.name
      pin.subtitle = waypoint.trailSummary
      if waypoint.depthCM != nil { pin.reportDetail = waypoint.mapReportDescription }
      pin.glyph = waypoint.glyph
      if !positions.isEmpty { pin.badge = waypoint.compactBadge }
      pin.color = waypoint.color
      pins.append(pin)
    }
    func endpoint(_ point: MKMapPoint, label: String, symbol: String) {
      let pin: Pin
      if let match = pins.first(where: { point.distance(to: MKMapPoint($0.coordinate)) < 3 }) {
        pin = match
        pin.subtitle = [label, pin.subtitle].compactMap { $0 }.joined(separator: " · ")
        if let detail = pin.reportDetail { pin.reportDetail = label + " · " + detail }
      } else {
        pin = Pin()
        pin.coordinate = point.coordinate
        pin.title = label
        pins.append(pin)
      }
      pin.glyph = UIImage(systemName: symbol)
      pin.color = TrailStyle.pine
      pin.isEndpoint = true
    }
    if start.distance(to: end) < 3 {
      endpoint(start, label: DRL("dirtroam_r_start_end"), symbol: "arrow.triangle.2.circlepath")
    } else {
      endpoint(start, label: DRL("dirtroam_r_start"), symbol: "location.fill")
      endpoint(end, label: DRL("dirtroam_r_end"), symbol: "flag.fill")
    }
    showAllPins = pins.count <= 5
    map.addAnnotations(pins)
  }

  @available(*, unavailable)
  required init?(coder: NSCoder) { fatalError() }

  override func layoutSubviews() {
    super.layoutSubviews()
    guard bounds.width > 120, bounds.height > 120, map.frame != bounds else { return }
    map.frame = bounds
    #if DEBUG
    if following != nil { frameReplay(animated: false); return }
    #endif
    fitRoute(animated: false)
  }

  private func fitRoute(animated: Bool) {
    // Include very short, horizontal and vertical tracks without zooming to a zero-area rectangle.
    let fit = routeBounds.insetBy(dx: -max(2, routeBounds.size.width * 0.03),
                                  dy: -max(2, routeBounds.size.height * 0.03))
    let side = min(60, bounds.width * 0.19)
    map.setVisibleMapRect(fit, edgePadding: UIEdgeInsets(top: 45, left: side, bottom: 31, right: side), animated: animated)
  }

  func mapView(_ mapView: MKMapView, rendererFor overlay: MKOverlay) -> MKOverlayRenderer {
    guard let line = overlay as? MKPolyline else { return MKOverlayRenderer(overlay: overlay) }
    let renderer = MKPolylineRenderer(polyline: line)
    renderer.strokeColor = TrailStyle.orange
    renderer.lineWidth = 5
    renderer.lineCap = .round
    renderer.lineJoin = .round
    return renderer
  }

  func mapView(_ mapView: MKMapView, viewFor annotation: MKAnnotation) -> MKAnnotationView? {
    #if DEBUG
    if annotation === replayCursor { return makeArrow() }
    #endif
    if annotation === cursor {
      let dot = MKAnnotationView(annotation: annotation, reuseIdentifier: nil)
      dot.frame.size = CGSize(width: 17, height: 17)
      dot.layer.cornerRadius = 8.5
      dot.layer.borderColor = UIColor.white.cgColor
      dot.layer.borderWidth = 3
      dot.backgroundColor = RouteStyle.pine
      dot.layer.shadowOpacity = 0.4
      dot.layer.shadowRadius = 3
      dot.layer.shadowOffset = CGSize(width: 0, height: 1)
      dot.displayPriority = .required
      dot.zPriority = .max
      return dot
    }
    guard let pin = annotation as? Pin else { return nil }
    let marker: MKAnnotationView
    if let badge = pin.badge, !pin.isEndpoint {
      // On a small overview, a long title would cover nearby pins and the track. Show it on tap.
      let key = "DirtRoam.routeBadge"
      let view = mapView.dequeueReusableAnnotationView(withIdentifier: key)
        ?? MKAnnotationView(annotation: pin, reuseIdentifier: key)
      view.annotation = pin
      view.image = badge
      view.bounds.size = CGSize(width: 21, height: 21)
      view.collisionMode = .circle
      view.displayPriority = .defaultHigh
      marker = view
    } else {
      let key = "DirtRoam.routePin"
      let view = mapView.dequeueReusableAnnotationView(withIdentifier: key) as? MKMarkerAnnotationView
        ?? MKMarkerAnnotationView(annotation: pin, reuseIdentifier: key)
      view.annotation = pin
      view.markerTintColor = pin.color
      view.glyphTintColor = .white
      view.glyphImage = pin.glyph
      view.selectedGlyphImage = pin.glyph
      view.titleVisibility = pin.isEndpoint ? .visible : .adaptive
      view.subtitleVisibility = .adaptive
      view.displayPriority = pin.isEndpoint || showAllPins ? .required : .defaultHigh
      marker = view
    }
    marker.canShowCallout = true
    marker.accessibilityLabel = pin.title
    marker.accessibilityValue = pin.reportDetail ?? pin.subtitle
    if let detail = pin.reportDetail {
      let label = UILabel()
      label.font = .preferredFont(forTextStyle: .footnote)
      label.adjustsFontForContentSizeCategory = true
      label.numberOfLines = 0
      label.preferredMaxLayoutWidth = 210
      label.text = detail
      marker.detailCalloutAccessoryView = label
    } else {
      marker.detailCalloutAccessoryView = nil
    }
    return marker
  }
}
