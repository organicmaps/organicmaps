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

  func testInitialLists() {
    XCTAssertEqual(viewModel.visibleCategories, bookmarksManagerMock.categories)
    XCTAssertTrue(viewModel.canPerformBulkActions)
  }

  func testBackspacingAndClearingSearchRestoreMatchingLists() {
    viewModel.search("test")
    XCTAssertEqual(viewModel.visibleCategories.map(\.title), ["test1", "test2"])

    viewModel.search("te")
    XCTAssertEqual(viewModel.visibleCategories.map(\.title), ["test1", "test2", "te1"])

    viewModel.search("")
    XCTAssertEqual(viewModel.visibleCategories.map(\.title), ["test1", "test2", "lol", "te1"])
  }

  func testSearchWithNoResults() {
    viewModel.search("xyz")
    XCTAssertTrue(viewModel.visibleCategories.isEmpty)
    XCTAssertFalse(viewModel.canPerformBulkActions)
  }

  func testEmptySelectionDoesNothing() {
    viewModel.deleteCategories(at: [])
    viewModel.recoverCategories(at: [])
    XCTAssertTrue(bookmarksManagerMock.deletedURLs.isEmpty)
    XCTAssertTrue(bookmarksManagerMock.recoveredURLs.isEmpty)
    XCTAssertEqual(bookmarksManagerMock.categories.count, 4)
  }

  func testPreparingDeleteAllAfterDeletingSelectedListsKeepsTheRest() throws {
    viewModel.deleteCategories(at: [0, 2])
    let confirm = try XCTUnwrap(viewModel.prepareDeleteAll())

    XCTAssertEqual(bookmarksManagerMock.deletedURLs.map(\.absoluteString), ["test1", "lol"])
    XCTAssertEqual(viewModel.visibleCategories.map(\.title), ["test2", "te1"])

    confirm()
    XCTAssertTrue(bookmarksManagerMock.categories.isEmpty)
  }

  func testRecoverSelectedCategories() {
    viewModel.recoverCategories(at: [0, 2])
    XCTAssertEqual(bookmarksManagerMock.recoveredURLs.map(\.absoluteString), ["test1", "lol"])
    XCTAssertEqual(viewModel.visibleCategories.map(\.title), ["test2", "te1"])
  }

  func testBulkActionsCannotAffectHiddenLists() {
    viewModel.search("test")
    XCTAssertNil(viewModel.prepareDeleteAll())
    viewModel.recoverAll()
    XCTAssertTrue(bookmarksManagerMock.deletedURLs.isEmpty)
    XCTAssertTrue(bookmarksManagerMock.recoveredURLs.isEmpty)
    XCTAssertEqual(bookmarksManagerMock.categories.count, 4)
  }

  func testSelectedSearchResultUsesFilteredIndexForBothActions() {
    viewModel.search("lol")
    viewModel.recoverCategories(at: [0])
    XCTAssertEqual(bookmarksManagerMock.recoveredURLs.map(\.absoluteString), ["lol"])
    XCTAssertTrue(viewModel.visibleCategories.isEmpty)

    viewModel.search("te1")
    viewModel.deleteCategories(at: [0])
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
    viewModel.recoverAll()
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
    XCTAssertEqual(viewModel.visibleCategories, [incoming])
  }

  func testOnlyChangedListsResetSearch() {
    viewModel.search("test")
    bookmarksManagerMock.observer?.onBookmarksLoadFinished?()
    XCTAssertEqual(viewModel.visibleCategories.map(\.title), ["test1", "test2"])

    let incoming = RecentlyDeletedCategory(title: "New", fileURL: URL(fileURLWithPath: "New"), deletionDate: Date())
    bookmarksManagerMock.categories.append(incoming)
    bookmarksManagerMock.observer?.onBookmarksCategoryDeleted?(1)

    XCTAssertEqual(viewModel.visibleCategories, bookmarksManagerMock.categories)
    XCTAssertTrue(viewModel.canPerformBulkActions)
  }

  func testDeletingAllListsNotifiesWhenEmptyAndStopsObserving() throws {
    var notified = false
    viewModel.onCategoriesIsEmpty = { notified = true }
    let confirm = try XCTUnwrap(viewModel.prepareDeleteAll())
    confirm()

    XCTAssertTrue(notified)
    XCTAssertNil(bookmarksManagerMock.observer)
    XCTAssertTrue(viewModel.visibleCategories.isEmpty)
  }

  func testEmptyRefreshDisablesBulkActions() {
    var notified = false
    viewModel.onCategoriesIsEmpty = { notified = true }
    bookmarksManagerMock.categories = []
    viewModel.onBookmarksLoadFinished()

    XCTAssertTrue(notified)
    XCTAssertTrue(viewModel.visibleCategories.isEmpty)
    XCTAssertFalse(viewModel.canPerformBulkActions)
  }
}
