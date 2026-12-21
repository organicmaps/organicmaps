@testable import Organic_Maps__Debug_
import XCTest

final class RecentlyDeletedCategoriesViewModelTests: XCTestCase {
  var viewModel: RecentlyDeletedCategoriesViewModel!
  var bookmarksManagerMock: MockRecentlyDeletedCategoriesManager!

  override func setUp() {
    super.setUp()
    bookmarksManagerMock = MockRecentlyDeletedCategoriesManager()
    setupBookmarksManagerStubs()

    viewModel = RecentlyDeletedCategoriesViewModel(bookmarksManager: bookmarksManagerMock)
  }

  override func tearDown() {
    viewModel = nil
    bookmarksManagerMock = nil
    super.tearDown()
  }

  private func setupBookmarksManagerStubs() {
    bookmarksManagerMock.categories = [
      RecentlyDeletedCategory(title: "test1", fileURL: URL(string: "test1")!, deletionDate: Date()),
      RecentlyDeletedCategory(title: "test2", fileURL: URL(string: "test2")!, deletionDate: Date()),
      RecentlyDeletedCategory(title: "lol", fileURL: URL(string: "lol")!, deletionDate: Date()),
      RecentlyDeletedCategory(title: "te1", fileURL: URL(string: "te1")!, deletionDate: Date()),
    ]
  }

  func testInitializationFetchesCategories() {
    XCTAssertEqual(viewModel.state, .nothingSelected)
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content).count, Int(bookmarksManagerMock.recentlyDeletedCategoriesCount()))
  }

  // MARK: - Selection Tests

  func testSelectAndDeselectSpecificCategory() {
    let specificIndexPath = IndexPath(row: 0, section: 0)
    viewModel.selectCategory(at: specificIndexPath)
    XCTAssertTrue(viewModel.selectedIndexPaths.contains(specificIndexPath))

    viewModel.deselectCategory(at: specificIndexPath)
    XCTAssertFalse(viewModel.selectedIndexPaths.contains(specificIndexPath))
  }

  func testSelectAndDeselectSpecificCategories() {
    let indexPath1 = IndexPath(row: 0, section: 0)
    let indexPath2 = IndexPath(row: 1, section: 0)
    let indexPath3 = IndexPath(row: 2, section: 0)
    viewModel.selectCategory(at: indexPath1)
    viewModel.selectCategory(at: indexPath2)
    viewModel.selectCategory(at: indexPath3)
    XCTAssertTrue(viewModel.selectedIndexPaths.contains(indexPath1))
    XCTAssertTrue(viewModel.selectedIndexPaths.contains(indexPath2))
    XCTAssertTrue(viewModel.selectedIndexPaths.contains(indexPath3))

    viewModel.deselectCategory(at: indexPath1)
    XCTAssertFalse(viewModel.selectedIndexPaths.contains(indexPath1))
    XCTAssertEqual(viewModel.state, .someSelected)

    viewModel.deselectCategory(at: indexPath2)
    viewModel.deselectCategory(at: indexPath3)
    XCTAssertEqual(viewModel.selectedIndexPaths.count, .zero)
    XCTAssertEqual(viewModel.state, .nothingSelected)
  }

  func testStateChangesOnSelection() {
    let indexPath = IndexPath(row: 1, section: 0)
    viewModel.selectCategory(at: indexPath)
    XCTAssertEqual(viewModel.state, .someSelected)

    viewModel.deselectCategory(at: indexPath)
    XCTAssertEqual(viewModel.state, .nothingSelected)
  }

  // MARK: - Searching Tests

  func testBackspacingAndClearingSearchRestoreMatchingLists() {
    viewModel.search("test")
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content).map(\.title), ["test1", "test2"])

    viewModel.search("te")
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content).map(\.title), ["test1", "test2", "te1"])

    viewModel.search("")
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content).map(\.title), ["test1", "test2", "lol", "te1"])
  }

  func testSearchWithNoResults() {
    viewModel.search("xyz") // Assuming "xyz" matches no category names
    XCTAssertTrue(viewModel.filteredDataSource.allSatisfy(\.content.isEmpty))
  }

  func testCancelSearchRestoresDataSource() {
    let searchText = "test"
    viewModel.search(searchText)
    XCTAssertEqual(viewModel.state, .searching)
    XCTAssertTrue(viewModel.filteredDataSource.allSatisfy { $0.content.allSatisfy { $0.title.localizedCaseInsensitiveContains(searchText) } })
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content).count, 2)

    viewModel.cancelSearching()
    XCTAssertEqual(viewModel.state, .nothingSelected)
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content).count, 4)
  }

  // MARK: - Deletion Tests

  func testDeleteCategory() {
    viewModel.search("lol")
    viewModel.deleteCategory(at: IndexPath(row: 0, section: 0))
    XCTAssertEqual(bookmarksManagerMock.deletedURLs.map(\.absoluteString), ["lol"])
    XCTAssertTrue(bookmarksManagerMock.recoveredURLs.isEmpty)
  }

  func testDeletingAnEmptySelectionDoesNothing() {
    viewModel.deleteSelectedCategories()
    XCTAssertTrue(bookmarksManagerMock.deletedURLs.isEmpty)
    XCTAssertEqual(bookmarksManagerMock.categories.count, 4)
  }

  func testDeleteSelectedCategories() {
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    viewModel.selectCategory(at: IndexPath(row: 1, section: 0))
    viewModel.deleteSelectedCategories()
    XCTAssertEqual(viewModel.state, .nothingSelected)
    XCTAssertEqual(bookmarksManagerMock.categories.count, 2)
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content).count, 2)
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content).count, Int(bookmarksManagerMock.recentlyDeletedCategoriesCount()))
  }

  // MARK: - Recovery Tests

  func testRecoverCategory() {
    viewModel.recoverCategory(at: IndexPath(row: 0, section: 0))
    XCTAssertEqual(viewModel.state, .nothingSelected)
    XCTAssertEqual(bookmarksManagerMock.recoveredURLs.map(\.absoluteString), ["test1"])
    XCTAssertTrue(bookmarksManagerMock.deletedURLs.isEmpty)
  }

  func testRecoverAll() {
    viewModel.recoverSelectedCategories()
    XCTAssertEqual(viewModel.state, .nothingSelected)
    XCTAssertEqual(bookmarksManagerMock.categories.count, 0)
  }

  func testRecoverAllWhenSomeAreSelected() {
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    viewModel.selectCategory(at: IndexPath(row: 1, section: 0))
    viewModel.recoverSelectedCategories()
    XCTAssertEqual(viewModel.state, .nothingSelected)
    XCTAssertEqual(bookmarksManagerMock.categories.count, 2)
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content).count, Int(bookmarksManagerMock.recentlyDeletedCategoriesCount()))
  }

  func testBulkActionsCannotAffectHiddenListsAfterClearingSelection() {
    viewModel.search("test")
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    viewModel.cancelSelecting()

    XCTAssertNil(viewModel.prepareDeleteAll())
    viewModel.deleteSelectedCategories()
    viewModel.recoverSelectedCategories()

    XCTAssertTrue(bookmarksManagerMock.deletedURLs.isEmpty)
    XCTAssertTrue(bookmarksManagerMock.recoveredURLs.isEmpty)
    XCTAssertEqual(bookmarksManagerMock.categories.count, 4)
  }

  func testSelectedSearchResultUsesFilteredIndexForBothActions() {
    let first = IndexPath(row: 0, section: 0)
    viewModel.search("lol")
    viewModel.selectCategory(at: first)
    viewModel.recoverSelectedCategories()
    XCTAssertEqual(bookmarksManagerMock.recoveredURLs.map(\.absoluteString), ["lol"])

    viewModel.search("te1")
    viewModel.selectCategory(at: first)
    viewModel.deleteSelectedCategories()
    XCTAssertEqual(bookmarksManagerMock.deletedURLs.map(\.absoluteString), ["te1"])
    XCTAssertEqual(bookmarksManagerMock.categories.map(\.title), ["test1", "test2"])
  }

  func testDeleteAllWhenEveryListMatchesSearch() throws {
    bookmarksManagerMock.categories.removeLast(2)
    viewModel.onBookmarksLoadFinished()
    viewModel.search("test")
    let confirm = try XCTUnwrap(viewModel.prepareDeleteAll())
    XCTAssertTrue(bookmarksManagerMock.deletedURLs.isEmpty)
    confirm()
    XCTAssertEqual(bookmarksManagerMock.deletedURLs.map(\.absoluteString), ["test1", "test2"])
  }

  func testRecoverAllWhenEveryListMatchesSearch() {
    bookmarksManagerMock.categories.removeLast(2)
    viewModel.onBookmarksLoadFinished()
    viewModel.search("test")
    viewModel.recoverSelectedCategories()
    XCTAssertEqual(bookmarksManagerMock.recoveredURLs.map(\.absoluteString), ["test1", "test2"])
  }

  func testConfirmationOnlyDeletesListsStillPresentFromTheOriginalSnapshot() throws {
    let confirm = try XCTUnwrap(viewModel.prepareDeleteAll())
    let incoming = RecentlyDeletedCategory(title: "test1", fileURL: URL(fileURLWithPath: "New"), deletionDate: Date())
    bookmarksManagerMock.categories.removeFirst()
    bookmarksManagerMock.categories.insert(incoming, at: 0)
    viewModel.onBookmarksLoadFinished()

    confirm()

    XCTAssertEqual(bookmarksManagerMock.deletedURLs.map(\.absoluteString), ["test2", "lol", "te1"])
    XCTAssertEqual(bookmarksManagerMock.categories, [incoming])
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content), [incoming])
  }

  @MainActor
  func testConfirmedDeleteAllClosesBeforeQueuedRefresh() async throws {
    let confirm = try XCTUnwrap(viewModel.prepareDeleteAll())
    let incoming = RecentlyDeletedCategory(title: "New", fileURL: URL(fileURLWithPath: "New"), deletionDate: Date())
    bookmarksManagerMock.categories.append(incoming)
    bookmarksManagerMock.observer?.onBookmarksCategoryDeleted?(1)
    var didClose = false
    viewModel.onCategoriesIsEmpty = { didClose = true }

    confirm()
    XCTAssertTrue(didClose)
    bookmarksManagerMock.observer?.onBookmarksCategoryDeleted?(2)
    bookmarksManagerMock.observer?.onBookmarksLoadFinished?()
    await bookmarksManagerMock.drainMainQueue()
    XCTAssertNil(viewModel.prepareDeleteAll())
    XCTAssertEqual(bookmarksManagerMock.categories, [incoming])
    XCTAssertTrue(viewModel.filteredDataSource.isEmpty)
  }

  @MainActor
  func testPendingRefreshStillRunsAfterDeletingOneOfSeveralLists() async {
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    for name in ["New", "Lake"] {
      let incoming = RecentlyDeletedCategory(title: name, fileURL: URL(fileURLWithPath: name), deletionDate: Date())
      bookmarksManagerMock.categories.insert(incoming, at: 0)
      bookmarksManagerMock.observer?.onBookmarksCategoryDeleted?(1)
    }

    viewModel.deleteSelectedCategories()

    await bookmarksManagerMock.drainMainQueue()
    XCTAssertEqual(bookmarksManagerMock.deletedURLs.map(\.absoluteString), ["test1"])
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content).map(\.title), ["Lake", "New", "test2", "lol", "te1"])
    XCTAssertEqual(bookmarksManagerMock.fetchCount, 2)
  }

  @MainActor
  func testRefreshDuringRowPressKeepsTheOriginalTarget() async {
    viewModel.isRefreshDeferred = true
    let incoming = RecentlyDeletedCategory(title: "New", fileURL: URL(fileURLWithPath: "New"), deletionDate: Date())
    bookmarksManagerMock.categories.insert(incoming, at: 0)
    viewModel.onBookmarksLoadFinished()
    viewModel.onBookmarksCategoryDeleted(1)
    await bookmarksManagerMock.drainMainQueue()
    XCTAssertEqual(bookmarksManagerMock.fetchCount, 1)

    viewModel.isRefreshDeferred = false
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    await bookmarksManagerMock.drainMainQueue()
    XCTAssertEqual(bookmarksManagerMock.fetchCount, 2)
    viewModel.deleteSelectedCategories()
    XCTAssertEqual(bookmarksManagerMock.deletedURLs.map(\.absoluteString), ["test1"])
  }

  @MainActor
  func testDeleteAllPressExcludesListsArrivingBeforeRelease() async throws {
    let incoming = RecentlyDeletedCategory(title: "New", fileURL: URL(fileURLWithPath: "New"), deletionDate: Date())
    bookmarksManagerMock.categories.append(incoming)
    viewModel.onBookmarksCategoryDeleted(1)
    viewModel.isRefreshDeferred = true
    await bookmarksManagerMock.drainMainQueue()

    viewModel.isRefreshDeferred = false
    let confirm = try XCTUnwrap(viewModel.prepareDeleteAll())
    await bookmarksManagerMock.drainMainQueue()
    confirm()
    XCTAssertEqual(bookmarksManagerMock.categories, [incoming])
    XCTAssertEqual(viewModel.filteredDataSource.flatMap(\.content), [incoming])
  }

  func testRefreshKeepsOnlySurvivingSelectedLists() throws {
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    viewModel.selectCategory(at: IndexPath(row: 2, section: 0))
    viewModel.selectCategory(at: IndexPath(row: 3, section: 0))
    bookmarksManagerMock.categories = try ["other", "te1", "lol"].map { name in
      let url = try XCTUnwrap(URL(string: name))
      return RecentlyDeletedCategory(title: name == "te1" ? name : "lol", fileURL: url, deletionDate: Date())
    }
    viewModel.onBookmarksLoadFinished()

    viewModel.recoverSelectedCategories()
    XCTAssertEqual(bookmarksManagerMock.recoveredURLs.map(\.absoluteString), ["te1", "lol"])
  }

  func testEmptyRefreshClearsSelectionAndRows() {
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    bookmarksManagerMock.categories = []
    viewModel.onBookmarksLoadFinished()

    XCTAssertTrue(viewModel.selectedIndexPaths.isEmpty)
    XCTAssertTrue(viewModel.filteredDataSource.isEmpty)
    viewModel.deleteSelectedCategories()
    viewModel.recoverSelectedCategories()
    XCTAssertTrue(bookmarksManagerMock.deletedURLs.isEmpty)
    XCTAssertTrue(bookmarksManagerMock.recoveredURLs.isEmpty)
  }
}
