final class RecentlyDeletedCategoriesViewModel: NSObject {
  typealias BookmarksManager = BookmarksObservable & RecentlyDeletedCategoriesManager

  enum State {
    case searching
    case nothingSelected
    case someSelected
  }

  private var recentlyDeletedCategoriesManager: BookmarksManager
  private var dataSource: [RecentlyDeletedCategory] = []

  private(set) var state: State = .nothingSelected
  private(set) var filteredDataSource: [RecentlyDeletedCategory] = []
  private(set) var selectedIndexPaths: [IndexPath] = []
  private(set) var searchText = String()

  var showsAllCategories: Bool {
    // Filtering only drops rows, so equal counts mean every list is visible.
    filteredDataSource.count == dataSource.count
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
    let selectedURLs = Set(selectedIndexPaths.map { filteredDataSource[$0.row].fileURL })
    filteredDataSource = searchText.isEmpty ? dataSource : dataSource.filter { $0.title.localizedCaseInsensitiveContains(searchText) }
    if !selectedURLs.isEmpty {
      selectedIndexPaths = filteredDataSource.enumerated().compactMap { row, category in
        selectedURLs.contains(category.fileURL) ? IndexPath(row: row, section: 0) : nil
      }
      if selectedIndexPaths.isEmpty {
        updateState(to: .nothingSelected)
      }
    }
    filteredDataSourceDidChange?()
  }

  private func replaceDataSource(with categories: [RecentlyDeletedCategory]) {
    let becameEmpty = !dataSource.isEmpty && categories.isEmpty
    dataSource = categories
    updateFilteredDataSource()
    if becameEmpty {
      onCategoriesIsEmpty?()
    }
  }

  private func removeCategories(at indexPaths: [IndexPath], completion: ([URL]) -> Void) {
    let removedURLs = indexPaths.isEmpty ? dataSource.map(\.fileURL) : indexPaths.map { filteredDataSource[$0.row].fileURL }
    guard !removedURLs.isEmpty else { return }

    let removed = Set(removedURLs)
    replaceDataSource(with: dataSource.filter { !removed.contains($0.fileURL) })
    completion(removedURLs)
  }

  private func removeSelectedCategories(completion: ([URL]) -> Void) {
    guard !selectedIndexPaths.isEmpty || showsAllCategories else { return }
    removeCategories(at: selectedIndexPaths, completion: completion)
  }
}

// MARK: - Public methods

extension RecentlyDeletedCategoriesViewModel {
  func fetchRecentlyDeletedCategories() {
    let categories = recentlyDeletedCategoriesManager.getRecentlyDeletedCategories()
    guard !dataSource.elementsEqual(categories, by: { $0.fileURL == $1.fileURL }) else { return }
    replaceDataSource(with: categories)
  }

  func deleteCategory(at indexPath: IndexPath) {
    removeCategories(at: [indexPath]) { recentlyDeletedCategoriesManager.deleteRecentlyDeletedCategory(at: $0) }
  }

  func deleteSelectedCategories() {
    removeSelectedCategories { recentlyDeletedCategoriesManager.deleteRecentlyDeletedCategory(at: $0) }
  }

  func recoverCategory(at indexPath: IndexPath) {
    removeCategories(at: [indexPath]) { recentlyDeletedCategoriesManager.recoverRecentlyDeletedCategories(at: $0) }
  }

  func recoverSelectedCategories() {
    removeSelectedCategories { recentlyDeletedCategoriesManager.recoverRecentlyDeletedCategories(at: $0) }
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

  func deselectAllCategories() {
    selectedIndexPaths.removeAll()
    updateState(to: state == .searching ? .searching : .nothingSelected)
  }

  func cancelSelecting() {
    selectedIndexPaths.removeAll()
    updateState(to: .nothingSelected)
  }

  func startSearching() {
    selectedIndexPaths.removeAll()
    updateState(to: .searching)
  }

  func cancelSearching() {
    searchText.removeAll()
    selectedIndexPaths.removeAll()
    updateFilteredDataSource()
    updateState(to: .nothingSelected)
  }

  func search(_ searchText: String) {
    startSearching()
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
    fetchRecentlyDeletedCategories()
  }
}
