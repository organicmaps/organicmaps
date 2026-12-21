@testable import Organic_Maps__Debug_
import UIKit
import XCTest

final class RecentlyDeletedCategoriesViewControllerTests: XCTestCase {
  @MainActor
  private func showLists() throws -> (MockRecentlyDeletedCategoriesManager, RecentlyDeletedCategoriesViewModel, RecentlyDeletedCategoriesViewController) {
    let manager = MockRecentlyDeletedCategoriesManager()
    manager.categories = ["Cafe", "Park"].map {
      RecentlyDeletedCategory(title: $0, fileURL: URL(fileURLWithPath: $0), deletionDate: Date())
    }
    let model = RecentlyDeletedCategoriesViewModel(bookmarksManager: manager)
    let controller = RecentlyDeletedCategoriesViewController(viewModel: model)
    let scene = try XCTUnwrap(MapsAppDelegate.theApp().window?.windowScene)
    let window = UIWindow(windowScene: scene)
    window.rootViewController = controller
    window.isHidden = false
    addTeardownBlock { window.isHidden = true }
    controller.view.layoutIfNeeded()
    return (manager, model, controller)
  }

  @MainActor
  private func tap(_ title: String, in toolbar: UIToolbar) throws {
    let button = try XCTUnwrap(toolbar.items?.first { $0.title == title })
    let action = try XCTUnwrap(button.action)
    XCTAssertTrue(UIApplication.shared.sendAction(action, to: button.target, from: button, for: nil))
  }

  @MainActor
  func testSecondDeleteTapPresentsConfirmationWithoutDeletingRemainingLists() throws {
    let (manager, model, controller) = try showLists()
    let toolbar = controller.toolBar
    model.selectCategory(at: IndexPath(row: 0, section: 0))
    try tap(L("delete"), in: toolbar)
    XCTAssertNil(controller.presentedViewController)
    XCTAssertEqual(manager.deletedURLs.map(\.lastPathComponent), ["Cafe"])

    try tap(L("delete_all"), in: toolbar)
    let alert = try XCTUnwrap(controller.presentedViewController as? UIAlertController)
    XCTAssertEqual(alert.preferredStyle, .alert)
    XCTAssertEqual(alert.title, L("bookmarks_delete_all_confirmation"))
    XCTAssertEqual(alert.actions.first { $0.style == .cancel }?.title, L("cancel"))
    XCTAssertEqual(alert.actions.first { $0.style == .destructive }?.title, L("delete_all"))
    XCTAssertEqual(manager.categories.map(\.title), ["Park"])
  }

  @MainActor
  func testToolbarTracksVisibleListsAndSelectionDuringRefresh() throws {
    let (manager, model, controller) = try showLists()
    let search = try XCTUnwrap(controller.navigationItem.searchController?.searchBar)
    let toolbar = controller.toolBar
    controller.searchBarTextDidBeginEditing(search)
    controller.searchBar(search, textDidChange: "Cafe")
    controller.searchBarTextDidEndEditing(search)
    XCTAssertTrue(toolbar.isHidden)

    controller.searchBarTextDidBeginEditing(search)
    controller.searchBar(search, textDidChange: "a")
    XCTAssertTrue(toolbar.isHidden)
    controller.searchBarTextDidEndEditing(search)
    XCTAssertFalse(toolbar.isHidden)
    XCTAssertEqual(toolbar.items?.compactMap(\.title), [L("recover_all"), L("delete_all")])

    manager.categories.append(RecentlyDeletedCategory(title: "Zoo", fileURL: URL(fileURLWithPath: "Zoo"), deletionDate: Date()))
    model.onBookmarksLoadFinished()
    XCTAssertTrue(toolbar.isHidden)

    let table = controller.tableView
    let first = IndexPath(row: 0, section: 0)
    table.selectRow(at: first, animated: false, scrollPosition: .none)
    controller.tableView(table, didSelectRowAt: first)
    XCTAssertFalse(toolbar.isHidden)
    let clear = try XCTUnwrap(controller.navigationItem.rightBarButtonItem)
    let action = try XCTUnwrap(clear.action)
    XCTAssertTrue(UIApplication.shared.sendAction(action, to: clear.target, from: clear, for: nil))
    XCTAssertNil(table.indexPathsForSelectedRows)
    XCTAssertTrue(toolbar.isHidden)
    XCTAssertTrue(manager.deletedURLs.isEmpty)
    XCTAssertTrue(manager.recoveredURLs.isEmpty)

    table.selectRow(at: first, animated: false, scrollPosition: .none)
    controller.tableView(table, didSelectRowAt: first)
    manager.categories.insert(RecentlyDeletedCategory(title: "Lake", fileURL: URL(fileURLWithPath: "Lake"), deletionDate: Date()), at: 0)
    model.onBookmarksLoadFinished()

    XCTAssertEqual(table.indexPathsForSelectedRows, [IndexPath(row: 1, section: 0)])
    XCTAssertFalse(toolbar.isHidden)
    XCTAssertEqual(toolbar.items?.compactMap(\.title), [L("recover"), L("delete")])

    try tap(L("delete"), in: toolbar)
    XCTAssertEqual(manager.deletedURLs.map(\.lastPathComponent), ["Cafe"])
    XCTAssertTrue(toolbar.isHidden)

    table.selectRow(at: first, animated: false, scrollPosition: .none)
    controller.tableView(table, didSelectRowAt: first)
    try tap(L("recover"), in: toolbar)
    XCTAssertEqual(manager.recoveredURLs.map(\.lastPathComponent), ["Lake"])
    XCTAssertTrue(toolbar.isHidden)
  }
}
