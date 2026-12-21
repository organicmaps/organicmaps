class MockRecentlyDeletedCategoriesManager: NSObject, RecentlyDeletedCategoriesManager, BookmarksObservable {
  private(set) weak var observer: (any BookmarksObserver)?
  var categories = [RecentlyDeletedCategory]()
  private(set) var fetchCount = 0
  private(set) var recoveredURLs = [URL]()
  private(set) var deletedURLs = [URL]()

  func recentlyDeletedCategoriesCount() -> UInt64 {
    UInt64(categories.count)
  }

  func getRecentlyDeletedCategories() -> [RecentlyDeletedCategory] {
    fetchCount += 1
    return categories
  }

  func recoverRecentlyDeletedCategories(at urls: [URL]) {
    recoveredURLs += urls
    categories.removeAll { urls.contains($0.fileURL) }
  }

  func deleteRecentlyDeletedCategory(at urls: [URL]) {
    deletedURLs += urls
    categories.removeAll { urls.contains($0.fileURL) }
  }

  @MainActor
  func drainMainQueue() async {
    await withCheckedContinuation { continuation in
      DispatchQueue.main.async { continuation.resume() }
    }
  }

  func add(_ observer: any BookmarksObserver) {
    self.observer = observer
  }

  func remove(_: any BookmarksObserver) {
    observer = nil
  }
}
