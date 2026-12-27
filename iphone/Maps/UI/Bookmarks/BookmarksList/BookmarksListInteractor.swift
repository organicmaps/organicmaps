final class BookmarksListInteractor: NSObject {
  private var markGroupId: MWMMarkGroupID
  private var bookmarksManager: BookmarksManager

  var onCategoryReload: ((GroupReloadingResult) -> Void)?

  init(markGroupId: MWMMarkGroupID) {
    self.markGroupId = markGroupId
    bookmarksManager = BookmarksManager.shared()
    super.init()
    addToBookmarksManagerObserverList()
  }

  deinit {
    removeFromBookmarksManagerObserverList()
  }
}

extension BookmarksListInteractor: IBookmarksListInteractor {
  func getBookmarkGroup() -> BookmarkGroup {
    bookmarksManager.category(withId: markGroupId)
  }

  func prepareForSearch() {
    bookmarksManager.prepare(forSearch: markGroupId)
  }

  func search(_ text: String, completion: @escaping ([Bookmark]) -> Void) {
    bookmarksManager.searchBookmarksGroup(markGroupId, text: text) {
      completion($0)
    }
  }

  func availableSortingTypes(hasMyPosition: Bool) -> [BookmarksSortingType] {
    bookmarksManager.availableSortingTypes(markGroupId, hasMyPosition: hasMyPosition).map {
      BookmarksSortingType(rawValue: $0.intValue)!
    }
  }

  func viewOnMap() {
    FrameworkHelper.show(onMap: markGroupId)
  }

  func viewBookmarkOnMap(_ bookmarkId: MWMMarkID) {
    FrameworkHelper.showBookmark(bookmarkId)
  }

  func viewTrackOnMap(_ trackId: MWMTrackID) {
    FrameworkHelper.showTrack(trackId)
  }

  func viewAreaOnMap(_ areaId: MWMAreaID) -> Bool {
    FrameworkHelper.showArea(areaId)
  }

  func toggleAreaVisibility(_ areaId: MWMAreaID) {
    bookmarksManager.toggleAreaVisibility(areaId)
  }

  func toggleTrackVisibility(_ trackId: MWMTrackID) {
    bookmarksManager.toggleTrackVisibility(trackId)
  }

  func sort(_ sortingType: BookmarksSortingType,
            location: CLLocation?,
            completion: @escaping ([BookmarksSection]) -> Void) {
    bookmarksManager.sortBookmarks(markGroupId,
                                   sortingType: sortingType,
                                   location: location) { sections in
      guard let sections = sections else { return }
      completion(sections)
    }
  }

  func resetSort() {
    bookmarksManager.resetLastSortingType(markGroupId)
  }

  func lastSortingType() -> BookmarksSortingType? {
    bookmarksManager.lastSortingType(markGroupId).map { BookmarksSortingType(rawValue: $0.intValue)! }
  }

  func deleteItems(with itemIds: Set<BookmarksListItemId>) {
    let (bookmarkIds, trackIds, areaIds) = splitItemIds(itemIds)
    bookmarksManager.delete(bookmarks: bookmarkIds, tracks: trackIds, areas: areaIds)
  }

  func moveItems(with itemIds: Set<BookmarksListItemId>, toGroupId groupId: MWMMarkGroupID) {
    let (bookmarkIds, trackIds, areaIds) = splitItemIds(itemIds)
    bookmarksManager.move(bookmarks: bookmarkIds, tracks: trackIds, areas: areaIds, toGroupId: groupId)
  }

  func setColor(_ color: UIColor, for itemIds: Set<BookmarksListItemId>) {
    let (bookmarkIds, trackIds, areaIds) = splitItemIds(itemIds)
    bookmarksManager.setColor(color, bookmarks: bookmarkIds, tracks: trackIds, areas: areaIds)
  }

  func deleteBookmarksGroup() {
    bookmarksManager.deleteCategory(markGroupId)
  }

  func canDeleteGroup() -> Bool {
    bookmarksManager.userCategoriesCount() > 1
  }

  func exportFile(fileType: FileType, completion: @escaping SharingResultCompletionHandler) {
    bookmarksManager.shareCategory(markGroupId, fileType: fileType, completion: completion)
  }

  func finishExportFile() {
    bookmarksManager.finishSharing()
  }

  func addToBookmarksManagerObserverList() {
    bookmarksManager.add(self)
  }

  func removeFromBookmarksManagerObserverList() {
    bookmarksManager.remove(self)
  }

  func reloadCategory() {
    onCategoryReload?(bookmarksManager.hasCategory(markGroupId) ? .success : .notFound)
  }
}

// MARK: - BookmarksObserver

extension BookmarksListInteractor: BookmarksObserver {
  func onBookmarksLoadFinished() {
    reloadCategory()
  }

  func onBookmarksCategoryDeleted(_: MWMMarkGroupID) {
    reloadCategory()
  }
}

private func splitItemIds(_ itemIds: Set<BookmarksListItemId>) -> (bookmarks: [NSNumber], tracks: [NSNumber], areas: [NSNumber]) {
  var bookmarkIds = [NSNumber]()
  var trackIds = [NSNumber]()
  var areaIds = [NSNumber]()
  for itemId in itemIds {
    switch itemId {
    case .bookmark(let bookmarkId):
      bookmarkIds.append(NSNumber(value: bookmarkId))
    case .track(let trackId):
      trackIds.append(NSNumber(value: trackId))
    case .area(let areaId):
      areaIds.append(NSNumber(value: areaId))
    }
  }
  return (bookmarkIds, trackIds, areaIds)
}
