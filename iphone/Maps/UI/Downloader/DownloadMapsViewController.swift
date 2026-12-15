import UIKit

@objc(MWMDownloadMapsViewController)
class DownloadMapsViewController: MWMViewController {
  // MARK: - Types

  private enum NodeAction {
    case showOnMap
    case download
    case update
    case cancelDownload
    case retryDownload
    case delete
  }

  // MARK: - Outlets

  @IBOutlet var tableView: UITableView!
  @IBOutlet var noMapsContainer: UIView!
  @IBOutlet var downloadAllViewContainer: UIView!

  // MARK: - Properties

  private var searchController = UISearchController(searchResultsController: nil)
  var dataSource: IDownloaderDataSource!
  @objc var mode: MWMMapDownloaderMode = .downloaded
  private var pendingCountryIds = Set<String>()
  private var footerShowsProgress = false
  private var hasAddMapSection: Bool { dataSource.isRoot && mode == .downloaded }

  private lazy var addMapsButton: UIBarButtonItem = {
    let image = UIImage(systemName: "plus", withConfiguration: UIImage.SymbolConfiguration(weight: .medium))!
    return UIBarButtonItem(image: image, style: .plain, target: self, action: #selector(onAddMaps))
  }()

  private lazy var terrainMenu: UIBarButtonItem = {
    let remove = UIAction(title: L("remove_unused_terrain"), image: UIImage(systemName: "trash"), attributes: .destructive) { [weak self] _ in
      self?.confirmTerrainRemoval()
    }
    return UIBarButtonItem(image: UIImage(systemName: "ellipsis.circle"), menu: UIMenu(children: [remove]))
  }()

  lazy var noSerchResultViewController: SearchNoResultsViewController = {
    let vc = storyboard!.instantiateViewController(ofType: SearchNoResultsViewController.self)
    view.insertSubview(vc.view, aboveSubview: tableView)
    vc.view.alignToSuperview()
    vc.view.isHidden = true
    addChild(vc)
    vc.didMove(toParent: self)
    return vc
  }()

  lazy var downloadAllView: DownloadAllView = {
    let view = Bundle.main.load(viewClass: DownloadAllView.self)?.first as! DownloadAllView
    view.delegate = self
    downloadAllViewContainer.addSubview(view)
    downloadAllViewContainer.addSeparator()
    view.translatesAutoresizingMaskIntoConstraints = false
    NSLayoutConstraint.activate([
      view.leadingAnchor.constraint(equalTo: self.view.safeAreaLayoutGuide.leadingAnchor),
      view.trailingAnchor.constraint(equalTo: self.view.safeAreaLayoutGuide.trailingAnchor),
      view.topAnchor.constraint(equalTo: downloadAllViewContainer.topAnchor),
      view.bottomAnchor.constraint(equalTo: self.view.safeAreaLayoutGuide.bottomAnchor),
    ])
    return view
  }()

  // MARK: - Methods

  override func viewDidLoad() {
    super.viewDidLoad()
    if dataSource == nil {
      switch mode {
      case .downloaded:
        dataSource = DownloadedMapsDataSource()
      case .available:
        dataSource = AvailableMapsDataSource(location: LocationManager.lastLocation()?.coordinate)
      @unknown default:
        fatalError()
      }
    }
    tableView.registerNib(cell: MWMMapDownloaderTableViewCell.self)
    tableView.registerNib(cell: MWMMapDownloaderPlaceTableViewCell.self)
    tableView.registerNib(cell: MWMMapDownloaderLargeCountryTableViewCell.self)
    tableView.registerNib(cell: MWMMapDownloaderSubplaceTableViewCell.self)
    tableView.registerNib(cell: MWMMapDownloaderButtonTableViewCell.self)
    // Storage events refresh only the visible cells, so a cell prepared offscreen would keep its old status.
    tableView.isPrefetchingEnabled = false
    title = dataSource.title
    updateNoMapsVisibility()
    extendedLayoutIncludesOpaqueBars = true
    searchController.searchBar.placeholder = L("downloader_search_field_hint")
    searchController.searchBar.delegate = self
    searchController.obscuresBackgroundDuringPresentation = false
    searchController.hidesNavigationBarDuringPresentation = alternativeSizeClass(iPhone: true, iPad: false)
    searchController.searchBar.applyTheme()
    navigationItem.searchController = searchController
    navigationItem.hidesSearchBarWhenScrolling = false
  }

  override func viewWillAppear(_ animated: Bool) {
    super.viewWillAppear(animated)
    dataSource.reload()
    reloadTableView()
    updateNoMapsVisibility()
    Storage.shared().add(self)
  }

  override func viewDidDisappear(_ animated: Bool) {
    super.viewDidDisappear(animated)
    Storage.shared().remove(self)
    pendingCountryIds.removeAll()
  }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    updateTableViewContentInset()
  }

  fileprivate func showChildren(_ nodeAttrs: MapNodeAttributes) {
    let vc = storyboard!.instantiateViewController(ofType: DownloadMapsViewController.self)
    vc.mode = dataSource.isSearching ? .available : mode
    vc.dataSource = dataSource.dataSourceFor(nodeAttrs.countryId)
    navigationController?.pushViewController(vc, animated: true)
  }

  fileprivate func showActions(_ nodeAttrs: MapNodeAttributes, in cell: UITableViewCell) {
    let menuTitle = nodeAttrs.nodeName
    let multiparent = nodeAttrs.parentInfo.count > 1
    let message = dataSource.isRoot || multiparent ? nil : nodeAttrs.parentInfo.first?.countryName
    let actionSheet = UIAlertController(title: menuTitle, message: message, preferredStyle: .actionSheet)
    actionSheet.popoverPresentationController?.sourceView = cell
    actionSheet.popoverPresentationController?.sourceRect = cell.bounds

    let actions: [NodeAction]
    switch nodeAttrs.nodeStatus {
    case .undefined:
      actions = []
    case .downloading, .applying, .inQueue:
      // An installed map stays usable while its update or terrain downloads.
      actions = nodeAttrs.downloadedMwmCount > 0 ? [.showOnMap, .cancelDownload] : [.cancelDownload]
    case .error:
      actions = nodeAttrs.downloadedMwmCount > 0 ? [.retryDownload, .delete] : [.retryDownload]
    case .onDiskOutOfDate:
      actions = [.showOnMap, .update, .delete]
    case .onDisk:
      actions = [.showOnMap, .delete]
    case .notDownloaded:
      actions = [.download]
    case .partly:
      actions = [.download, .delete]
    @unknown default:
      fatalError()
    }

    addActions(actions, for: nodeAttrs, to: actionSheet)
    actionSheet.addAction(UIAlertAction(title: L("cancel"), style: .cancel))
    present(actionSheet, animated: true)
  }

  private func addActions(_ actions: [NodeAction], for nodeAttrs: MapNodeAttributes, to actionSheet: UIAlertController) {
    actions.forEach { [unowned self] in
      let action: UIAlertAction
      switch $0 {
      case .showOnMap:
        action = UIAlertAction(title: L("zoom_to_country"), style: .default, handler: { _ in
          Storage.shared().showNode(nodeAttrs.countryId)
          self.navigationController?.popToRootViewController(animated: true)
        })
      case .download:
        let prefix = nodeAttrs.totalMwmCount == 1 ? L("downloader_download_map") : L("downloader_download_all_button")
        action = UIAlertAction(title: "\(prefix) (\(formattedSize(nodeAttrs.downloadingSize)))",
                               style: .default,
                               handler: { _ in
                                 Storage.shared().downloadNode(nodeAttrs.countryId)
                               })
      case .update:
        let size = formattedSize(nodeAttrs.downloadingSize)
        let title = "\(L("downloader_status_outdated")) \(size)"
        action = UIAlertAction(title: title, style: .default, handler: { _ in
          Storage.shared().updateNode(nodeAttrs.countryId)
        })
      case .cancelDownload:
        action = UIAlertAction(title: L("cancel_download"), style: .destructive, handler: { _ in
          Storage.shared().cancelDownloadNode(nodeAttrs.countryId)
        })
      case .retryDownload:
        action = UIAlertAction(title: L("downloader_retry"), style: .destructive, handler: { _ in
          Storage.shared().retryDownloadNode(withAlerts: nodeAttrs.countryId)
        })
      case .delete:
        action = UIAlertAction(title: L("downloader_delete_map"), style: .destructive, handler: { _ in
          Storage.shared().deleteNode(nodeAttrs.countryId)
        })
      }
      actionSheet.addAction(action)
    }
  }

  fileprivate func reloadTableView() {
    tableView.reloadData()
    configButtons()
  }

  private func updateNoMapsVisibility() {
    noMapsContainer.isHidden = dataSource.isSearching || !dataSource.isEmpty || Storage.shared().downloadInProgress()
  }

  private func updateTableViewContentInset() {
    let bottomInset: CGFloat
    if downloadAllViewContainer.isHidden {
      bottomInset = 0
    } else {
      let containerFrame = downloadAllViewContainer.convert(downloadAllViewContainer.bounds, to: view)
      bottomInset = max(0, view.bounds.maxY - containerFrame.minY)
    }

    tableView.contentInset = UIEdgeInsets(top: 0, left: 0, bottom: bottomInset, right: 0)
  }

  private func updateDownloadedHeader(_ parent: MapNodeAttributes) {
    guard !dataSource.isSearching, let header = tableView.headerView(forSection: 0),
          let label = header.textLabel, let current = label.text else { return }
    // UIKit uppercases grouped headers on some iOS versions.
    let title = DownloadedMapsDataSource.sectionTitle(for: parent, isRoot: dataSource.isRoot)
    let displayedTitle = current == current.localizedUppercase ? title.localizedUppercase : title
    guard displayedTitle != current else { return }
    label.text = displayedTitle
    header.setNeedsLayout()
  }

  private func configButtons() {
    if mode == .available, dataSource.isRoot {
      downloadAllView.state = .none
      return
    }

    var state: DownloadAllView.State = .none
    var isSizeHidden = false
    let parentAttributes = dataSource.parentAttributes()
    let error = parentAttributes.nodeStatus == .error || parentAttributes.nodeStatus == .undefined
    let rootDownloading = dataSource.isRoot && dataSource is DownloadedMapsDataSource && Storage.shared().downloadInProgress()
    let downloading = rootDownloading || parentAttributes.nodeStatus == .downloading
      || parentAttributes.nodeStatus == .inQueue || parentAttributes.nodeStatus == .applying
    switch mode {
    case .available:
      if error {
        state = .error
      } else if downloading {
        state = .dowloading
      } else if parentAttributes.downloadedMwmCount < parentAttributes.totalMwmCount {
        state = .ready
        downloadAllView.style = .download
        downloadAllView.downloadSize = Storage.shared().downloadSize(forCountry: parentAttributes.countryId)
      }
    case .downloaded:
      updateDownloadedHeader(parentAttributes)
      let canRemoveTerrain = dataSource.isRoot && !rootDownloading && Storage.shared().unusedTerrain() != nil
      let buttons = canRemoveTerrain ? [addMapsButton, terrainMenu] : [addMapsButton]
      if navigationItem.rightBarButtonItems != buttons {
        navigationItem.rightBarButtonItems = buttons
      }
      let isUpdate = parentAttributes.nodeStatus == .onDiskOutOfDate && parentAttributes.downloadingSize > 0
      if downloading, dataSource is DownloadedMapsDataSource {
        state = .dowloading
        if dataSource.isRoot {
          downloadAllView.style = .download
          isSizeHidden = true
        }
      } else if error {
        state = dataSource.isRoot ? .none : .error
        downloadAllView.downloadSize = parentAttributes.downloadingSize
      } else if isUpdate {
        state = .ready
        downloadAllView.style = .update
        downloadAllView.downloadSize = parentAttributes.downloadingSize
      }
    @unknown default:
      fatalError()
    }
    if state == .dowloading {
      downloadAllView.downloadProgress = CGFloat(parentAttributes.downloadingProgress)
      downloadAllView.downloadSize = parentAttributes.downloadingSize
    }
    downloadAllView.isSizeHidden = isSizeHidden
    downloadAllView.state = state
    footerShowsProgress = state == .dowloading
  }

  private func confirmTerrainRemoval() {
    guard let terrain = Storage.shared().unusedTerrain() else { return }
    let message = String(format: L("remove_unused_terrain_confirm"), formattedSize(terrain.size))
    let alert = UIAlertController(title: L("remove_unused_terrain"), message: message, preferredStyle: .alert)
    alert.addAction(UIAlertAction(title: L("cancel"), style: .cancel))
    alert.addAction(UIAlertAction(title: L("delete"), style: .destructive) { _ in terrain.remove() })
    present(alert, animated: true)
  }

  @objc func onAddMaps() {
    let vc = storyboard!.instantiateViewController(ofType: DownloadMapsViewController.self)
    if !dataSource.isRoot {
      vc.dataSource = AvailableMapsDataSource(dataSource.getParentCountryId())
    }
    vc.mode = .available
    navigationController?.pushViewController(vc, animated: true)
  }
}

// MARK: - UITableViewDataSource

extension DownloadMapsViewController: UITableViewDataSource {
  func numberOfSections(in _: UITableView) -> Int {
    dataSource.numberOfSections() + (hasAddMapSection ? 1 : 0)
  }

  func tableView(_: UITableView, numberOfRowsInSection section: Int) -> Int {
    if hasAddMapSection, section == dataSource.numberOfSections() {
      return 1
    }
    return dataSource.numberOfItems(in: section)
  }

  func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
    if hasAddMapSection, indexPath.section == dataSource.numberOfSections() {
      let cellType = MWMMapDownloaderButtonTableViewCell.self
      return tableView.dequeueReusableCell(cell: cellType, indexPath: indexPath)
    }

    let nodeAttrs = dataSource.item(at: indexPath)
    let cell: MWMMapDownloaderTableViewCell
    if nodeAttrs.hasChildren {
      let cellType = MWMMapDownloaderLargeCountryTableViewCell.self
      let largeCountryCell = tableView.dequeueReusableCell(cell: cellType, indexPath: indexPath)
      cell = largeCountryCell
    } else if let matchedName = dataSource.matchedName(at: indexPath), matchedName != nodeAttrs.nodeName {
      let cellType = MWMMapDownloaderSubplaceTableViewCell.self
      let subplaceCell = tableView.dequeueReusableCell(cell: cellType, indexPath: indexPath)
      subplaceCell.setSubplaceText(matchedName)
      cell = subplaceCell
    } else if !nodeAttrs.hasParent {
      let cellType = MWMMapDownloaderTableViewCell.self
      let downloaderCell = tableView.dequeueReusableCell(cell: cellType, indexPath: indexPath)
      cell = downloaderCell
    } else {
      let cellType = MWMMapDownloaderPlaceTableViewCell.self
      let placeCell = tableView.dequeueReusableCell(cell: cellType, indexPath: indexPath)
      cell = placeCell
    }
    cell.mode = dataSource.isSearching ? .available : mode
    cell.config(nodeAttrs, searchQuery: searchController.searchBar.text)
    cell.delegate = self
    return cell
  }

  func tableView(_: UITableView, titleForHeaderInSection section: Int) -> String? {
    section != dataSource.numberOfSections() ? dataSource.title(for: section) : nil
  }

  func sectionIndexTitles(for _: UITableView) -> [String]? {
    dataSource.indexTitles()
  }

  func tableView(_: UITableView, sectionForSectionIndexTitle _: String, at index: Int) -> Int {
    index
  }

  func tableView(_: UITableView, canEditRowAt indexPath: IndexPath) -> Bool {
    if indexPath.section == dataSource.numberOfSections() {
      return false
    }
    let nodeAttrs = dataSource.item(at: indexPath)
    switch nodeAttrs.nodeStatus {
    case .onDisk, .onDiskOutOfDate, .partly:
      return true
    default:
      return false
    }
  }

  func tableView(_: UITableView, commit editingStyle: UITableViewCell.EditingStyle, forRowAt indexPath: IndexPath) {
    if editingStyle == .delete {
      let nodeAttrs = dataSource.item(at: indexPath)
      Storage.shared().deleteNode(nodeAttrs.countryId)
    }
  }
}

// MARK: - UITableViewDelegate

extension DownloadMapsViewController: UITableViewDelegate {
  func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
    tableView.deselectRow(at: indexPath, animated: true)
    if indexPath.section == dataSource.numberOfSections() {
      onAddMaps()
      return
    }
    let nodeAttrs = dataSource.item(at: indexPath)
    if nodeAttrs.hasChildren {
      showChildren(dataSource.item(at: indexPath))
      return
    }
    showActions(nodeAttrs, in: tableView.cellForRow(at: indexPath)!)
  }
}

// MARK: - UIScrollViewDelegate

extension DownloadMapsViewController: UIScrollViewDelegate {
  func scrollViewWillBeginDragging(_: UIScrollView) {
    searchController.searchBar.resignFirstResponder()
  }
}

// MARK: - MWMMapDownloaderTableViewCellDelegate

extension DownloadMapsViewController: MWMMapDownloaderTableViewCellDelegate {
  func mapDownloaderCellDidPressProgress(_ cell: MWMMapDownloaderTableViewCell) {
    guard let indexPath = tableView.indexPath(for: cell) else { return }
    let nodeAttrs = dataSource.item(at: indexPath)
    switch nodeAttrs.nodeStatus {
    case .undefined, .error:
      Storage.shared().retryDownloadNode(withAlerts: nodeAttrs.countryId)
    case .downloading, .applying, .inQueue:
      Storage.shared().cancelDownloadNode(nodeAttrs.countryId)
    case .onDiskOutOfDate:
      Storage.shared().updateNode(nodeAttrs.countryId)
    case .onDisk:
      // do nothing
      break
    case .notDownloaded, .partly:
      if nodeAttrs.hasChildren {
        showChildren(nodeAttrs)
      } else {
        Storage.shared().downloadNode(nodeAttrs.countryId)
      }
    @unknown default:
      fatalError()
    }
  }

  func mapDownloaderCellDidLongPress(_ cell: MWMMapDownloaderTableViewCell) {
    guard let indexPath = tableView.indexPath(for: cell) else { return }
    let nodeAttrs = dataSource.item(at: indexPath)
    showActions(nodeAttrs, in: cell)
  }
}

// MARK: - StorageObserver

extension DownloadMapsViewController: StorageObserver {
  func processCountryEvent(_ countryId: String) {
    let needsRefresh = pendingCountryIds.isEmpty
    pendingCountryIds.insert(countryId)
    guard needsRefresh else { return }
    // Enqueueing a folder emits an event for every map and ancestor in the same main-queue turn.
    DispatchQueue.main.async { [weak self] in
      guard let self = self, !self.pendingCountryIds.isEmpty else { return }
      let countryIds = self.pendingCountryIds
      self.pendingCountryIds.removeAll()
      self.refreshCountries(countryIds)
    }
  }

  private func refreshCountries(_ countryIds: Set<String>) {
    let dataStructureChanged = dataSource.reload()
    updateNoMapsVisibility()
    if dataStructureChanged {
      reloadTableView()
    } else {
      for cell in tableView.visibleCells {
        guard let downloaderCell = cell as? MWMMapDownloaderTableViewCell,
              countryIds.contains(downloaderCell.nodeAttrs.countryId),
              let indexPath = tableView.indexPath(for: downloaderCell) else { continue }
        downloaderCell.config(dataSource.item(at: indexPath), searchQuery: searchController.searchBar.text)
      }
      configButtons()
    }
  }

  func processCountry(_ countryId: String, progress: StorageProgress) {
    let total = progress.mwmTotal + progress.twmTotal
    guard total > 0 else { return }
    let fraction = CGFloat(progress.mwmDownloaded + progress.twmDownloaded) / CGFloat(total)
    for cell in tableView.visibleCells {
      guard let downloaderCell = cell as? MWMMapDownloaderTableViewCell,
            downloaderCell.nodeAttrs.countryId == countryId else { continue }
      downloaderCell.setDownloadProgress(fraction)
    }

    if footerShowsProgress, countryId == dataSource.getParentCountryId() {
      downloadAllView.downloadProgress = fraction
      downloadAllView.downloadSize = total
    }
  }
}

// MARK: - UISearchBarDelegate

extension DownloadMapsViewController: UISearchBarDelegate {
  func searchBarCancelButtonClicked(_ searchBar: UISearchBar) {
    searchBar.text = nil
    searchBar.resignFirstResponder()
    dataSource.cancelSearch()
    reloadSearchResults()
  }

  func searchBar(_ searchBar: UISearchBar, textDidChange searchText: String) {
    let locale = searchBar.textInputMode?.primaryLanguage
    dataSource.search(searchText, locale: locale ?? "") { [weak self] _ in
      self?.reloadSearchResults()
    }
  }

  private func reloadSearchResults() {
    reloadTableView()
    updateNoMapsVisibility()
    noSerchResultViewController.view.isHidden = !dataSource.isSearching || !dataSource.isEmpty
  }
}

// MARK: - DownloadAllViewDelegate

extension DownloadMapsViewController: DownloadAllViewDelegate {
  func onStateChanged(state: DownloadAllView.State) {
    if state == .none {
      downloadAllViewContainer.isHidden = true
    } else {
      downloadAllViewContainer.isHidden = false
    }
    view.layoutIfNeeded()
    updateTableViewContentInset()
  }

  func onDownloadButtonPressed() {
    let id = dataSource.getParentCountryId()
    if mode == .downloaded {
      Storage.shared().updateNode(id)
    } else {
      Storage.shared().downloadNode(id)
    }
  }

  func onRetryButtonPressed() {
    let id = dataSource.getParentCountryId()
    Storage.shared().retryDownloadNode(withAlerts: id)
  }

  func onCancelButtonPressed() {
    let id = dataSource.getParentCountryId()
    Storage.shared().cancelDownloadNode(id)
  }
}
