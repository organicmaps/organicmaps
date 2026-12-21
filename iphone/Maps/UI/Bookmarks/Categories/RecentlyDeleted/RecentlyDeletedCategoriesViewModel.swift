final class RecentlyDeletedCategoriesViewModel: NSObject {
  typealias BookmarksManager = BookmarksObservable & RecentlyDeletedCategoriesManager

  private let bookmarksManager: BookmarksManager
  private var categories: [RecentlyDeletedCategory]

  private(set) var visibleCategories: [RecentlyDeletedCategory]
  var onCategoriesChanged: ((_ resetSearch: Bool) -> Void)?
  var onCategoriesIsEmpty: (() -> Void)?

  var canPerformBulkActions: Bool {
    !categories.isEmpty && visibleCategories.count == categories.count
  }

  init(bookmarksManager: BookmarksManager) {
    self.bookmarksManager = bookmarksManager
    categories = bookmarksManager.getRecentlyDeletedCategories()
    visibleCategories = categories
    super.init()
    bookmarksManager.add(self)
  }

  deinit {
    bookmarksManager.remove(self)
  }

  func search(_ text: String) {
    visibleCategories = text.isEmpty ? categories : categories.filter { $0.title.localizedCaseInsensitiveContains(text) }
  }

  func deleteCategories(at indices: [Int]) {
    remove(indices.map { visibleCategories[$0].fileURL }, using: bookmarksManager.deleteRecentlyDeletedCategory)
  }

  func prepareDeleteAll() -> (() -> Void)? {
    guard canPerformBulkActions else { return nil }
    // Never include lists that arrived while the confirmation was open.
    let confirmed = Set(visibleCategories.map(\.fileURL))
    return { [weak self] in
      guard let self else { return }
      let urls = self.visibleCategories.map(\.fileURL).filter(confirmed.contains)
      self.remove(urls, using: self.bookmarksManager.deleteRecentlyDeletedCategory)
    }
  }

  func recoverCategories(at indices: [Int]) {
    remove(indices.map { visibleCategories[$0].fileURL }, using: bookmarksManager.recoverRecentlyDeletedCategories)
  }

  func recoverAll() {
    guard canPerformBulkActions else { return }
    remove(visibleCategories.map(\.fileURL), using: bookmarksManager.recoverRecentlyDeletedCategories)
  }

  private func remove(_ urls: [URL], using action: ([URL]) -> Void) {
    guard !urls.isEmpty else { return }
    action(urls)
    let removed = Set(urls)
    categories.removeAll { removed.contains($0.fileURL) }
    visibleCategories.removeAll { removed.contains($0.fileURL) }
    notifyChanges(resetSearch: false)
  }

  private func refresh() {
    let updated = bookmarksManager.getRecentlyDeletedCategories()
    guard !categories.elementsEqual(updated, by: { $0.fileURL == $1.fileURL }) else { return }
    categories = updated
    visibleCategories = updated
    notifyChanges(resetSearch: true)
  }

  private func notifyChanges(resetSearch: Bool) {
    onCategoriesChanged?(resetSearch)
    if categories.isEmpty {
      bookmarksManager.remove(self)
      onCategoriesIsEmpty?()
    }
  }
}

extension RecentlyDeletedCategoriesViewModel: BookmarksObserver {
  func onBookmarksLoadFinished() {
    refresh()
  }

  func onBookmarksCategoryDeleted(_: MWMMarkGroupID) {
    refresh()
  }
}
