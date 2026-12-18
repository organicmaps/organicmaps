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
    XCTAssertEqual(viewModel.filteredDataSource.count, Int(bookmarksManagerMock.recentlyDeletedCategoriesCount()))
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

  func testUnchangedRefreshKeepsSelection() {
    viewModel.selectCategory(at: IndexPath(row: 1, section: 0))

    viewModel.onBookmarksLoadFinished()

    XCTAssertEqual(viewModel.state, .someSelected)
    viewModel.deleteSelectedCategories()
    XCTAssertEqual(bookmarksManagerMock.categories.map(\.title), ["test1", "lol", "te1"])
  }

  func testRefreshKeepsSelectionWhenFilteredRowsMove() {
    viewModel.search("test")
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    let newList = RecentlyDeletedCategory(title: "test0", fileURL: URL(fileURLWithPath: "test0"), deletionDate: Date())
    bookmarksManagerMock.categories.insert(newList, at: 0)

    viewModel.onBookmarksLoadFinished()

    XCTAssertEqual(viewModel.selectedIndexPaths, [IndexPath(row: 1, section: 0)])
    viewModel.deleteSelectedCategories()
    XCTAssertEqual(bookmarksManagerMock.deletedURLs.map(\.absoluteString), ["test1"])
    XCTAssertEqual(bookmarksManagerMock.categories.map(\.title), ["test0", "test2", "lol", "te1"])
  }

  func testRefreshKeepsOnlySurvivingSelections() {
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    viewModel.selectCategory(at: IndexPath(row: 2, section: 0))
    bookmarksManagerMock.categories.removeFirst()

    viewModel.onBookmarksLoadFinished()
    viewModel.recoverSelectedCategories()

    XCTAssertEqual(bookmarksManagerMock.recoveredURLs.map(\.absoluteString), ["lol"])
    XCTAssertEqual(bookmarksManagerMock.categories.map(\.title), ["test2", "te1"])
  }

  func testRefreshClearsSelectionWhenAllMatchingRowsDisappear() {
    viewModel.search("test")
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    viewModel.selectCategory(at: IndexPath(row: 1, section: 0))
    bookmarksManagerMock.categories.removeFirst(2)

    viewModel.onBookmarksLoadFinished()

    XCTAssertTrue(viewModel.selectedIndexPaths.isEmpty)
    viewModel.deleteSelectedCategories()
    XCTAssertEqual(bookmarksManagerMock.categories.map(\.title), ["lol", "te1"])
  }

  func testStateChangesOnSelection() {
    let indexPath = IndexPath(row: 1, section: 0)
    viewModel.selectCategory(at: indexPath)
    XCTAssertEqual(viewModel.state, .someSelected)

    viewModel.deselectCategory(at: indexPath)
    XCTAssertEqual(viewModel.state, .nothingSelected)
  }

  func testStateChangesOnDone() {
    let indexPath = IndexPath(row: 1, section: 0)
    viewModel.selectCategory(at: indexPath)
    XCTAssertEqual(viewModel.state, .someSelected)

    viewModel.cancelSelecting()
    XCTAssertEqual(viewModel.filteredDataSource.count, Int(bookmarksManagerMock.recentlyDeletedCategoriesCount()))
  }

  // MARK: - Searching Tests

  func testSearchWithEmptyString() {
    viewModel.search("")
    XCTAssertEqual(viewModel.filteredDataSource.count, 4)
  }

  func testSearchWithNoResults() {
    viewModel.search("xyz") // Assuming "xyz" matches no category names
    XCTAssertTrue(viewModel.filteredDataSource.isEmpty)
  }

  func testCancelSearchRestoresDataSource() {
    let searchText = "test"
    viewModel.search(searchText)
    XCTAssertEqual(viewModel.state, .searching)
    XCTAssertTrue(viewModel.filteredDataSource.allSatisfy { $0.title.localizedCaseInsensitiveContains(searchText) })
    XCTAssertEqual(viewModel.filteredDataSource.count, 2)

    viewModel.cancelSearching()
    XCTAssertEqual(viewModel.state, .nothingSelected)
    XCTAssertEqual(viewModel.filteredDataSource.count, 4)
  }

  // MARK: - Deletion Tests

  func testDeleteCategory() {
    let initialCount = bookmarksManagerMock.categories.count
    viewModel.deleteCategory(at: IndexPath(row: 0, section: 0))
    XCTAssertEqual(bookmarksManagerMock.categories.count, initialCount - 1)
  }

  func testBulkActionsWithoutSelectionWhileFilteredLeaveAllListsInTrash() {
    viewModel.search("test")
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    viewModel.cancelSelecting()

    XCTAssertFalse(viewModel.showsAllCategories)
    viewModel.deleteSelectedCategories()
    viewModel.recoverSelectedCategories()
    XCTAssertEqual(bookmarksManagerMock.categories.map(\.title), ["test1", "test2", "lol", "te1"])
  }

  func testDeletingEveryVisibleResultLeavesHiddenListsInTrash() {
    viewModel.search("lol")
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))

    viewModel.deleteSelectedCategories()

    XCTAssertEqual(bookmarksManagerMock.categories.map(\.title), ["test1", "test2", "te1"])
    XCTAssertFalse(viewModel.showsAllCategories)
  }

  func testCanDeleteAllAfterOpeningAndClosingSearchWithoutTyping() {
    viewModel.startSearching()
    viewModel.cancelSearching()

    XCTAssertTrue(viewModel.showsAllCategories)
  }

  func testCanDeleteAllWhenEveryListMatchesSearch() {
    viewModel.search("test")
    XCTAssertFalse(viewModel.showsAllCategories)

    bookmarksManagerMock.categories.removeLast(2)
    viewModel.fetchRecentlyDeletedCategories()

    XCTAssertEqual(viewModel.filteredDataSource.map(\.title), ["test1", "test2"])
    XCTAssertTrue(viewModel.showsAllCategories)
    viewModel.deleteSelectedCategories()
    XCTAssertTrue(bookmarksManagerMock.categories.isEmpty)
  }

  func testDeleteAllWhenNoOneIsSelected() {
    viewModel.deleteSelectedCategories()
    XCTAssertEqual(bookmarksManagerMock.categories.count, .zero)
  }

  func testDeleteAllWhenNoSoneAreSelected() {
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    viewModel.selectCategory(at: IndexPath(row: 1, section: 0))
    viewModel.deleteSelectedCategories()
    XCTAssertEqual(viewModel.state, .nothingSelected)
    XCTAssertEqual(bookmarksManagerMock.categories.count, 2)
    XCTAssertEqual(viewModel.filteredDataSource.count, 2)
    XCTAssertEqual(viewModel.filteredDataSource.count, Int(bookmarksManagerMock.recentlyDeletedCategoriesCount()))
  }

  // MARK: - Recovery Tests

  func testRecoverCategory() {
    viewModel.recoverCategory(at: IndexPath(row: 0, section: 0))
    XCTAssertEqual(viewModel.state, .nothingSelected)
    XCTAssertEqual(bookmarksManagerMock.categories.count, 3)
    XCTAssertEqual(viewModel.state, .nothingSelected)
  }

  func testRecoverAll() {
    viewModel.recoverSelectedCategories()
    XCTAssertEqual(viewModel.state, .nothingSelected)
    XCTAssertEqual(bookmarksManagerMock.categories.count, 0)
  }

  func testRecoveringSelectedResultLeavesHiddenListsInTrash() {
    viewModel.search("lol")
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))

    viewModel.recoverSelectedCategories()

    XCTAssertEqual(bookmarksManagerMock.recoveredURLs.map(\.absoluteString), ["lol"])
    XCTAssertTrue(bookmarksManagerMock.deletedURLs.isEmpty)
    XCTAssertEqual(bookmarksManagerMock.categories.map(\.title), ["test1", "test2", "te1"])
  }

  func testRecoverAllWhenSomeAreSelected() {
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    viewModel.selectCategory(at: IndexPath(row: 1, section: 0))
    viewModel.recoverSelectedCategories()
    XCTAssertEqual(viewModel.state, .nothingSelected)
    XCTAssertEqual(bookmarksManagerMock.categories.count, 2)
    XCTAssertEqual(viewModel.filteredDataSource.count, Int(bookmarksManagerMock.recentlyDeletedCategoriesCount()))
  }

  func testSearchFiltersCategories() {
    var searchText = "test"
    viewModel.search(searchText)
    XCTAssertEqual(viewModel.state, .searching)
    XCTAssertTrue(viewModel.filteredDataSource.allSatisfy { $0.title.localizedCaseInsensitiveContains(searchText) })

    searchText = "te"
    viewModel.search(searchText)
    XCTAssertEqual(viewModel.state, .searching)
    XCTAssertTrue(viewModel.filteredDataSource.allSatisfy { $0.title.localizedCaseInsensitiveContains(searchText) })
  }

  func testDeleteAllCategories() {
    viewModel.deleteSelectedCategories()
    XCTAssertTrue(bookmarksManagerMock.categories.isEmpty)
  }

  func testRecoverAllCategories() {
    viewModel.recoverSelectedCategories()
    XCTAssertTrue(bookmarksManagerMock.categories.isEmpty)
  }

  func testDeleteAndRecoverAllCategoriesWhenEmpty() {
    var emptyNotifications = 0
    viewModel.onCategoriesIsEmpty = { emptyNotifications += 1 }
    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    bookmarksManagerMock.categories = []
    viewModel.fetchRecentlyDeletedCategories()

    XCTAssertTrue(viewModel.filteredDataSource.isEmpty)
    XCTAssertTrue(viewModel.selectedIndexPaths.isEmpty)
    XCTAssertEqual(viewModel.state, .nothingSelected)
    viewModel.deleteSelectedCategories()
    viewModel.recoverSelectedCategories()
    XCTAssertEqual(emptyNotifications, 1)
  }

  func testMultipleStateTransitions() {
    XCTAssertEqual(viewModel.state, .nothingSelected)

    viewModel.startSearching()
    XCTAssertEqual(viewModel.state, .searching)

    viewModel.cancelSearching()
    viewModel.cancelSelecting()
    XCTAssertEqual(viewModel.state, .nothingSelected)
  }
}
