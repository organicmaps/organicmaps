import CoreLocation
import UIKit

struct DirtRoamPoint {
  let id: UInt64
  let coordinate: CLLocationCoordinate2D
  let name: String
  let altitude: CLLocationDistance?
  let source: String
  let isEditable: Bool
  let kind: PointKind
  let conditions: TrailConditions
  var difficulty: TrailDifficulty? { conditions.difficulty }
  var depthCM: Int? { conditions.depthCM }
  var trailSummary: String? { conditions.summary }
  var observedDepthText: String? { conditions.observedDepthText }

  static func trailSummary(for id: UInt64) -> String? {
    TrailConditions(properties: BookmarksManager.shared().waypointProperties(for: id)).summary
  }

  var glyph: UIImage { kind.glyph }
  var color: UIColor { kind.color }
  var kindName: String { kind.title }
  var badge: UIImage? { PointKind.badges[kind] }

  fileprivate init(_ bookmark: Bookmark, source: String, isEditable: Bool) {
    self.source = source
    self.isEditable = isEditable
    let metadata = BookmarksManager.shared().waypointProperties(for: bookmark.bookmarkId)
    conditions = TrailConditions(properties: metadata)
    id = bookmark.bookmarkId
    coordinate = bookmark.locationCoordinate
    kind = metadata["kind"].flatMap(PointKind.init(rawValue:)) ??
      PointKind.inferred(bookmark.bookmarkName, type: bookmark.bookmarkType, icon: bookmark.bookmarkIconName)
    name = bookmark.bookmarkName.isEmpty ? kind.title : bookmark.bookmarkName
    if let raw = metadata["altitude"], let height = Double(raw), height.isFinite {
      altitude = height
    } else {
      altitude = nil
    }
  }

  fileprivate func distance(from location: CLLocation) -> CLLocationDistance {
    location.distance(from: CLLocation(latitude: coordinate.latitude, longitude: coordinate.longitude))
  }
}

private enum PointStyle {
  static let pine = TrailStyle.pine
  static let orange = TrailStyle.orange
  static let paper = TrailStyle.paper
  static let ink = UIColor { $0.userInterfaceStyle == .dark ? paper : pine }
  static let background = TrailStyle.bg
  static let surface = TrailStyle.surface

  static func coordinates(_ p: CLLocationCoordinate2D) -> String {
    String(format: "%.5f, %.5f", locale: Locale(identifier: "en_US_POSIX"), p.latitude, p.longitude)
  }

  static func label(_ text: String, style: UIFont.TextStyle = .body) -> UILabel {
    let label = UILabel()
    label.styleName = TrailStyle.native
    label.text = text
    label.font = .preferredFont(forTextStyle: style)
    label.adjustsFontForContentSizeCategory = true
    label.numberOfLines = 0
    label.textColor = ink
    return label
  }

  static func button(_ text: String, symbol: String? = nil, image: UIImage? = nil, primary: Bool = false,
                     action: @escaping () -> Void) -> UIButton {
    var config = UIButton.Configuration.filled()
    config.baseForegroundColor = primary ? pine : ink
    config.baseBackgroundColor = primary ? orange : surface
    config.cornerStyle = .large
    config.title = text
    config.titleAlignment = .center
    config.image = image ?? symbol.flatMap { UIImage(systemName: $0) }
    config.imagePadding = 8
    config.titleLineBreakMode = .byWordWrapping
    config.contentInsets = NSDirectionalEdgeInsets(top: 12, leading: 12, bottom: 12, trailing: 12)
    let button = UIButton(configuration: config, primaryAction: nil)
    button.addAction(UIAction { _ in action() }, for: .touchUpInside)
    button.heightAnchor.constraint(greaterThanOrEqualToConstant: 48).isActive = true
    return button
  }

  static func configure(_ controller: UIViewController) {
    controller.view.backgroundColor = background
  }
}

final class DirtRoamPoints: DirtRoamPage, BookmarksObserver {
  private let manager = BookmarksManager.shared()
  private let table = UITableView(frame: .zero, style: .insetGrouped)
  private struct Section {
    let title: String
    var points: [DirtRoamPoint]
  }

  private var sections: [Section] = []
  private var location: CLLocation?
  private var refreshPending = false

  private let categoryID: MWMMarkGroupID?
  private let actions = UIStackView()
  private lazy var filterButton = PointStyle.button(DRL("dirtroam_w_filter_all_points"), symbol: "line.3.horizontal.decrease.circle") {
    [weak self] in
    guard let self else { return }
    DirtRoamPointFilter.present(from: self)
  }
  private lazy var mapButton = PointStyle.button(DRL("dirtroam_w_show_on_map"), symbol: "map", primary: true) { [weak self] in
    self?.returnToDirtRoamMap {
      NotificationCenter.default.post(name: Notification.Name("DirtRoam.action"), object: "showFilteredPoints")
    }
  }

  init(categoryID: MWMMarkGroupID? = nil) {
    self.categoryID = categoryID
    super.init(nibName: nil, bundle: nil)
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) { fatalError() }

  /// Main-thread snapshots for the map. Hidden collections stay accessible in the list only.
  static func pins(visibleOnly: Bool = true, categoryID: MWMMarkGroupID? = nil,
                   matching ids: Set<UInt64>? = nil) -> [DirtRoamPoint] {
    collections(visibleOnly: visibleOnly, categoryID: categoryID, matching: ids).flatMap(\.points)
  }

  private static func collections(visibleOnly: Bool, categoryID: MWMMarkGroupID? = nil,
                                  matching ids: Set<UInt64>? = nil) -> [Section] {
    let manager = BookmarksManager.shared()
    guard manager.areBookmarksLoaded() else { return [] }
    if ids?.isEmpty == true { return [] }
    let local = Set(manager.waypointCategories().map(\.categoryId))
    // Group by collection identity, not a name which might be shared by two imported files.
    return manager.sortedUserCategories().compactMap { group -> Section? in
      if let categoryID, categoryID != group.categoryId { return nil }
      guard !visibleOnly || group.isVisible, group.bookmarksCount > 0 else { return nil }
      let source = local.contains(group.categoryId) ? DRL("dirtroam_w_personal_points") : group.title
      let points = group.bookmarks.compactMap { bookmark -> DirtRoamPoint? in
        if let ids, !ids.contains(bookmark.bookmarkId) { return nil }
        return DirtRoamPoint(bookmark, source: source, isEditable: manager.canEditTrailPoint(bookmark.bookmarkId))
      }
      guard !points.isEmpty else { return nil }
      return Section(title: source, points: points)
    }
  }

  override func viewDidLoad() {
    super.viewDidLoad()
    PointStyle.configure(self)
    title = DRL("dirtroam_w_points")
    navigationItem.largeTitleDisplayMode = .never
    if categoryID == nil {
      navigationItem.configureDirtRoamRoot(title: DRL("dirtroam_w_points"))
      navigationItem.rightBarButtonItem = UIBarButtonItem(image: TrailStyle.markPin,
                                                          style: .plain, target: self, action: #selector(mark))
      navigationItem.rightBarButtonItem?.accessibilityLabel = DRL("dirtroam_w_mark")
      navigationItem.rightBarButtonItem?.tintColor = TrailStyle.accent
      filterButton.accessibilityIdentifier = "DirtRoam.pointSources"
      filterButton.accessibilityHint = DRL("dirtroam_w_filter_hint")
      mapButton.accessibilityIdentifier = "DirtRoam.showFilteredPoints"
      actions.spacing = 10
      actions.distribution = .fillEqually
      actions.translatesAutoresizingMaskIntoConstraints = false
      for button in [filterButton, mapButton] {
        button.configuration?.titleTextAttributesTransformer = UIConfigurationTextAttributesTransformer { attributes in
          var text = attributes
          text.font = UIFontMetrics(forTextStyle: .subheadline).scaledFont(for: .systemFont(ofSize: 15, weight: .semibold))
          return text
        }
        button.configuration?.contentInsets = .init(top: 9, leading: 8, bottom: 9, trailing: 8)
        actions.addArrangedSubview(button)
      }
      view.addSubview(actions)
      let safe = view.safeAreaLayoutGuide
      NSLayoutConstraint.activate([
        actions.topAnchor.constraint(equalTo: safe.topAnchor, constant: 8),
        actions.leadingAnchor.constraint(equalTo: safe.leadingAnchor, constant: 20),
        actions.trailingAnchor.constraint(equalTo: safe.trailingAnchor, constant: -20)
      ])
      NotificationCenter.default.addObserver(self, selector: #selector(filterChanged),
                                             name: Notification.Name("DirtRoam.pointFilter"), object: nil)
    }
    table.styleName = TrailStyle.native
    table.translatesAutoresizingMaskIntoConstraints = false
    table.backgroundColor = TrailStyle.bg
    table.separatorInset = UIEdgeInsets(top: 0, left: 64, bottom: 0, right: 14)
    table.separatorColor = PointStyle.ink.withAlphaComponent(0.1)
    table.sectionHeaderTopPadding = 0
    table.estimatedSectionHeaderHeight = 46
    table.sectionHeaderHeight = UITableView.automaticDimension
    table.sectionFooterHeight = 8
    table.delegate = self
    table.dataSource = self
    table.estimatedRowHeight = 60
    table.rowHeight = UITableView.automaticDimension
    view.addSubview(table)
    let top = categoryID == nil ? actions.bottomAnchor : view.safeAreaLayoutGuide.topAnchor
    NSLayoutConstraint.activate([
      table.leadingAnchor.constraint(equalTo: view.leadingAnchor),
      table.trailingAnchor.constraint(equalTo: view.trailingAnchor),
      table.topAnchor.constraint(equalTo: top),
      table.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor)
    ])
    if categoryID == nil { DirtRoamTabs.attach(to: self, selected: .points) }
    manager.add(self)
  }

  deinit { manager.remove(self) }

  override func viewWillAppear(_ animated: Bool) {
    super.viewWillAppear(animated)
    reload()
    LocationManager.add(observer: self)
  }

  override func viewDidDisappear(_ animated: Bool) {
    super.viewDidDisappear(animated)
    LocationManager.remove(observer: self)
  }

  override func viewWillLayoutSubviews() {
    super.viewWillLayoutSubviews()
    guard categoryID == nil else { return }
    let narrow = view.safeAreaLayoutGuide.layoutFrame.width < 380
    let stacked = traitCollection.preferredContentSizeCategory > .extraLarge || narrow
    let axis: NSLayoutConstraint.Axis = stacked ? .vertical : .horizontal
    if actions.axis != axis { actions.axis = axis }
  }

  @objc private func filterChanged() {
    reload()
    table.setContentOffset(CGPoint(x: 0, y: -table.adjustedContentInset.top), animated: false)
  }

  @objc private func mark() { DirtRoamMark.presentCard(from: self) }

  func onBookmarksLoadFinished() { onBookmarksChanged() }
  func onBookmarksDeleted(_: [NSNumber]) { onBookmarksChanged() }

  func onBookmarksChanged() {
    guard !refreshPending else { return }
    refreshPending = true
    DispatchQueue.main.async { [weak self] in
      self?.refreshPending = false
      self?.reload()
    }
  }

  private func reload() {
    location = Self.recentLocation(LocationManager.lastLocation())
    if let categoryID {
      // Route details always show their own waypoints, independent of the main map filter.
      sections = Self.collections(visibleOnly: false, categoryID: categoryID)
    } else {
      let filter = DirtRoamPointFilter.listFilter()
      sections = Self.collections(visibleOnly: false, matching: filter.ids)
      var config = filterButton.configuration
      config?.title = filter.summary
      config?.baseBackgroundColor = filter.ids == nil ? PointStyle.surface : TrailStyle.pageIcon.withAlphaComponent(0.14)
      filterButton.configuration = config
      mapButton.isEnabled = !sections.isEmpty
    }
    if let location {
      for index in sections.indices {
        sections[index].points.sort { $0.distance(from: location) < $1.distance(from: location) }
      }
    }
    table.reloadData()
    if !manager.areBookmarksLoaded() {
      let spinner = UIActivityIndicatorView(style: .medium)
      spinner.startAnimating()
      table.backgroundView = spinner
    } else {
      table.backgroundView = sections.isEmpty ? emptyView() : UIView()
    }
    table.backgroundView?.backgroundColor = TrailStyle.bg
  }

  override func viewDidAppear(_ animated: Bool) {
    super.viewDidAppear(animated)
    view.backgroundColor = TrailStyle.bg
    table.backgroundColor = TrailStyle.bg
    table.backgroundView?.backgroundColor = TrailStyle.bg
  }

  private func emptyView() -> UIView {
    let holder = UIView()
    let filtered = categoryID == nil && DirtRoamPointFilter.isActive
    let title = PointStyle.label(filtered ? DRL("dirtroam_w_none_selected") : DRL("dirtroam_w_points_missing"), style: .title2)
    let subtitle = PointStyle.label(filtered ? DRL("dirtroam_w_empty_filtered")
      : DRL("dirtroam_w_empty_hint"))
    title.textAlignment = .center
    subtitle.textAlignment = .center
    subtitle.textColor = .secondaryLabel
    let image = filtered ? UIImage(systemName: "line.3.horizontal.decrease.circle")
      : TrailStyle.markPin.withRenderingMode(.alwaysTemplate)
    let button = PointStyle.button(filtered ? DRL("dirtroam_w_choose_routes") : DRL("dirtroam_w_mark"), image: image, primary: true) {
      [weak self] in
      guard let self else { return }
      if filtered { DirtRoamPointFilter.present(from: self) } else { self.mark() }
    }
    button.isHidden = categoryID != nil
    let stack = UIStackView(arrangedSubviews: [title, subtitle, button])
    stack.axis = .vertical
    stack.spacing = 16
    stack.translatesAutoresizingMaskIntoConstraints = false
    holder.addSubview(stack)
    NSLayoutConstraint.activate([
      stack.centerXAnchor.constraint(equalTo: holder.centerXAnchor),
      stack.centerYAnchor.constraint(equalTo: holder.centerYAnchor),
      stack.widthAnchor.constraint(equalTo: holder.widthAnchor, multiplier: 0.78)
    ])
    return holder
  }
}

extension DirtRoamPoints: MWMLocationObserver {
  // Browsing may use a recent fix. Recording still requires a fresh, high-accuracy snapshot.
  private static func recentLocation(_ fix: CLLocation?) -> CLLocation? {
    guard let fix, CLLocationCoordinate2DIsValid(fix.coordinate),
          (0 ... 120).contains(-fix.timestamp.timeIntervalSinceNow),
          (0 ... 100).contains(fix.horizontalAccuracy) else { return nil }
    return fix
  }

  func onLocationUpdate(_ update: CLLocation) {
    guard let fix = Self.recentLocation(update) else { return }
    if let location, fix.distance(from: location) < 5 { return }
    location = fix
    updateVisibleDistances()
  }

  func onLocationError(_ error: MWMLocationStatus) {
    location = nil
    updateVisibleDistances()
  }

  private func updateVisibleDistances() {
    // Keep positions stable as GPS readings arrive while the user is scrolling.
    for path in table.indexPathsForVisibleRows ?? [] {
      guard let cell = table.cellForRow(at: path), sections.indices.contains(path.section),
            sections[path.section].points.indices.contains(path.row) else { continue }
      let row = content(for: sections[path.section].points[path.row])
      cell.contentConfiguration = row
      cell.accessibilityValue = row.secondaryText
    }
  }
}

extension DirtRoamPoints: UITableViewDataSource, UITableViewDelegate {
  func numberOfSections(in tableView: UITableView) -> Int { sections.count }

  func tableView(_ tableView: UITableView, numberOfRowsInSection section: Int) -> Int {
    sections[section].points.count
  }

  func tableView(_ tableView: UITableView, viewForHeaderInSection section: Int) -> UIView? {
    let group = sections[section]
    let title = PointStyle.label(group.title, style: .headline)
    title.accessibilityTraits = .header
    title.numberOfLines = 2
    title.lineBreakMode = .byTruncatingTail
    let count = PointStyle.label(String(group.points.count), style: .subheadline)
    count.textColor = .secondaryLabel
    count.setContentHuggingPriority(.required, for: .horizontal)
    count.setContentCompressionResistancePriority(.required, for: .horizontal)
    let row = UIStackView(arrangedSubviews: [title, count])
    row.spacing = 12
    row.alignment = .center
    row.isLayoutMarginsRelativeArrangement = true
    row.directionalLayoutMargins = NSDirectionalEdgeInsets(top: 14, leading: 20, bottom: 10, trailing: 20)
    row.backgroundColor = TrailStyle.bg
    return row
  }

  private func content(for point: DirtRoamPoint) -> UIListContentConfiguration {
    var content: UIListContentConfiguration = point.trailSummary == nil ? .valueCell() : .subtitleCell()
    content.text = point.name
    content.textProperties.font = .preferredFont(forTextStyle: .body)
    content.textProperties.numberOfLines = 2
    content.textProperties.color = PointStyle.ink
    let distance = location.map { DistanceFormatter.distanceString(fromMeters: point.distance(from: $0)) }
    content.secondaryText = [point.conditions.details, distance].compactMap { $0 }.joined(separator: " · ")
    content.secondaryTextProperties.font = .preferredFont(forTextStyle: .subheadline)
    content.secondaryTextProperties.color = .secondaryLabel
    content.secondaryTextProperties.numberOfLines = point.trailSummary == nil ? 1 : 0
    content.image = point.badge
    content.imageProperties.maximumSize = CGSize(width: 36, height: 36)
    content.imageProperties.reservedLayoutSize = CGSize(width: 36, height: 36)
    content.imageToTextPadding = 12
    content.directionalLayoutMargins = NSDirectionalEdgeInsets(top: 11, leading: 16, bottom: 11, trailing: 0)
    return content
  }

  func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
    let cell = tableView.dequeueReusableCell(withIdentifier: "point") ??
      UITableViewCell(style: .value1, reuseIdentifier: "point")
    let point = sections[indexPath.section].points[indexPath.row]
    cell.styleName = TrailStyle.native
    let row = content(for: point)
    cell.contentConfiguration = row
    cell.accessibilityLabel = point.name == point.kindName ? point.name : point.name + ", " + point.kindName
    cell.accessibilityValue = row.secondaryText
    cell.accessoryType = .disclosureIndicator
    cell.backgroundColor = PointStyle.surface
    return cell
  }

  func tableView(_ tableView: UITableView, trailingSwipeActionsConfigurationForRowAt indexPath: IndexPath)
    -> UISwipeActionsConfiguration? {
    let point = sections[indexPath.section].points[indexPath.row]
    guard point.isEditable else { return nil }
    let edit = UIContextualAction(style: .normal, title: DRL("dirtroam_w_edit")) { [weak self] _, _, done in
      done(true)
      guard let self else { return }
      DirtRoamMark.presentCard(from: self, point: point)
    }
    edit.image = UIImage(systemName: "pencil")
    edit.backgroundColor = TrailStyle.pine
    let remove = UIContextualAction(style: .destructive, title: DRL("dirtroam_w_delete")) { [weak self] _, _, done in
      // Keep the row in the data source until the user confirms this particular bookmark.
      done(false)
      self?.requestDeletion(point)
    }
    remove.image = UIImage(systemName: "trash")
    let swipe = UISwipeActionsConfiguration(actions: [remove, edit])
    swipe.performsFirstActionWithFullSwipe = false
    return swipe
  }

  func tableView(_ tableView: UITableView, contextMenuConfigurationForRowAt indexPath: IndexPath,
                 point location: CGPoint) -> UIContextMenuConfiguration? {
    let point = sections[indexPath.section].points[indexPath.row]
    guard point.isEditable else { return nil }
    return UIContextMenuConfiguration(identifier: nil, previewProvider: nil) { [weak self] _ in
      let edit = UIAction(title: DRL("dirtroam_w_edit"), image: UIImage(systemName: "pencil")) { [weak self] _ in
        guard let self else { return }
        DirtRoamMark.presentCard(from: self, point: point)
      }
      let remove = UIAction(title: DRL("dirtroam_w_delete"), image: UIImage(systemName: "trash"),
                            attributes: .destructive) { [weak self] _ in self?.requestDeletion(point) }
      return UIMenu(title: point.name, children: [edit, remove])
    }
  }

  private func requestDeletion(_ point: DirtRoamPoint) {
    DirtRoamMark.confirmDeletion(of: point, from: self) { [weak self] in self?.reload() }
  }

  func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
    tableView.deselectRow(at: indexPath, animated: true)
    let point = sections[indexPath.section].points[indexPath.row]
    guard manager.hasBookmark(point.id) else { reload(); return }
    DirtRoamMark.presentCard(from: self, point: point)
  }
}

/// A nil point starts a new capture. Existing bookmarks keep their own coordinates throughout editing.
final class DirtRoamMark: DirtRoamPage, UITextFieldDelegate, UIAdaptivePresentationControllerDelegate {
  static func presentCard(from host: UIViewController, point: DirtRoamPoint? = nil) {
    guard host.viewIfLoaded?.window != nil, host.presentedViewController == nil,
          host.navigationController?.presentedViewController == nil,
          host.navigationController?.transitionCoordinator == nil else { return }
    if let navigation = host.navigationController, navigation.topViewController !== host { return }

    // Map pins can outlive an edit. Resolve the bookmark and its current permission before displaying it.
    var current: DirtRoamPoint?
    if let point {
      let manager = BookmarksManager.shared()
      guard manager.hasBookmark(point.id) else { return }
      let group = manager.category(forBookmarkId: point.id)
      let personal = manager.waypointCategories().contains { $0.categoryId == group.categoryId }
      current = DirtRoamPoint(manager.bookmark(withId: point.id), source: personal ? DRL("dirtroam_w_personal_points") : group.title,
                              isEditable: manager.canEditTrailPoint(point.id))
    }
    let card = DirtRoamMark(point: current)
    card.host = host
    let navigation = UINavigationController(rootViewController: card)
    navigation.modalPresentationStyle = .pageSheet
    navigation.navigationBar.styleName = TrailStyle.native
    navigation.navigationBar.tintColor = TrailStyle.accent
    navigation.view.backgroundColor = TrailStyle.bg
    if let sheet = navigation.sheetPresentationController {
      sheet.detents = [.medium(), .large()]
      let expanded = host.traitCollection.preferredContentSizeCategory.isAccessibilityCategory ||
        current?.kind.supportsDifficulty == true
      sheet.selectedDetentIdentifier = expanded ? .large : .medium
      sheet.prefersGrabberVisible = true
      sheet.prefersEdgeAttachedInCompactHeight = true
      sheet.preferredCornerRadius = 24
    }
    navigation.presentationController?.delegate = card
    host.present(navigation, animated: true)
  }

  private weak var host: UIViewController?
  private let manager = BookmarksManager.shared()
  private let point: DirtRoamPoint?
  private var captured: CLLocation?
  private var kind: PointKind
  private let choices = TrailPointGrid()
  private lazy var conditions = TrailConditionsView(initial: point?.conditions ?? TrailConditions())
  private let saveButton = UIButton(type: .custom)
  private let signal = UIImageView()
  private let kindHeader = UIStackView()
  private var quickTypes = PointKind.quick
  private var saving = false
  private var originalNote = ""
  private let locationLabel = PointStyle.label("", style: .subheadline)
  private let name = UITextField()
  private let note = UITextView()
  private let scroll = UIScrollView()
  private let stack = UIStackView()

  private init(point: DirtRoamPoint?) {
    self.point = point
    kind = point?.kind ?? .free
    // Take the snapshot before presentation, not after the user has driven past the point.
    if point == nil { captured = CarPlayLocation.reliableFix(LocationManager.lastLocation()) }
    super.init(nibName: nil, bundle: nil)
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) { fatalError() }

  override func viewDidLoad() {
    super.viewDidLoad()
    PointStyle.configure(self)
    if let point {
      title = point.isEditable ? DRL("dirtroam_w_edit_point") : DRL("dirtroam_w_saved")
    } else {
      title = DRL("dirtroam_w_mark")
    }
    navigationItem.leftBarButtonItem = UIBarButtonItem(barButtonSystemItem: .close, target: self,
                                                       action: #selector(closeCard))
    navigationItem.leftBarButtonItem?.accessibilityLabel = DRL("dirtroam_w_close")
    if point?.isEditable != false {
      saveButton.styleName = TrailStyle.native
      saveButton.accessibilityIdentifier = "point.save"
      saveButton.setTitle(DRL("dirtroam_w_save"), for: .normal)
      saveButton.setTitleColor(TrailStyle.pine, for: .normal)
      saveButton.setTitleColor(TrailStyle.pine.withAlphaComponent(0.7), for: .highlighted)
      saveButton.setTitleColor(.secondaryLabel, for: .disabled)
      saveButton.titleLabel?.font = .systemFont(ofSize: 16, weight: .semibold)
      saveButton.titleLabel?.adjustsFontSizeToFitWidth = true
      saveButton.titleLabel?.minimumScaleFactor = 0.8
      saveButton.addTarget(self, action: #selector(save), for: .touchUpInside)
      saveButton.layer.cornerRadius = 22
      saveButton.widthAnchor.constraint(equalToConstant: 92).isActive = true
      saveButton.heightAnchor.constraint(equalToConstant: 44).isActive = true
      let item = UIBarButtonItem(customView: saveButton)
      if #available(iOS 26.0, *) { item.hidesSharedBackground = true }
      navigationItem.rightBarButtonItem = item
    }
    setupLayout()
    if let point, !point.isEditable {
      let badge = UIImageView(image: point.badge)
      let label = PointStyle.label(point.kindName, style: .headline)
      let header = UIStackView(arrangedSubviews: [badge, label])
      header.spacing = 12
      header.alignment = .center
      badge.widthAnchor.constraint(equalToConstant: 40).isActive = true
      stack.addArrangedSubview(header)
    }
    if let point {
      name.text = point.name
      if manager.hasBookmark(point.id) {
        note.text = manager.description(forBookmarkId: point.id)
        originalNote = note.text ?? ""
      }
    }
    locationLabel.adjustsFontForContentSizeCategory = true
    locationLabel.textColor = .secondaryLabel
    if point == nil {
      addLocation()
    } else {
      if let point, point.isEditable {
        let source = PointStyle.label(point.source, style: .footnote)
        source.textColor = .secondaryLabel
        stack.addArrangedSubview(source)
        stack.setCustomSpacing(4, after: source)
      }
      stack.addArrangedSubview(locationLabel)
      stack.addArrangedSubview(PointStyle.button(DRL("dirtroam_w_show_on_map"), symbol: "map.fill") { [weak self] in
        self?.locate()
      })
    }
    if let point, !point.isEditable {
      stack.addArrangedSubview(PointStyle.label(point.name, style: .title2))
      let route = PointStyle.label(point.source, style: .subheadline)
      route.textColor = .secondaryLabel
      stack.addArrangedSubview(route)
      if let details = point.conditions.details {
        stack.addArrangedSubview(PointStyle.label(details, style: .headline))
      }
      if let description = note.text, !description.isEmpty {
        stack.addArrangedSubview(PointStyle.label(description))
      }
    } else {
      if point != nil { addNameField() }
      addChoices()
      conditions.show(for: kind)
      stack.addArrangedSubview(conditions)
      stack.setCustomSpacing(18, after: conditions)
      if point == nil { addNameField() }
      addNoteField()
    }
    if point?.isEditable == true {
      let remove = PointStyle.button(DRL("dirtroam_w_delete_point"), symbol: "trash") { [weak self] in self?.confirmDelete() }
      remove.configuration?.baseForegroundColor = .systemRed
      stack.addArrangedSubview(remove)
    }
    refreshFields()
  }

  override func viewDidAppear(_ animated: Bool) {
    super.viewDidAppear(animated)
    view.backgroundColor = TrailStyle.bg
  }

  private func setupLayout() {
    scroll.translatesAutoresizingMaskIntoConstraints = false
    scroll.keyboardDismissMode = .interactive
    view.addSubview(scroll)
    stack.axis = .vertical
    stack.spacing = 10
    stack.translatesAutoresizingMaskIntoConstraints = false
    scroll.addSubview(stack)
    let content = scroll.contentLayoutGuide
    let width = stack.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor, constant: -32)
    width.priority = UILayoutPriority(999)
    // The keyboard guide stays in the window while the sheet slides offscreen.
    let keyboard = scroll.bottomAnchor.constraint(equalTo: view.keyboardLayoutGuide.topAnchor)
    keyboard.priority = UILayoutPriority(999)
    NSLayoutConstraint.activate([
      scroll.leadingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.leadingAnchor),
      scroll.trailingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.trailingAnchor),
      scroll.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor),
      scroll.bottomAnchor.constraint(lessThanOrEqualTo: view.safeAreaLayoutGuide.bottomAnchor),
      scroll.heightAnchor.constraint(greaterThanOrEqualToConstant: 0),
      keyboard,
      content.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor),
      stack.centerXAnchor.constraint(equalTo: content.centerXAnchor),
      stack.topAnchor.constraint(equalTo: content.topAnchor, constant: 4),
      stack.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -24),
      stack.widthAnchor.constraint(lessThanOrEqualTo: scroll.frameLayoutGuide.widthAnchor, constant: -32),
      stack.widthAnchor.constraint(lessThanOrEqualToConstant: 500),
      width
    ])
  }

  private func addLocation() {
    signal.contentMode = .scaleAspectFit
    signal.widthAnchor.constraint(equalToConstant: 20).isActive = true
    let refresh = UIButton(type: .system)
    refresh.styleName = TrailStyle.native
    refresh.tintColor = TrailStyle.ink
    refresh.setImage(UIImage(systemName: "arrow.clockwise"), for: .normal)
    refresh.accessibilityLabel = DRL("dirtroam_w_locate")
    refresh.addAction(UIAction { [weak self] _ in self?.refreshLocation() }, for: .touchUpInside)
    refresh.widthAnchor.constraint(equalToConstant: 44).isActive = true
    refresh.heightAnchor.constraint(equalToConstant: 44).isActive = true
    let row = UIStackView(arrangedSubviews: [signal, locationLabel, refresh])
    row.backgroundColor = TrailStyle.surface
    row.alignment = .center
    row.spacing = 10
    row.isLayoutMarginsRelativeArrangement = true
    row.directionalLayoutMargins = NSDirectionalEdgeInsets(top: 4, leading: 14, bottom: 4, trailing: 2)
    row.layer.cornerRadius = 15
    row.layer.cornerCurve = .continuous
    stack.addArrangedSubview(row)
    stack.setCustomSpacing(4, after: row)
    LocationManager.add(observer: self)
    if captured == nil, !LocationManager.isLocationProhibited(), !LocationManager.isStarted() { LocationManager.start() }
  }

  private func addChoices() {
    let label = PointStyle.label(DRL("dirtroam_w_type"), style: .headline)
    label.accessibilityTraits = .header
    let all = UIButton(type: .system)
    var config = UIButton.Configuration.plain()
    config.title = DRL("dirtroam_w_all_types", PointKind.allCases.count)
    config.image = UIImage(systemName: "chevron.forward")
    config.preferredSymbolConfigurationForImage = .init(pointSize: 12, weight: .bold)
    config.imagePlacement = .trailing
    config.imagePadding = 5
    config.baseForegroundColor = UIColor { $0.userInterfaceStyle == .dark ? TrailStyle.orange : .init(red: 0.67, green: 0.25, blue: 0.04, alpha: 1) }
    config.contentInsets = .init(top: 4, leading: 4, bottom: 4, trailing: 0)
    config.titleTextAttributesTransformer = UIConfigurationTextAttributesTransformer { incoming in
      var out = incoming
      out.font = UIFontMetrics(forTextStyle: .subheadline).scaledFont(for: .systemFont(ofSize: 15, weight: .semibold))
      return out
    }
    all.styleName = TrailStyle.native
    all.contentHorizontalAlignment = .trailing
    all.configuration = config
    all.accessibilityIdentifier = "point.allTypes"
    all.heightAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
    all.addAction(UIAction { [weak self] _ in self?.showCatalog() }, for: .touchUpInside)
    kindHeader.addArrangedSubview(label)
    kindHeader.addArrangedSubview(all)
    kindHeader.spacing = 4
    stack.addArrangedSubview(kindHeader)
    stack.setCustomSpacing(2, after: kindHeader)
    stack.addArrangedSubview(choices)
    stack.setCustomSpacing(18, after: choices)
    rebuildChoices()
  }

  private func rebuildChoices() {
    let size = traitCollection.preferredContentSizeCategory
    kindHeader.axis = size >= .extraExtraLarge ? .vertical : .horizontal
    kindHeader.alignment = kindHeader.axis == .vertical ? .leading : .center
    // Keep the current category visible even after returning from the full catalog.
    quickTypes = PointKind.quick
    if !quickTypes.contains(kind) { quickTypes[quickTypes.count - 2] = kind }
    choices.configure(quickTypes, selected: kind, size: size) { [weak self] choice in self?.select(choice) }
  }

  override func traitCollectionDidChange(_ previous: UITraitCollection?) {
    super.traitCollectionDidChange(previous)
    if isViewLoaded, point?.isEditable != false, previous?.preferredContentSizeCategory != traitCollection.preferredContentSizeCategory {
      rebuildChoices()
    }
  }

  private func showCatalog() {
    view.endEditing(true)
    let page = TrailPointCatalog()
    page.selected = kind
    page.choose = { [weak self] choice in self?.select(choice) }
    if let sheet = navigationController?.sheetPresentationController {
      sheet.animateChanges { sheet.selectedDetentIdentifier = .large }
    }
    navigationController?.pushViewController(page, animated: true)
  }

  private func select(_ choice: PointKind) {
    guard kind != choice else { return }
    if let point, point.name == point.kindName, name.text == kind.title { name.text = choice.title }
    view.endEditing(true)
    kind = choice
    conditions.show(for: choice)
    if choice.supportsDifficulty, let sheet = navigationController?.sheetPresentationController {
      sheet.animateChanges { sheet.selectedDetentIdentifier = .large }
    }
    if !quickTypes.contains(choice) || quickTypes != PointKind.quick { rebuildChoices() }
    UISelectionFeedbackGenerator().selectionChanged()
    refreshFields()
  }

  private func addNameField() {
    let title = PointStyle.label(point == nil ? DRL("dirtroam_w_optional_name") : DRL("dirtroam_w_name"), style: .subheadline)
    stack.addArrangedSubview(title)
    stack.setCustomSpacing(6, after: title)
    name.font = .preferredFont(forTextStyle: .body)
    name.adjustsFontForContentSizeCategory = true
    name.accessibilityLabel = title.text
    name.borderStyle = .none
    name.leftView = UIView(frame: CGRect(x: 0, y: 0, width: 14, height: 1))
    name.leftViewMode = .always
    name.clearButtonMode = .whileEditing
    name.returnKeyType = .done
    name.delegate = self
    name.heightAnchor.constraint(greaterThanOrEqualToConstant: 48).isActive = true
    stack.addArrangedSubview(name)
  }

  private func addNoteField() {
    let noteTitle = PointStyle.label(DRL("dirtroam_w_note"), style: .subheadline)
    stack.addArrangedSubview(noteTitle)
    stack.setCustomSpacing(6, after: noteTitle)
    note.accessibilityLabel = noteTitle.text
    note.font = .preferredFont(forTextStyle: .body)
    note.adjustsFontForContentSizeCategory = true
    note.textContainerInset = UIEdgeInsets(top: 12, left: 9, bottom: 12, right: 9)
    let lineHeight = UIFont.preferredFont(forTextStyle: .body).lineHeight
    note.heightAnchor.constraint(greaterThanOrEqualToConstant: max(80, lineHeight * 2 + 24)).isActive = true
    stack.addArrangedSubview(note)
    for field in [name as UIView, note] {
      field.styleName = TrailStyle.native
      field.backgroundColor = PointStyle.surface
      field.tintColor = PointStyle.ink
      field.layer.cornerRadius = 12
      field.layer.cornerCurve = .continuous
      field.clipsToBounds = true
    }
    name.textColor = PointStyle.ink
    note.textColor = PointStyle.ink
    let toolbar = UIToolbar()
    toolbar.items = [UIBarButtonItem(barButtonSystemItem: .flexibleSpace, target: nil, action: nil),
                     UIBarButtonItem(barButtonSystemItem: .done, target: self, action: #selector(dismissKeyboard))]
    toolbar.sizeToFit()
    note.inputAccessoryView = toolbar
  }

  @objc private func dismissKeyboard() { view.endEditing(true) }

  func textFieldShouldReturn(_ textField: UITextField) -> Bool {
    textField.resignFirstResponder()
  }

  private func refreshLocation() {
    guard !LocationManager.isLocationProhibited() else {
      captured = nil
      refreshFields()
      LocationManager.checkLocationStatus()
      return
    }
    if !LocationManager.isStarted() { LocationManager.start() }
    captured = CarPlayLocation.reliableFix(LocationManager.lastLocation())
    refreshFields()
  }

  private func refreshFields() {
    choices.select(kind)
    signal.image = UIImage(systemName: captured == nil ? "location.slash.fill" : "location.fill")
    signal.tintColor = captured == nil ? .secondaryLabel : TrailStyle.accent
    name.placeholder = kind.title
    let canSave = point != nil || captured != nil
    saveButton.isEnabled = canSave && !saving
    saveButton.backgroundColor = saveButton.isEnabled ? TrailStyle.orange : .tertiarySystemFill
    guard let coordinate = point?.coordinate ?? captured?.coordinate else {
      locationLabel.text = DRL("dirtroam_w_gps_unavailable")
      return
    }
    var details: [String] = []
    if let fix = captured {
      let accuracy = DistanceFormatter.distanceString(fromMeters: fix.horizontalAccuracy)
      details.append(DRL("dirtroam_w_gps_accuracy", accuracy))
    }
    if let height = point?.altitude ?? captured.flatMap({ CarPlayLocation.altitude($0, now: $0.timestamp) }) {
      let value = AltitudeFormatter.altitudeString(fromMeters: height)
      details.append(DRL("dirtroam_w_altitude", value))
    }
    locationLabel.text = [PointStyle.coordinates(coordinate), details.joined(separator: " · ")]
      .filter { !$0.isEmpty }.joined(separator: "\n")
  }

  private var hasChanges: Bool {
    guard point?.isEditable != false else { return false }
    return (name.text ?? "") != (point?.name ?? "") || (note.text ?? "") != originalNote ||
      kind != (point?.kind ?? .free) || conditions.hasChanges
  }

  func presentationControllerShouldDismiss(_ presentationController: UIPresentationController) -> Bool {
    !saving && !hasChanges
  }

  func presentationControllerDidAttemptToDismiss(_ presentationController: UIPresentationController) {
    closeCard()
  }

  @objc private func closeCard() {
    requestClose()
  }

  private func requestClose(completion: (() -> Void)? = nil) {
    guard !saving, presentedViewController == nil else { return }
    guard hasChanges else { finish(completion: completion); return }
    let alert = UIAlertController(title: DRL("dirtroam_w_discard_prompt"), message: nil, preferredStyle: .alert)
    alert.addAction(UIAlertAction(title: DRL("dirtroam_w_keep_editing"), style: .cancel))
    alert.addAction(UIAlertAction(title: DRL("dirtroam_w_discard"), style: .destructive) { [weak self] _ in
      self?.finish(completion: completion)
    })
    present(alert, animated: true)
  }

  private func finish(completion: (() -> Void)? = nil) {
    view.endEditing(true)
    navigationController?.presentingViewController?.dismiss(animated: true, completion: completion)
  }

  private func missingPoint() {
    let alert = UIAlertController(title: DRL("dirtroam_w_missing"), message: nil, preferredStyle: .alert)
    alert.addAction(UIAlertAction(title: L("ok"), style: .default) { [weak self] _ in self?.finish() })
    present(alert, animated: true)
  }

  private func locate() {
    guard let host, let id = point?.id, manager.hasBookmark(id) else { missingPoint(); return }
    requestClose { [weak host] in
      guard let host, let map = MapViewController.shared() else { return }
      // The sheet has a separate navigation controller. Only pop the host stack after dismissal.
      if host === map {
        center(id)
      } else {
        host.returnToDirtRoamMap { center(id) }
      }
    }

    func center(_ id: UInt64) {
      let manager = BookmarksManager.shared()
      guard manager.hasBookmark(id) else { return }
      // Showing the bookmark through the core selects it, which would reopen its details.
      DirtRoamPointFilter.includePoint(id)
      MapViewController.shared()?.centerDirtRoamPoint(at: manager.bookmark(withId: id).locationCoordinate)
    }
  }

  @objc private func save() {
    guard !saving, point?.isEditable != false else { return }
    let text = name.text?.trimmingCharacters(in: .whitespacesAndNewlines) ?? ""
    let title = text.isEmpty ? kind.title : text
    let description = note.text.trimmingCharacters(in: .whitespacesAndNewlines)
    let rating = conditions.value.difficulty?.rawValue
    let depth = conditions.value.depthCM.map { NSNumber(value: $0) }
    if let point {
      guard manager.hasBookmark(point.id) else { missingPoint(); return }
      saving = true
      guard manager.updateTrailPoint(point.id, title: title, kind: kind.rawValue, note: description,
                                   difficulty: rating, depthCM: depth) else {
        saving = false
        missingPoint()
        return
      }
    } else {
      guard let captured, !LocationManager.isLocationProhibited() else {
        self.captured = nil
        refreshFields()
        return
      }
      saving = true
      guard manager.saveWaypoint(at: captured, title: title, categoryName: L("dirtroam_waypoints"),
                                 kind: kind.rawValue, note: description, difficulty: rating, depthCM: depth) != nil else {
        saving = false
        let alert = UIAlertController(title: DRL("dirtroam_w_save_failed"), message: nil, preferredStyle: .alert)
        alert.addAction(UIAlertAction(title: L("ok"), style: .default))
        present(alert, animated: true)
        return
      }
    }
    UINotificationFeedbackGenerator().notificationOccurred(.success)
    finish()
  }

  private func confirmDelete() {
    guard let point else { return }
    Self.confirmDeletion(of: point, from: self) { [weak self] in self?.finish() }
  }

  static func confirmDeletion(of point: DirtRoamPoint, from host: UIViewController, completion: @escaping () -> Void) {
    guard point.isEditable, host.presentedViewController == nil else { return }
    let message = DRL("dirtroam_w_delete_hint", point.source)
    let alert = UIAlertController(title: DRL("dirtroam_w_delete_prompt", point.name), message: message, preferredStyle: .alert)
    alert.addAction(UIAlertAction(title: DRL("dirtroam_w_cancel"), style: .cancel))
    alert.addAction(UIAlertAction(title: DRL("dirtroam_w_delete"), style: .destructive) { _ in
      guard BookmarksManager.shared().deleteTrailPoint(point.id) else {
        Toast.show(withText: DRL("dirtroam_w_delete_failed"))
        return
      }
      completion()
    })
    host.present(alert, animated: true)
  }
}

extension DirtRoamMark: MWMLocationObserver {
  func onLocationUpdate(_ update: CLLocation) {
    // Freeze the first reliable reading. Later GPS updates must not move the marker while typing.
    guard point == nil, captured == nil, !LocationManager.isLocationProhibited(),
          let fix = CarPlayLocation.reliableFix(update) else { return }
    captured = fix
    refreshFields()
  }

  func onLocationError(_ error: MWMLocationStatus) {
    guard point == nil, LocationManager.isLocationProhibited() else { return }
    captured = nil
    refreshFields()
  }
}
