@testable import Organic_Maps__Debug_
import UIKit
import XCTest

final class RecentlyDeletedCategoriesViewControllerTests: XCTestCase {
  @MainActor
  func testIncomingDeletionRestoresSelectedRowAndKeepsDeleteScopedToIt() throws {
    let manager = MockRecentlyDeletedCategoriesManager()
    manager.categories = ["Cafe", "Park"].map {
      RecentlyDeletedCategory(title: $0, fileURL: URL(fileURLWithPath: $0), deletionDate: Date())
    }
    let viewModel = RecentlyDeletedCategoriesViewModel(bookmarksManager: manager)
    let controller = RecentlyDeletedCategoriesViewController(viewModel: viewModel)
    let table = try XCTUnwrap(controller.view.subviews.compactMap { $0 as? UITableView }.first)
    let first = IndexPath(row: 0, section: 0)
    table.selectRow(at: first, animated: false, scrollPosition: .none)
    controller.tableView(table, didSelectRowAt: first)

    manager.categories.insert(RecentlyDeletedCategory(title: "Lake", fileURL: URL(fileURLWithPath: "Lake"), deletionDate: Date()), at: 0)
    viewModel.onBookmarksCategoryDeleted(1)

    XCTAssertEqual(table.numberOfRows(inSection: 0), 3)
    XCTAssertEqual(table.indexPathsForSelectedRows, [IndexPath(row: 1, section: 0)])
    XCTAssertFalse(controller.toolBar.isHidden)
    XCTAssertEqual(controller.toolBar.items?.compactMap(\.title), [L("recover"), L("delete")])
    viewModel.deleteSelectedCategories()
    XCTAssertEqual(manager.deletedURLs.map(\.lastPathComponent), ["Cafe"])
  }

  @MainActor
  func testToolbarTracksSearchResultsAndSelection() throws {
    let manager = MockRecentlyDeletedCategoriesManager()
    manager.categories = ["Cafe One", "Cafe Two", "Park"].map {
      RecentlyDeletedCategory(title: $0, fileURL: URL(fileURLWithPath: $0), deletionDate: Date())
    }
    let viewModel = RecentlyDeletedCategoriesViewModel(bookmarksManager: manager)
    let controller = RecentlyDeletedCategoriesViewController(viewModel: viewModel)
    controller.loadViewIfNeeded()
    let toolBar = controller.toolBar
    let searchBar = try XCTUnwrap(controller.navigationItem.searchController?.searchBar)

    XCTAssertFalse(toolBar.isHidden)
    XCTAssertEqual(toolBar.items?.compactMap(\.title), [L("recover_all"), L("delete_all")])

    controller.searchBarTextDidBeginEditing(searchBar)
    XCTAssertTrue(toolBar.isHidden)
    controller.searchBarTextDidEndEditing(searchBar)
    XCTAssertFalse(toolBar.isHidden)

    controller.searchBarTextDidBeginEditing(searchBar)
    controller.searchBar(searchBar, textDidChange: "Cafe")
    controller.searchBarTextDidEndEditing(searchBar)
    XCTAssertTrue(toolBar.isHidden)

    viewModel.selectCategory(at: IndexPath(row: 0, section: 0))
    XCTAssertFalse(toolBar.isHidden)
    XCTAssertEqual(toolBar.items?.compactMap(\.title), [L("recover"), L("delete")])

    viewModel.cancelSelecting()
    XCTAssertTrue(toolBar.isHidden)

    controller.searchBarTextDidBeginEditing(searchBar)
    controller.searchBar(searchBar, textDidChange: "Cafe")
    controller.searchBarTextDidEndEditing(searchBar)
    XCTAssertEqual(viewModel.state, .searching)

    manager.categories.removeLast()
    viewModel.onBookmarksLoadFinished()
    XCTAssertEqual(viewModel.state, .searching)
    XCTAssertFalse(toolBar.isHidden)
    XCTAssertEqual(toolBar.items?.compactMap(\.title), [L("recover_all"), L("delete_all")])
  }

  @MainActor
  func testToolbarIsHiddenWhenNoListsAreLoaded() {
    let viewModel = RecentlyDeletedCategoriesViewModel(bookmarksManager: MockRecentlyDeletedCategoriesManager())
    let controller = RecentlyDeletedCategoriesViewController(viewModel: viewModel)
    controller.loadViewIfNeeded()

    XCTAssertTrue(controller.toolBar.isHidden)
  }
}
