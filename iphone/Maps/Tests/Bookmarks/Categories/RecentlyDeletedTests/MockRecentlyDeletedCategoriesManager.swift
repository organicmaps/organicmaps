class MockRecentlyDeletedCategoriesManager: NSObject, RecentlyDeletedCategoriesManager, BookmarksObservable {
  var categories = [RecentlyDeletedCategory]()
  private(set) var recoveredURLs = [URL]()
  private(set) var deletedURLs = [URL]()

  func recentlyDeletedCategoriesCount() -> UInt64 {
    UInt64(categories.count)
  }

  func getRecentlyDeletedCategories() -> [RecentlyDeletedCategory] {
    categories
  }

  func deleteFile(at urls: [URL]) {
    categories.removeAll { urls.contains($0.fileURL) }
  }

  func deleteAllRecentlyDeletedCategories() {
    categories.removeAll()
  }

  func recoverRecentlyDeletedCategories(at urls: [URL]) {
    recoveredURLs += urls
    categories.removeAll { urls.contains($0.fileURL) }
  }

  func deleteRecentlyDeletedCategory(at urls: [URL]) {
    deletedURLs += urls
    categories.removeAll { urls.contains($0.fileURL) }
  }

  func add(_: any BookmarksObserver) {}

  func remove(_: any BookmarksObserver) {}
}
