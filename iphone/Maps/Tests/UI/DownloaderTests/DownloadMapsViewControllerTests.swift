@testable import Organic_Maps__Debug_
import UIKit
import XCTest

final class DownloadMapsViewControllerTests: XCTestCase {
  func test_LeavesAndFoldersShowInstalledOrTransferSizeForTheirStatus() throws {
    let installed: UInt64 = 330 * 1024 * 1024
    let transfer: UInt64 = 300 * 1024 * 1024
    let cell = try XCTUnwrap(
      UINib(nibName: "MWMMapDownloaderTableViewCell", bundle: .main)
        .instantiate(withOwner: nil).first as? MWMMapDownloaderTableViewCell
    )
    let label = try XCTUnwrap(cell.value(forKey: "downloadSize") as? UILabel)

    func check(_ attrs: MapNodeAttributes, _ status: MapNodeStatus, _ mode: MWMMapDownloaderMode, _ expected: UInt64) {
      attrs.setValue(status.rawValue, forKey: "nodeStatus")
      cell.mode = mode
      cell.config(attrs, searchQuery: nil)
      XCTAssertEqual(label.text, formattedSize(expected), "\(mode), \(status)")
      XCTAssertFalse(label.isHidden)
    }

    let leaf = Storage.shared().attributes(forCountry: "Slovenia_East")
    leaf.setValue(transfer, forKey: "downloadingSize")
    for status: MapNodeStatus in [.notDownloaded, .inQueue, .downloading, .applying, .error] {
      check(leaf, status, .available, transfer)
    }
    leaf.setValue(1, forKey: "downloadedMwmCount")
    leaf.setValue(installed, forKey: "downloadedSize")
    check(leaf, .onDiskOutOfDate, .downloaded, transfer)
    check(leaf, .onDisk, .downloaded, installed)

    let folder = Storage.shared().attributes(forCountry: "Slovenia")
    folder.setValue(1, forKey: "downloadedMwmCount")
    folder.setValue(installed, forKey: "downloadedSize")
    folder.setValue(transfer, forKey: "downloadingSize")
    check(folder, .partly, .available, transfer)
    check(folder, .partly, .downloaded, installed)
  }

  func test_DownloadProgressAndInstalledSizeRefreshWithoutChangingRows() throws {
    let attrs = Storage.shared().attributes(forCountry: "Slovenia_East")
    let source = DownloaderDataSourceMock([attrs])
    source.parentAttrs.setValue(139_000_000, forKey: "downloadedSize")
    let controller = try makeController(source)
    let row = try XCTUnwrap(
      controller.tableView.cellForRow(at: IndexPath(row: 0, section: 0)) as? MWMMapDownloaderTableViewCell
    )

    func checkProgress(map: CGFloat) {
      let predicate = NSPredicate { _, _ in
        abs(row.progress.progress - map) < 0.0001
      }
      wait(for: [XCTNSPredicateExpectation(predicate: predicate, object: nil)], timeout: 3)
      XCTAssertEqual(row.progress.progress, map, accuracy: 0.0001)
    }

    controller.processCountry(attrs.countryId,
                              progress: StorageProgress(mwmDownloaded: 25, mwmTotal: 100,
                                                        twmDownloaded: 150, twmTotal: 200))
    checkProgress(map: CGFloat(AppConstants.maxProgress) * 175 / 300)

    controller.processCountry("unrelated",
                              progress: StorageProgress(mwmDownloaded: 100, mwmTotal: 100,
                                                        twmDownloaded: 200, twmTotal: 200))
    checkProgress(map: CGFloat(AppConstants.maxProgress) * 175 / 300)

    controller.processCountry(attrs.countryId,
                              progress: StorageProgress(mwmDownloaded: 100, mwmTotal: 100,
                                                        twmDownloaded: 100, twmTotal: 200))
    checkProgress(map: CGFloat(AppConstants.maxProgress) * 2 / 3)

    controller.processCountry(attrs.countryId,
                              progress: StorageProgress(mwmDownloaded: 0, mwmTotal: 0,
                                                        twmDownloaded: 18, twmTotal: 20))
    checkProgress(map: CGFloat(AppConstants.maxProgress) * 0.9)

    let header = try XCTUnwrap(controller.tableView.headerView(forSection: 0))
    let initialTitle = try XCTUnwrap(header.textLabel?.text)
    XCTAssertTrue(initialTitle.localizedCaseInsensitiveContains(formattedSize(139_000_000)))
    source.resetCounts()
    source.parentAttrs.setValue(150_000_000, forKey: "downloadedSize")
    controller.processCountryEvent(attrs.countryId)
    waitForTableUpdates(controller)
    let updatedTitle = try XCTUnwrap(header.textLabel?.text)
    XCTAssertTrue(updatedTitle.localizedCaseInsensitiveContains(formattedSize(150_000_000)))
    XCTAssertEqual(initialTitle == initialTitle.localizedUppercase, updatedTitle == updatedTitle.localizedUppercase)
    XCTAssertEqual(source.parentAttributesCount, 1)
  }

  func test_AvailableRootRefreshesOnlyChangedVisibleRowsWithoutReadingWorldAttributes() throws {
    let items = ["Albania", "Andorra", "Armenia"].map { Storage.shared().attributes(forCountry: $0) }
    let source = DownloaderDataSourceMock(items)
    let controller = try makeController(source, mode: .available)
    XCTAssertEqual(controller.tableView.visibleCells.count, 3)
    XCTAssertTrue(controller.downloadAllViewContainer.isHidden)
    XCTAssertEqual(source.parentAttributesCount, 0)
    source.resetCounts()

    controller.processCountryEvent(items[0].countryId)
    controller.processCountryEvent(items[1].countryId)
    controller.processCountryEvent(source.getParentCountryId())
    controller.processCountryEvent(items[0].countryId)
    waitForTableUpdates(controller)

    XCTAssertEqual(source.reloadCount, 1)
    XCTAssertEqual(source.parentAttributesCount, 0)
    XCTAssertEqual(source.itemCounts, [items[0].countryId: 1, items[1].countryId: 1])
  }

  func test_ScrollingBackAfterCancellationShowsTheDownloadButton() throws {
    let parent = "Russian Federation"
    let items = Storage.shared().allCountries(withParent: parent).map { Storage.shared().attributes(forCountry: $0) }
    for item in items {
      item.setValue(MapNodeStatus.inQueue.rawValue, forKey: "nodeStatus")
    }
    let source = DownloaderDataSourceMock(items, parentId: parent)
    let controller = try makeController(source, mode: .available)
    let table = try XCTUnwrap(controller.tableView)
    table.scrollToRow(at: IndexPath(row: items.count / 2, section: 0), at: .middle, animated: false)
    table.layoutIfNeeded()
    let firstVisible = try XCTUnwrap(table.indexPathsForVisibleRows?.first)
    let neighbor = IndexPath(row: firstVisible.row - 1, section: 0)

    for item in items {
      item.setValue(MapNodeStatus.notDownloaded.rawValue, forKey: "nodeStatus")
      controller.processCountryEvent(item.countryId)
    }
    waitForTableUpdates(controller)
    table.scrollToRow(at: neighbor, at: .top, animated: false)
    table.layoutIfNeeded()
    let row = try XCTUnwrap(table.cellForRow(at: neighbor) as? MWMMapDownloaderTableViewCell)
    waitForTableUpdates(controller)
    XCTAssertEqual(row.progress.state, .normal)
  }

  func test_StatusBurstReloadsRowsAfterRegionDeletion() throws {
    let east = Storage.shared().attributes(forCountry: "Slovenia_East")
    let west = Storage.shared().attributes(forCountry: "Slovenia_West")
    let source = DownloaderDataSourceMock([east, west], parentId: "Slovenia")
    let controller = try makeController(source)
    XCTAssertEqual(source.parentAttributesCount, 1)
    source.resetCounts()
    source.items = [west]
    source.nextReloadChanged = true

    controller.processCountryEvent(east.countryId)
    controller.processCountryEvent(source.getParentCountryId())
    waitForTableUpdates(controller)

    XCTAssertEqual(source.reloadCount, 1)
    XCTAssertEqual(source.parentAttributesCount, 1)
    XCTAssertEqual(controller.tableView.numberOfRows(inSection: 0), 1)
    let row = try XCTUnwrap(
      controller.tableView.cellForRow(at: IndexPath(row: 0, section: 0)) as? MWMMapDownloaderTableViewCell
    )
    XCTAssertEqual(row.nodeAttrs.countryId, west.countryId)
  }

  private func makeController(_ source: DownloaderDataSourceMock,
                              mode: MWMMapDownloaderMode = .downloaded) throws -> DownloadMapsViewController {
    let storyboard = UIStoryboard(name: "Main", bundle: .main)
    let controller = try XCTUnwrap(
      storyboard.instantiateViewController(withIdentifier: "DownloadMapsViewController") as? DownloadMapsViewController
    )
    controller.dataSource = source
    controller.mode = mode
    let navigation = try XCTUnwrap(MapViewController.shared()?.navigationController)
    let stack = navigation.viewControllers
    addTeardownBlock { navigation.setViewControllers(stack, animated: false) }
    navigation.pushViewController(controller, animated: false)
    navigation.view.layoutIfNeeded()
    controller.view.layoutIfNeeded()
    return controller
  }

  private func waitForTableUpdates(_ controller: DownloadMapsViewController) {
    let refreshed = expectation(description: "Table updates")
    DispatchQueue.main.async { refreshed.fulfill() }
    wait(for: [refreshed], timeout: 3)
    controller.tableView.layoutIfNeeded()
  }
}

private final class DownloaderDataSourceMock: IDownloaderDataSource {
  let isRoot: Bool
  let parentAttrs: MapNodeAttributes
  var items: [MapNodeAttributes]
  var reloadCount = 0
  var parentAttributesCount = 0
  var itemCounts: [String: Int] = [:]
  var nextReloadChanged = false
  var isEmpty: Bool { items.isEmpty }
  var isSearching: Bool { false }
  var title: String { isRoot ? "Downloaded" : parentAttrs.nodeName }

  init(_ items: [MapNodeAttributes], parentId: String? = nil) {
    self.items = items
    isRoot = parentId == nil
    parentAttrs = parentId.map { Storage.shared().attributes(forCountry: $0) } ?? Storage.shared().attributesForRoot()
  }

  func getParentCountryId() -> String { parentAttrs.countryId }
  func parentAttributes() -> MapNodeAttributes {
    parentAttributesCount += 1
    return parentAttrs
  }

  func numberOfSections() -> Int { 1 }
  func numberOfItems(in _: Int) -> Int { items.count }
  func item(at indexPath: IndexPath) -> MapNodeAttributes {
    let item = items[indexPath.row]
    itemCounts[item.countryId, default: 0] += 1
    return item
  }

  func matchedName(at _: IndexPath) -> String? { nil }
  func title(for _: Int) -> String {
    DownloadedMapsDataSource.sectionTitle(for: parentAttrs, isRoot: isRoot)
  }
  func indexTitles() -> [String]? { nil }
  func dataSourceFor(_: String) -> IDownloaderDataSource { self }
  func reload() -> Bool {
    reloadCount += 1
    defer { nextReloadChanged = false }
    return nextReloadChanged
  }

  func resetCounts() {
    reloadCount = 0
    parentAttributesCount = 0
    itemCounts = [:]
  }

  func search(_: String, locale _: String, update: @escaping (Bool) -> Void) { update(true) }
  func cancelSearch() {}
}
