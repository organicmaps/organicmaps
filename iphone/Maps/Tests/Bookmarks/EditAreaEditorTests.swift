@testable import Organic_Maps__Debug_
import XCTest

final class EditAreaEditorTests: XCTestCase {
  private let manager = BookmarksManager.shared()

  func testReturningToTheListSavesEdits() throws {
    let group = try importArea()
    let area = try XCTUnwrap(group.areas.first)
    let window = try makeNavigationWindow()
    defer { window.isHidden = true }
    let navigation = try XCTUnwrap(window.rootViewController as? UINavigationController)

    let saved = expectation(description: "Returning to the list saved the area")
    let editor = EditTrackOrAreaViewController(area: area) { changed in
      if changed {
        saved.fulfill()
      }
    }
    showEditor(editor, in: navigation)
    makeDraft(in: editor)

    navigation.popViewController(animated: true)
    wait(for: [saved], timeout: 2)
    XCTAssertEqual(manager.area(withId: area.areaId)?.name, "Renamed meadow")
    XCTAssertEqual(manager.area(withId: area.areaId)?.isVisible, false)
  }

  func testChangingTheListMovesTheAreaWhenLeavingTheEditor() throws {
    let source = try importArea()
    let area = try XCTUnwrap(source.areas.first)
    let destination = try importArea()
    let destinationId = destination.categoryId
    let window = try makeNavigationWindow()
    defer { window.isHidden = true }
    let navigation = try XCTUnwrap(window.rootViewController as? UINavigationController)

    let saved = expectation(description: "Area was moved to the selected list")
    let editor = EditTrackOrAreaViewController(area: area) { changed in
      if changed {
        saved.fulfill()
      }
    }
    showEditor(editor, in: navigation)
    makeDraft(in: editor)
    let picker = SelectBookmarkGroupViewController(groupId: source.categoryId)
    editor.bookmarkGroupViewController(picker, didSelect: destination.title, groupId: destinationId)

    navigation.popViewController(animated: true)
    wait(for: [saved], timeout: 2)
    XCTAssertEqual(manager.area(withId: area.areaId)?.name, "Renamed meadow")
    XCTAssertEqual(manager.area(withId: area.areaId)?.groupId, destinationId)
  }

  func testResigningActiveSavesEditsAndCanRestoreTheOriginalName() throws {
    let group = try importArea()
    let area = try XCTUnwrap(group.areas.first)
    let editor = EditTrackOrAreaViewController(area: area, editCompletion: { _ in })
    editor.loadViewIfNeeded()
    makeDraft(in: editor)

    NotificationCenter.default.post(name: UIApplication.willResignActiveNotification, object: UIApplication.shared)
    XCTAssertEqual(manager.area(withId: area.areaId)?.name, "Renamed meadow")
    XCTAssertEqual(manager.area(withId: area.areaId)?.isVisible, false)

    editor.textFieldCell(SettingsTextFieldCell(style: .default, reuseIdentifier: nil), didChangeText: area.name)
    NotificationCenter.default.post(name: UIApplication.willResignActiveNotification, object: UIApplication.shared)
    XCTAssertEqual(manager.area(withId: area.areaId)?.name, area.name)
  }

  func testUnnamedAreaAcceptsAndSavesAnEmptyName() throws {
    let group = try importArea(name: nil)
    let area = try XCTUnwrap(group.areas.first)
    XCTAssertEqual(area.name, "")

    let editor = EditTrackOrAreaViewController(area: area, editCompletion: { _ in })
    editor.loadViewIfNeeded()
    let cell = try XCTUnwrap(editor.tableView(editor.tableView, cellForRowAt: IndexPath(row: 0, section: 0)) as? SettingsTextFieldCell)
    XCTAssertEqual(cell.contentView.styleName, GlobalStyleSheet.background.rawValue)

    editor.textFieldCell(cell, didChangeText: "Meadow")
    NotificationCenter.default.post(name: UIApplication.willResignActiveNotification, object: UIApplication.shared)
    XCTAssertEqual(manager.area(withId: area.areaId)?.name, "Meadow")

    editor.textFieldCell(cell, didChangeText: "")
    XCTAssertEqual(cell.contentView.styleName, GlobalStyleSheet.background.rawValue)
    NotificationCenter.default.post(name: UIApplication.willResignActiveNotification, object: UIApplication.shared)
    XCTAssertEqual(manager.area(withId: area.areaId)?.name, "")

    let listView = MockBookmarksListView()
    let router = BookmarksListRouter(viewController: UIViewController(), coordinator: nil)
    let interactor = BookmarksListInteractor(markGroupId: group.categoryId)
    let presenter = BookmarksListPresenter(view: listView, router: router, interactor: interactor)
    presenter.viewDidLoad()
    XCTAssertEqual(listView.sections.last?.editableItems.map(\.name), [L("unnamed_area")])
  }

  func testDeleteRemovesTheAreaWithoutConfirmationAndClosesTheEditor() throws {
    let group = try importArea()
    let area = try XCTUnwrap(group.areas.first)
    let window = try makeNavigationWindow()
    defer { window.isHidden = true }
    let navigation = try XCTUnwrap(window.rootViewController as? UINavigationController)

    let editor = EditTrackOrAreaViewController(area: area, editCompletion: { _ in })
    navigation.pushViewController(editor, animated: false)
    editor.loadViewIfNeeded()
    window.layoutIfNeeded()
    makeDraft(in: editor)

    let table = try XCTUnwrap(editor.tableView)
    let deleteRow = IndexPath(row: 0, section: editor.numberOfSections(in: table) - 1)
    table.scrollToRow(at: deleteRow, at: .bottom, animated: false)
    table.layoutIfNeeded()
    let deleteCell = try XCTUnwrap(table.cellForRow(at: deleteRow))
    editor.cellDidPressButton(deleteCell)
    XCTAssertNil(editor.presentedViewController)
    XCTAssertNil(manager.area(withId: area.areaId))
    let closed = NSPredicate { _, _ in navigation.topViewController !== editor }
    wait(for: [XCTNSPredicateExpectation(predicate: closed, object: nil)], timeout: 2)
  }

  private func makeDraft(in editor: EditTrackOrAreaViewController) {
    editor.textFieldCell(SettingsTextFieldCell(style: .default, reuseIdentifier: nil), didChangeText: "Renamed meadow")
    editor.switchCell(SettingsTableViewSwitchCell(style: .default, reuseIdentifier: nil), didChangeValue: false)
  }

  private func makeNavigationWindow() throws -> UIWindow {
    let scene = try XCTUnwrap(UIApplication.shared.connectedScenes
      .compactMap { $0 as? UIWindowScene }
      .first { $0.activationState == .foregroundActive })
    let previousKeyWindow = scene.windows.first { $0.isKeyWindow }
    let window = UIWindow(windowScene: scene)
    window.frame = scene.coordinateSpace.bounds
    window.rootViewController = UINavigationController(rootViewController: UIViewController())
    window.makeKeyAndVisible()
    addTeardownBlock { previousKeyWindow?.makeKey() }
    return window
  }

  private func showEditor(_ editor: EditTrackOrAreaViewController, in navigation: UINavigationController) {
    navigation.pushViewController(editor, animated: true)
    let appeared = NSPredicate { _, _ in
      editor.viewIfLoaded?.window != nil && navigation.transitionCoordinator == nil
    }
    wait(for: [XCTNSPredicateExpectation(predicate: appeared, object: nil)], timeout: 2)
  }

  private func importArea(name: String? = "Meadow") throws -> BookmarkGroup {
    let title = "AreaEditorTest-\(UUID().uuidString)"
    let url = FileManager.default.temporaryDirectory.appendingPathComponent(title).appendingPathExtension("kml")
    let imported = expectation(description: "KML area was imported")
    let observer = AreaImportObserver { [manager] in
      manager.sortedUserCategories().contains { $0.title == title }
    } completion: {
      imported.fulfill()
    }
    let areaName = name.map { "<name>\($0)</name>" } ?? ""
    let kml = """
    <kml><Document><name>\(title)</name>
      <Placemark>\(areaName)<Polygon><outerBoundaryIs><LinearRing>
        <coordinates>1,1 5,1 5,5 1,5 1,1</coordinates>
      </LinearRing></outerBoundaryIs></Polygon></Placemark>
    </Document></kml>
    """
    try kml.write(to: url, atomically: true, encoding: .utf8)
    defer { try? FileManager.default.removeItem(at: url) }

    manager.add(observer)
    defer { manager.remove(observer) }
    manager.loadBookmarkFile(url)
    wait(for: [imported], timeout: 5)
    let group = try XCTUnwrap(manager.sortedUserCategories().first { $0.title == title })
    let groupId = group.categoryId
    addTeardownBlock { [manager] in
      if manager.hasCategory(groupId) {
        manager.deleteCategory(groupId)
      }
      let trashed = manager.getRecentlyDeletedCategories().filter { $0.fileURL.lastPathComponent.hasPrefix(title) }
      manager.deleteRecentlyDeletedCategory(at: trashed.map(\.fileURL))
    }
    return group
  }
}

private final class AreaImportObserver: NSObject, BookmarksObserver {
  private let isImported: () -> Bool
  private var completion: (() -> Void)?

  init(isImported: @escaping () -> Bool, completion: @escaping () -> Void) {
    self.isImported = isImported
    self.completion = completion
  }

  func onBookmarksLoadFinished() {
    guard isImported() else { return }
    completion?()
    completion = nil
  }
}
