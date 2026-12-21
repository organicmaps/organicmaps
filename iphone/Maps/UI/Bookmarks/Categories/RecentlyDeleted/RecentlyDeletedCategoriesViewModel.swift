final class RecentlyDeletedCategoriesViewModel: NSObject {
  typealias BookmarksManager = BookmarksObservable & RecentlyDeletedCategoriesManager

  struct Section: Equatable {
    var content: [RecentlyDeletedCategory]
  }

  enum State {
    case searching
    case nothingSelected
    case someSelected
  }

  private var recentlyDeletedCategoriesManager: BookmarksManager
  private var needsRefresh = false
  private var dataSource: [Section] = [] {
    didSet {
      if dataSource.isEmpty {
        // Don't expose incoming lists to a repeat tap while the screen is closing.
        needsRefresh = false
        unsubscribeFromBookmarksManagerNotifications()
        onCategoriesIsEmpty?()
      }
    }
  }

  private(set) var state: State = .nothingSelected
  private(set) var filteredDataSource: [Section] = []
  private(set) var selectedIndexPaths: [IndexPath] = []
  private(set) var searchText = String()

  var isRefreshDeferred = false {
    didSet {
      if !isRefreshDeferred, needsRefresh {
        scheduleRefresh()
      }
    }
  }

  var canPerformBulkActions: Bool {
    // Search only removes rows, so equal counts mean every list is visible.
    !dataSource.isEmpty && filteredDataSource.elementsEqual(dataSource) { $0.content.count == $1.content.count }
  }

  var stateDidChange: ((State) -> Void)?
  var filteredDataSourceDidChange: (() -> Void)?
  var onCategoriesIsEmpty: (() -> Void)?

  init(bookmarksManager: BookmarksManager) {
    recentlyDeletedCategoriesManager = bookmarksManager
    super.init()
    subscribeOnBookmarksManagerNotifications()
    fetchRecentlyDeletedCategories()
  }

  deinit {
    unsubscribeFromBookmarksManagerNotifications()
  }

  // MARK: - Private methods

  private func subscribeOnBookmarksManagerNotifications() {
    recentlyDeletedCategoriesManager.add(self)
  }

  private func unsubscribeFromBookmarksManagerNotifications() {
    recentlyDeletedCategoriesManager.remove(self)
  }

  private func updateState(to newState: State) {
    guard state != newState else { return }
    state = newState
    stateDidChange?(state)
  }

  private func updateFilteredDataSource() {
    let selectedURLs = Set(selectedIndexPaths.map(fileURL))
    filteredDataSource = dataSource.filtered(using: searchText)
    if !selectedURLs.isEmpty {
      selectedIndexPaths = filteredDataSource.enumerated().flatMap { section, items in
        items.content.enumerated().compactMap { row, category in
          selectedURLs.contains(category.fileURL) ? IndexPath(row: row, section: section) : nil
        }
      }
      if selectedIndexPaths.isEmpty {
        updateState(to: .nothingSelected)
      }
    }
    filteredDataSourceDidChange?()
  }

  private var visibleURLs: [URL] {
    filteredDataSource.flatMap { $0.content.map(\.fileURL) }
  }

  private func fileURL(at indexPath: IndexPath) -> URL {
    filteredDataSource[indexPath.section].content[indexPath.row].fileURL
  }

  private func removeCategories(_ urls: [URL], using action: ([URL]) -> Void) {
    guard !urls.isEmpty else { return }
    action(urls)
    let removed = Set(urls)
    dataSource = dataSource.compactMap { section in
      let remaining = section.content.filter { !removed.contains($0.fileURL) }
      return remaining.isEmpty ? nil : Section(content: remaining)
    }
    updateFilteredDataSource()
  }

  private func removeSelectedCategories(using action: ([URL]) -> Void) {
    let urls = selectedIndexPaths.map(fileURL)
    cancelSelecting()
    removeCategories(urls, using: action)
  }
}

// MARK: - Public methods

extension RecentlyDeletedCategoriesViewModel {
  func fetchRecentlyDeletedCategories() {
    guard !isRefreshDeferred else {
      needsRefresh = true
      return
    }
    needsRefresh = false
    let categories = recentlyDeletedCategoriesManager.getRecentlyDeletedCategories()
    let current = dataSource.lazy.flatMap(\.content)
    guard !current.elementsEqual(categories, by: { $0.fileURL == $1.fileURL }) else { return }
    dataSource = categories.isEmpty ? [] : [Section(content: categories)]
    updateFilteredDataSource()
  }

  func deleteCategory(at indexPath: IndexPath) {
    removeCategories([fileURL(at: indexPath)], using: recentlyDeletedCategoriesManager.deleteRecentlyDeletedCategory)
  }

  func deleteSelectedCategories() {
    removeSelectedCategories(using: recentlyDeletedCategoriesManager.deleteRecentlyDeletedCategory)
  }

  func prepareDeleteAll() -> (() -> Void)? {
    guard selectedIndexPaths.isEmpty, canPerformBulkActions else { return nil }
    // A refresh while the alert is open must never expand the confirmed selection.
    let confirmed = Set(visibleURLs)
    return { [weak self] in
      guard let self else { return }
      let urls = self.visibleURLs.filter(confirmed.contains)
      self.removeCategories(urls, using: self.recentlyDeletedCategoriesManager.deleteRecentlyDeletedCategory)
    }
  }

  func recoverCategory(at indexPath: IndexPath) {
    removeCategories([fileURL(at: indexPath)], using: recentlyDeletedCategoriesManager.recoverRecentlyDeletedCategories)
  }

  func recoverSelectedCategories() {
    if selectedIndexPaths.isEmpty {
      guard canPerformBulkActions else { return }
      removeCategories(visibleURLs, using: recentlyDeletedCategoriesManager.recoverRecentlyDeletedCategories)
    } else {
      removeSelectedCategories(using: recentlyDeletedCategoriesManager.recoverRecentlyDeletedCategories)
    }
  }

  func selectCategory(at indexPath: IndexPath) {
    selectedIndexPaths.append(indexPath)
    updateState(to: .someSelected)
  }

  func deselectCategory(at indexPath: IndexPath) {
    selectedIndexPaths.removeAll { $0 == indexPath }
    if selectedIndexPaths.isEmpty {
      updateState(to: state == .searching ? .searching : .nothingSelected)
    }
  }

  func cancelSelecting() {
    selectedIndexPaths.removeAll()
    updateState(to: .nothingSelected)
  }

  func startSearching() {
    updateState(to: .searching)
  }

  func cancelSearching() {
    searchText.removeAll()
    selectedIndexPaths.removeAll()
    updateFilteredDataSource()
    updateState(to: .nothingSelected)
  }

  func search(_ searchText: String) {
    updateState(to: .searching)
    guard !searchText.isEmpty else {
      cancelSearching()
      return
    }
    self.searchText = searchText
    updateFilteredDataSource()
  }
}

// MARK: - BookmarksObserver

extension RecentlyDeletedCategoriesViewModel: BookmarksObserver {
  func onBookmarksLoadFinished() {
    fetchRecentlyDeletedCategories()
  }

  func onBookmarksCategoryDeleted(_: MWMMarkGroupID) {
    // iCloud deletes a batch on the main queue. Read the trash once after the last deletion.
    guard !needsRefresh else { return }
    needsRefresh = true
    if !isRefreshDeferred {
      scheduleRefresh()
    }
  }

  private func scheduleRefresh() {
    DispatchQueue.main.async { [weak self] in
      guard let self, self.needsRefresh else { return }
      self.fetchRecentlyDeletedCategories()
    }
  }

  func onRecentlyDeletedBookmarksCategoriesChanged() {
    fetchRecentlyDeletedCategories()
  }
}

private extension Array where Element == RecentlyDeletedCategoriesViewModel.Section {
  func filtered(using searchText: String) -> [Element] {
    guard !searchText.isEmpty else { return self }
    return map { section in
      let filteredContent = section.content.filter {
        $0.title.localizedCaseInsensitiveContains(searchText)
      }
      return RecentlyDeletedCategoriesViewModel.Section(content: filteredContent)
    }
  }
}
