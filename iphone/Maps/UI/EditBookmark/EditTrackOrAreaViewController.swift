import UIKit

final class EditTrackOrAreaViewController: MWMTableViewController {
  private enum Item {
    case track(MWMTrackID)
    case area(MWMAreaID)

    func isTitleValid(_ title: String) -> Bool {
      switch self {
      case .track:
        return !title.isEmpty
      case .area:
        return true
      }
    }

    var localizedLabels: (title: String, name: String, visibility: String, delete: String) {
      switch self {
      case .track:
        return (L("track_title"), L("placepage_track_name_hint"), L("show_track"), L("placepage_delete_track_button"))
      case .area:
        return (L("edit_area"), L("name"), L("show_area"), L("delete"))
      }
    }
  }

  private enum Sections: Int {
    case info
    case description
    case delete
    case count
  }

  private enum InfoSectionRows: Int {
    case title
    case visibility
    case color
    case bookmarkGroup
    case count
  }

  private let editingCompleted: (Bool) -> Void
  private let item: Item
  private lazy var labels = item.localizedLabels
  private var noteCell: MWMNoteCell?
  private var initialTitle: String
  private var itemTitle: String
  private var itemDescription: String
  private var groupTitle: String
  private var groupId: MWMMarkGroupID
  private var color: UIColor
  private var isItemVisible: Bool

  private let bookmarksManager = BookmarksManager.shared()
  private var isDeleting = false

  @objc
  convenience init(trackId: MWMTrackID, editCompletion completion: @escaping (Bool) -> Void) {
    let manager = BookmarksManager.shared()
    let track = manager.track(withId: trackId)
    let category = manager.category(forTrackId: trackId)
    self.init(item: .track(trackId),
              title: track.trackName,
              description: manager.description(forTrackId: trackId),
              groupId: category.categoryId,
              color: track.trackColor,
              visible: track.isVisible,
              completion: completion)
  }

  convenience init(area: Area, editCompletion completion: @escaping (Bool) -> Void) {
    self.init(item: .area(area.areaId),
              title: area.name,
              description: area.notes,
              groupId: area.groupId,
              color: area.color,
              visible: area.isVisible,
              completion: completion)
  }

  private init(item: Item,
               title: String,
               description: String,
               groupId: MWMMarkGroupID,
               color: UIColor,
               visible: Bool,
               completion: @escaping (Bool) -> Void) {
    self.item = item
    initialTitle = title
    itemTitle = title
    itemDescription = description
    self.groupId = groupId
    groupTitle = bookmarksManager.getCategoryName(groupId)
    self.color = color
    isItemVisible = visible
    editingCompleted = completion
    super.init(style: .grouped)
  }

  override func viewWillAppear(_ animated: Bool) {
    super.viewWillAppear(animated)
    closeIfItemWasDeleted()
  }

  override func viewWillDisappear(_ animated: Bool) {
    super.viewWillDisappear(animated)
    saveChanges()
  }

  deinit {
    removeFromBookmarksManagerObserverList()
    NotificationCenter.default.removeObserver(self)
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  override func viewDidLoad() {
    super.viewDidLoad()

    title = labels.title

    tableView.register(cell: SettingsTextFieldCell.self)
    tableView.register(cell: SettingsTableViewSwitchCell.self)
    tableView.registerNib(cell: MWMButtonCell.self)
    tableView.registerNib(cell: MWMNoteCell.self)

    addToBookmarksManagerObserverList()
    NotificationCenter.default.addObserver(self,
                                           selector: #selector(saveChanges),
                                           name: UIApplication.willResignActiveNotification,
                                           object: nil)
  }

  // MARK: - Table view data source

  override func numberOfSections(in _: UITableView) -> Int {
    Sections.count.rawValue
  }

  override func tableView(_: UITableView, numberOfRowsInSection section: Int) -> Int {
    switch Sections(rawValue: section) {
    case .info:
      return InfoSectionRows.count.rawValue
    case .description, .delete:
      return 1
    default:
      fatalError()
    }
  }

  override func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
    switch Sections(rawValue: indexPath.section) {
    case .info:
      switch InfoSectionRows(rawValue: indexPath.row) {
      case .title:
        let cell = tableView.dequeueReusableCell(cell: SettingsTextFieldCell.self, indexPath: indexPath)
        cell.configure(delegate: self,
                       text: itemTitle,
                       placeholder: labels.name,
                       isEnabled: true,
                       isValid: item.isTitleValid(itemTitle),
                       autocapitalizationType: .sentences,
                       autocorrectionType: .default,
                       accessibilityLabel: labels.name)
        return cell
      case .color:
        let cell = tableView.dequeueDefaultCell(for: indexPath)
        cell.accessoryType = .disclosureIndicator
        cell.textLabel?.text = L("change_color")
        cell.imageView?.image = circleImageForColor(color, frameSize: 28, diameter: 22)
        cell.accessibilityTraits.insert(.button)
        return cell
      case .visibility:
        let cell = tableView.dequeueReusableCell(cell: SettingsTableViewSwitchCell.self, indexPath: indexPath)
        cell.config(delegate: self, title: labels.visibility, isOn: isItemVisible)
        return cell
      case .bookmarkGroup:
        let cell = tableView.dequeueDefaultCell(for: indexPath)
        cell.textLabel?.text = groupTitle
        cell.imageView?.image = UIImage(named: "ic_folder")
        cell.imageView?.setStyle(.black)
        cell.accessoryType = .disclosureIndicator
        cell.accessibilityTraits.insert(.button)
        return cell
      default:
        fatalError()
      }
    case .description:
      if let noteCell {
        return noteCell
      } else {
        let cell = tableView.dequeueReusableCell(cell: MWMNoteCell.self, indexPath: indexPath)
        cell.config(with: self, noteText: itemDescription, placeholder: L("placepage_personal_notes_hint"))
        noteCell = cell
        return cell
      }
    case .delete:
      let cell = tableView.dequeueReusableCell(cell: MWMButtonCell.self, indexPath: indexPath)
      cell.configure(with: self, title: labels.delete, enabled: true)
      return cell
    default:
      fatalError()
    }
  }

  override func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
    tableView.deselectRow(at: indexPath, animated: true)
    switch InfoSectionRows(rawValue: indexPath.row) {
    case .color:
      openColorPicker()
    case .bookmarkGroup:
      openGroupPicker()
    default:
      break
    }
  }

  // MARK: - Private

  private var hasItem: Bool {
    switch item {
    case .track(let id):
      return bookmarksManager.hasTrack(id)
    case .area(let id):
      return bookmarksManager.area(withId: id) != nil
    }
  }

  private func closeIfItemWasDeleted() {
    if !hasItem {
      goBack()
    }
  }

  private func addToBookmarksManagerObserverList() {
    bookmarksManager.add(self)
  }

  private func removeFromBookmarksManagerObserverList() {
    bookmarksManager.remove(self)
  }

  @objc
  private func saveChanges() {
    guard !isDeleting, hasItem, bookmarksManager.hasCategory(groupId) else { return }
    view.endEditing(true)

    let title = item.isTitleValid(itemTitle) ? itemTitle : initialTitle
    let changed: Bool
    switch item {
    case .track(let id):
      changed = saveTrack(id, title: title)
    case .area(let id):
      changed = bookmarksManager.updateArea(id, groupId: groupId, name: title, notes: itemDescription,
                                            color: color, visible: isItemVisible)
    }
    if changed {
      initialTitle = title
    }
    editingCompleted(changed)
  }

  private func saveTrack(_ trackId: MWMTrackID, title: String) -> Bool {
    let track = bookmarksManager.track(withId: trackId)
    let trackGroup = bookmarksManager.category(forTrackId: trackId)
    let currentDescription = bookmarksManager.description(forTrackId: trackId)
    let metadataChanged = groupId != trackGroup.categoryId || !color.isEqual(track.trackColor) ||
      title != track.trackName || itemDescription != currentDescription
    let visibilityChanged = isItemVisible != track.isVisible

    if metadataChanged {
      bookmarksManager.updateTrack(trackId,
                                   setGroupId: groupId,
                                   color: color,
                                   title: title,
                                   description: itemDescription)
    }
    if visibilityChanged {
      bookmarksManager.setTrack(trackId, isVisible: isItemVisible)
    }

    return metadataChanged || visibilityChanged
  }

  private func updateColor(_ color: UIColor) {
    self.color = color
    tableView.reloadRows(at: [IndexPath(row: InfoSectionRows.color.rawValue, section: Sections.info.rawValue)],
                         with: .none)
  }

  @objc private func openColorPicker() {
    let colorRow = IndexPath(row: InfoSectionRows.color.rawValue, section: Sections.info.rawValue)
    ColorPicker.shared.present(from: self,
                               anchor: tableView.cellForRow(at: colorRow),
                               currentColor: color,
                               completionHandler: { [weak self] color in
                                 self?.updateColor(color)
                               })
  }

  private func openGroupPicker() {
    let groupViewController = SelectBookmarkGroupViewController(groupId: groupId)
    groupViewController.delegate = self
    let navigationController = UINavigationController(rootViewController: groupViewController)
    present(navigationController, animated: true, completion: nil)
  }
}

extension EditTrackOrAreaViewController: SettingsTextFieldCellDelegate {
  func textFieldCell(_ cell: SettingsTextFieldCell, didChangeText text: String) {
    itemTitle = text
    cell.setValid(item.isTitleValid(text))
  }

  func textFieldCell(_: SettingsTextFieldCell, didEndEditingText title: String) {
    itemTitle = title
  }
}

extension EditTrackOrAreaViewController: SettingsTableViewSwitchCellDelegate {
  func switchCell(_: SettingsTableViewSwitchCell, didChangeValue value: Bool) {
    isItemVisible = value
  }
}

extension EditTrackOrAreaViewController: MWMNoteCellDelegate {
  func cell(_: MWMNoteCell, didChangeSizeAndText _: String) {
    UIView.performWithoutAnimation { tableView.refresh() }
  }

  func cell(_: MWMNoteCell, didFinishEditingWithText text: String) {
    itemDescription = text
  }
}

// MARK: - MWMButtonCellDelegate

extension EditTrackOrAreaViewController: MWMButtonCellDelegate {
  func cellDidPressButton(_ cell: UITableViewCell) {
    guard let indexPath = tableView.indexPath(for: cell) else {
      fatalError("Invalid cell")
    }
    switch Sections(rawValue: indexPath.section) {
    case .info:
      break
    case .delete:
      cell.isUserInteractionEnabled = false
      isDeleting = true
      switch item {
      case .track(let id):
        bookmarksManager.deleteTrack(id)
      case .area(let id):
        bookmarksManager.delete(bookmarks: [], tracks: [], areas: [NSNumber(value: id)])
      }
    default:
      fatalError("Invalid section")
    }
  }
}

// MARK: - SelectBookmarkGroupViewControllerDelegate

extension EditTrackOrAreaViewController: SelectBookmarkGroupViewControllerDelegate {
  func bookmarkGroupViewController(_ viewController: SelectBookmarkGroupViewController,
                                   didSelect groupTitle: String,
                                   groupId: MWMMarkGroupID) {
    viewController.dismiss(animated: true)
    self.groupTitle = groupTitle
    self.groupId = groupId
    tableView.reloadRows(at: [IndexPath(row: InfoSectionRows.bookmarkGroup.rawValue, section: Sections.info.rawValue)],
                         with: .none)
  }
}

// MARK: - BookmarksObserver

extension EditTrackOrAreaViewController: BookmarksObserver {
  func onBookmarksLoadFinished() {
    closeIfItemWasDeleted()
  }

  func onBookmarksCategoryDeleted(_ groupId: MWMMarkGroupID) {
    if self.groupId == groupId {
      goBack()
    }
  }

  func onTracksDeleted(_ deletedTrackIds: [NSNumber]) {
    if case .track(let id) = item, deletedTrackIds.contains(NSNumber(value: id)) {
      goBack()
    }
  }

  func onAreasDeleted(_ deletedAreaIds: [NSNumber]) {
    if case .area(let id) = item, deletedAreaIds.contains(NSNumber(value: id)) {
      goBack()
    }
  }
}
