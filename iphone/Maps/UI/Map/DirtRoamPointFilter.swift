import UIKit

/// The pin filter is independent of track and category visibility.
final class DirtRoamPointFilter: DirtRoamPage, UITableViewDataSource, UITableViewDelegate, BookmarksObserver {
  private enum Key: Hashable {
    case personal
    case origin(String)
    case track(MWMTrackID)
    case collection(MWMMarkGroupID)

    // Text-based collections can receive different numeric IDs on the next launch.
    var persistentValue: String? {
      switch self {
      case .personal: return "personal"
      case .origin(let token): return "origin:" + token
      case .track, .collection: return nil
      }
    }

    init?(persistentValue: String) {
      if persistentValue == "personal" {
        self = .personal
      } else if persistentValue.hasPrefix("origin:") && persistentValue.count > 7 {
        self = .origin(String(persistentValue.dropFirst(7)))
      } else {
        return nil
      }
    }
  }

  private struct Source {
    let key: Key
    let title: String
    let ids: Set<UInt64>
  }

  private struct Section {
    let heading: String?
    let sources: [Source]
  }

  private static let preference = "DirtRoam.pointFilter.v1"
  // nil follows all present and future collections. An empty set explicitly hides every point.
  private static var selection: Set<Key>? = {
    guard let values = UserDefaults.standard.stringArray(forKey: preference) else { return nil }
    let keys = values.compactMap(Key.init(persistentValue:))
    return keys.count == values.count ? Set(keys) : nil
  }()

  static var isActive: Bool { selection != nil }

  static var summary: String { listFilter().summary }

  /// The point list already has its own models. Resolve its IDs and count together without rebuilding those models.
  static func listFilter() -> (ids: Set<UInt64>?, summary: String) {
    guard let selection else {
      return (nil, NSLocalizedString("dirtroam_filter_all_points", value: "Todos los puntos", comment: ""))
    }
    var ids = Set<UInt64>()
    var total = 0
    if !selection.isEmpty {
      for section in snapshot() {
        for source in section.sources {
          total += source.ids.count
          if selection.contains(source.key) { ids.formUnion(source.ids) }
        }
      }
    }
    guard !ids.isEmpty else {
      return (ids, NSLocalizedString("dirtroam_filter_no_points", value: "Ningún punto", comment: ""))
    }
    if selection == [.personal] {
      return (ids, NSLocalizedString("dirtroam_filter_mine", value: "Solo mis puntos", comment: ""))
    }
    let format = NSLocalizedString("dirtroam_filter_count", value: "%d de %d puntos", comment: "")
    return (ids, String(format: format, ids.count, total))
  }

  static func visiblePins() -> [DirtRoamPoint] {
    DirtRoamPoints.pins(visibleOnly: false, matching: listFilter().ids)
  }

  static func includePoint(_ id: UInt64) {
    guard var selection else { return }
    let sources = snapshot().flatMap(\.sources)
    guard let source = sources.first(where: { $0.ids.contains(id) }), selection.insert(source.key).inserted else { return }
    save(selection, among: sources)
  }

  private static func save(_ keys: Set<Key>, among sources: [Source]) {
    let available = Set(sources.map(\.key))
    let chosen = keys.intersection(available)
    selection = chosen == available ? nil : chosen
    let values = chosen.compactMap(\.persistentValue)
    if selection != nil, values.count == chosen.count {
      UserDefaults.standard.set(values.sorted(), forKey: preference)
    } else {
      // Avoid partially restoring a mixed selection or matching an unrelated collection after restart.
      UserDefaults.standard.removeObject(forKey: preference)
    }
    NotificationCenter.default.post(name: Notification.Name("DirtRoam.pointFilter"), object: nil)
  }

  private static func snapshot() -> [Section] {
    let manager = BookmarksManager.shared()
    guard manager.areBookmarksLoaded() else { return [] }
    let personal = Set(manager.waypointCategories().map(\.categoryId))
    let groups = manager.sortedUserCategories()
    // Include empty and hidden groups in the uniqueness check. A duplicate token cannot identify a route.
    let tokens = groups.flatMap(\.tracks).compactMap { manager.routeOrigin(for: $0.trackId) }
    let frequencies = Dictionary(grouping: tokens, by: { $0 }).mapValues(\.count)
    var mine = Set<UInt64>()
    var routes = [Source]()
    var other = [Source]()
    for group in groups where group.bookmarksCount > 0 {
      var ids = Set(manager.bookmarkIds(forCategory: group.categoryId).map(\.uint64Value))
      if personal.contains(group.categoryId) {
        mine.formUnion(ids)
        continue
      }
      let tracks = group.tracks
      for track in tracks {
        // Match the route card for a single track. Never assign shared points by name or proximity.
        let owned = tracks.count == 1 ? ids :
          ids.intersection((manager.routePointIds(for: track.trackId)["owned"] ?? []).map(\.uint64Value))
        guard !owned.isEmpty else { continue }
        ids.subtract(owned)
        let key: Key
        if let token = manager.routeOrigin(for: track.trackId), frequencies[token] == 1 {
          key = .origin(token)
        } else {
          key = .track(track.trackId)
        }
        routes.append(Source(key: key, title: track.trackName.isEmpty ? group.title : track.trackName, ids: owned))
      }
      if !ids.isEmpty {
        other.append(Source(key: .collection(group.categoryId), title: group.title, ids: ids))
      }
    }
    var sections = [Section]()
    if !mine.isEmpty {
      let title = NSLocalizedString("dirtroam_personal_points", value: "Mis puntos", comment: "")
      sections.append(Section(heading: nil, sources: [Source(key: .personal, title: title, ids: mine)]))
    }
    if !routes.isEmpty {
      // Disambiguate equal titles only for presentation. Selection always uses source keys.
      let counts = Dictionary(grouping: routes, by: \.title).mapValues(\.count)
      var ordinals = [String: Int]()
      let labeled = routes.map { source -> Source in
        guard counts[source.title, default: 0] > 1 else { return source }
        ordinals[source.title, default: 0] += 1
        let title = "\(source.title) · \(ordinals[source.title, default: 1])"
        return Source(key: source.key, title: title, ids: source.ids)
      }
      sections.append(Section(heading: L("dirtroam_routes"), sources: labeled))
    }
    if !other.isEmpty {
      let heading = NSLocalizedString("dirtroam_points_unassigned", value: "Sin ruta asignada", comment: "")
      sections.append(Section(heading: heading, sources: other))
    }
    return sections
  }

  static func present(from host: UIViewController) {
    DirtRoamPanels.presentCard(DirtRoamPointFilter(), from: host)
  }

  private var sections = [Section]()
  private var sources: [Source] { sections.flatMap(\.sources) }
  private var draft = Set<Key>()
  private let table = UITableView(frame: .zero, style: .insetGrouped)
  private let mine = UIButton(type: .system)
  private let apply = UIButton(type: .system)

  override func viewDidLoad() {
    super.viewDidLoad()
    title = NSLocalizedString("dirtroam_points_on_map", value: "Puntos en el mapa", comment: "")
    view.styleName = TrailStyle.native
    view.backgroundColor = TrailStyle.bg
    let all = UIButton(type: .system)
    let none = UIButton(type: .system)
    let tools = UIStackView(arrangedSubviews: [all, mine, none])
    tools.distribution = .fillEqually
    tools.spacing = 8
    tools.axis = traitCollection.preferredContentSizeCategory.isAccessibilityCategory ? .vertical : .horizontal
    shortcut(all, NSLocalizedString("dirtroam_select_all", value: "Todas", comment: "")) { page in
      page.draft = Set(page.sources.map(\.key))
    }
    shortcut(mine, NSLocalizedString("dirtroam_select_mine", value: "Solo míos", comment: "")) { page in
      page.draft = [.personal]
    }
    shortcut(none, NSLocalizedString("dirtroam_select_none", value: "Ninguna", comment: "")) { page in
      page.draft.removeAll()
    }

    table.styleName = TrailStyle.native
    table.backgroundColor = TrailStyle.bg
    table.separatorColor = TrailStyle.pageInk.withAlphaComponent(0.12)
    table.separatorInset.left = 50
    table.sectionHeaderTopPadding = 0
    table.sectionFooterHeight = 6
    table.estimatedRowHeight = 52
    table.rowHeight = UITableView.automaticDimension
    table.dataSource = self
    table.delegate = self
    table.register(UITableViewCell.self, forCellReuseIdentifier: "source")

    var config = UIButton.Configuration.filled()
    config.cornerStyle = .large
    config.baseBackgroundColor = TrailStyle.orange
    config.baseForegroundColor = TrailStyle.pine
    config.titleLineBreakMode = .byWordWrapping
    apply.styleName = TrailStyle.native
    apply.configuration = config
    apply.addTarget(self, action: #selector(commit), for: .touchUpInside)
    for child in [tools, table, apply] {
      child.translatesAutoresizingMaskIntoConstraints = false
      view.addSubview(child)
    }
    let safe = view.safeAreaLayoutGuide
    NSLayoutConstraint.activate([
      tools.leadingAnchor.constraint(equalTo: safe.leadingAnchor, constant: 18),
      tools.trailingAnchor.constraint(equalTo: safe.trailingAnchor, constant: -18),
      tools.topAnchor.constraint(equalTo: safe.topAnchor, constant: 8),
      table.topAnchor.constraint(equalTo: tools.bottomAnchor, constant: 4),
      table.leadingAnchor.constraint(equalTo: safe.leadingAnchor),
      table.trailingAnchor.constraint(equalTo: safe.trailingAnchor),
      table.bottomAnchor.constraint(equalTo: apply.topAnchor, constant: -8),
      apply.leadingAnchor.constraint(equalTo: tools.leadingAnchor),
      apply.trailingAnchor.constraint(equalTo: tools.trailingAnchor),
      apply.heightAnchor.constraint(greaterThanOrEqualToConstant: 50),
      apply.bottomAnchor.constraint(equalTo: safe.bottomAnchor, constant: -12)
    ])
    sections = Self.snapshot()
    draft = Self.selection ?? Set(sources.map(\.key))
    refresh()
    BookmarksManager.shared().add(self)
  }

  deinit { BookmarksManager.shared().remove(self) }

  private func shortcut(_ button: UIButton, _ title: String, action: @escaping (DirtRoamPointFilter) -> Void) {
    var config = UIButton.Configuration.filled()
    config.title = title
    config.titleLineBreakMode = .byWordWrapping
    config.baseForegroundColor = TrailStyle.pageInk
    config.baseBackgroundColor = TrailStyle.surface
    config.contentInsets = .init(top: 8, leading: 3, bottom: 8, trailing: 3)
    button.styleName = TrailStyle.native
    button.configuration = config
    button.heightAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
    button.addAction(UIAction { [weak self] _ in
      guard let self else { return }
      action(self)
      refresh()
    }, for: .touchUpInside)
  }

  private func refresh() {
    mine.isHidden = !sources.contains { $0.key == .personal }
    let count = sources.filter { draft.contains($0.key) }.reduce(0) { $0 + $1.ids.count }
    let format = count == 1
      ? NSLocalizedString("dirtroam_filter_apply_one", value: "Aplicar · %d punto", comment: "")
      : NSLocalizedString("dirtroam_filter_apply_many", value: "Aplicar · %d puntos", comment: "")
    apply.configuration?.title = String(format: format, count)
    if sections.isEmpty {
      let empty = UILabel()
      empty.text = NSLocalizedString("dirtroam_points_missing", value: "Aún no tienes puntos", comment: "")
      empty.textColor = .secondaryLabel
      empty.textAlignment = .center
      empty.numberOfLines = 0
      table.backgroundView = empty
    } else {
      table.backgroundView = nil
    }
    table.reloadData()
  }

  @objc private func commit() {
    Self.save(draft, among: sources)
    dismiss(animated: true)
  }

  func onBookmarksLoadFinished() { onBookmarksChanged() }
  func onBookmarksDeleted(_: [NSNumber]) { onBookmarksChanged() }
  func onBookmarksCategoryDeleted(_: MWMMarkGroupID) { onBookmarksChanged() }

  func onBookmarksChanged() {
    guard BookmarksManager.shared().areBookmarksLoaded() else { return }
    let wasAll = draft == Set(sources.map(\.key))
    sections = Self.snapshot()
    let available = Set(sources.map(\.key))
    draft = wasAll ? available : draft.intersection(available)
    refresh()
  }

  func numberOfSections(in tableView: UITableView) -> Int { sections.count }

  func tableView(_ tableView: UITableView, numberOfRowsInSection section: Int) -> Int {
    sections[section].sources.count
  }

  func tableView(_ tableView: UITableView, titleForHeaderInSection section: Int) -> String? {
    sections[section].heading
  }

  func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
    let source = sections[indexPath.section].sources[indexPath.row]
    let selected = draft.contains(source.key)
    let cell = tableView.dequeueReusableCell(withIdentifier: "source", for: indexPath)
    cell.styleName = TrailStyle.native
    cell.backgroundColor = TrailStyle.surface
    var content = UIListContentConfiguration.valueCell()
    content.text = source.title
    content.textProperties.numberOfLines = 0
    content.textProperties.color = TrailStyle.pageInk
    content.secondaryText = String(source.ids.count)
    content.secondaryTextProperties.color = .secondaryLabel
    content.image = UIImage(systemName: selected ? "checkmark.circle.fill" : "circle")
    content.imageProperties.tintColor = selected ? TrailStyle.orange : .tertiaryLabel
    content.imageProperties.reservedLayoutSize = CGSize(width: 24, height: 26)
    content.directionalLayoutMargins = .init(top: 12, leading: 14, bottom: 12, trailing: 14)
    cell.contentConfiguration = content
    cell.accessibilityTraits = selected ? [.button, .selected] : .button
    return cell
  }

  func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
    tableView.deselectRow(at: indexPath, animated: true)
    let key = sections[indexPath.section].sources[indexPath.row].key
    if !draft.insert(key).inserted { draft.remove(key) }
    refresh()
  }
}
