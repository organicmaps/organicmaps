@testable import Organic_Maps__Debug_
import UIKit
import XCTest

final class DownloadMapsViewControllerTests: XCTestCase {
  func test_LeavesAndFoldersShowInstalledOrTransferSizeForTheirStatus() throws {
    let attrs = MapNodeAttributes()
    attrs.setValue("Test", forKey: "nodeName")
    let installed: UInt64 = 330 * 1024 * 1024
    let transfer: UInt64 = 300 * 1024 * 1024
    attrs.setValue(installed, forKey: "downloadedSize")
    attrs.setValue(transfer, forKey: "downloadingSize")
    let cell = try XCTUnwrap(
      UINib(nibName: "MWMMapDownloaderTableViewCell", bundle: .main)
        .instantiate(withOwner: nil).first as? MWMMapDownloaderTableViewCell
    )
    let label = try XCTUnwrap(cell.value(forKey: "downloadSize") as? UILabel)
    for count in [1, 3] {
      attrs.setValue(count, forKey: "totalMwmCount")
      attrs.setValue(count > 1 ? 2 : 1, forKey: "downloadedMwmCount")
      attrs.setValue(count > 1, forKey: "hasChildren")
      let modes: [MWMMapDownloaderMode] = [.available, .downloaded]
      let statuses: [MapNodeStatus] = [.onDisk, .onDiskOutOfDate, .notDownloaded, .downloading,
                                       .inQueue, .applying, .error, .partly]
      for mode in modes {
        cell.mode = mode
        for status in statuses {
          attrs.setValue(status.rawValue, forKey: "nodeStatus")
          cell.config(attrs, searchQuery: nil)
          let expected = status == .onDisk || (status == .partly && mode == .downloaded) ? installed : transfer
          XCTAssertEqual(label.text, formattedSize(expected), "\(count) maps, \(mode), \(status)")
          XCTAssertFalse(label.isHidden)
        }
      }
    }
  }

  func test_DownloadProgressAndInstalledSizeRefreshWithoutChangingRows() throws {
    let attrs = Storage.shared().attributes(forCountry: "Slovenia_East")
    let source = DownloaderDataSourceMock(attrs: attrs, isRoot: true)
    let (controller, window) = try makeController(source)
    defer { window.isHidden = true }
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
    XCTAssertTrue(initialTitle.contains("139 MB"))
    let expected = initialTitle.replacingOccurrences(of: "139 MB", with: "150 MB")
    source.headerTitle = "Downloaded (150 MB)"
    controller.processCountryEvent(attrs.countryId)
    waitForStatusRefresh(controller)
    XCTAssertEqual(header.textLabel?.text, expected)
  }

  func test_StatusBurstRefreshesOnceAndEachChangedVisibleRowOnce() throws {
    let east = Storage.shared().attributes(forCountry: "Slovenia_East")
    let west = Storage.shared().attributes(forCountry: "Slovenia_West")
    let source = DownloaderDataSourceMock(attrs: east, isRoot: false)
    source.items = [east, west]
    let (controller, window) = try makeController(source)
    defer { window.isHidden = true }
    let firstRow = try XCTUnwrap(controller.tableView.cellForRow(at: IndexPath(row: 0, section: 0)))
    let secondRow = try XCTUnwrap(controller.tableView.cellForRow(at: IndexPath(row: 1, section: 0)))
    source.resetCounts()

    // Enqueueing a folder notifies every map and its ancestors synchronously.
    for _ in 0 ..< 20 {
      controller.processCountryEvent(east.countryId)
      controller.processCountryEvent(west.countryId)
      controller.processCountryEvent(source.getParentCountryId())
      controller.processCountryEvent("unrelated")
    }
    XCTAssertEqual(source.reloadCount, 0)
    XCTAssertEqual(source.parentAttributesCount, 0)
    waitForStatusRefresh(controller)

    XCTAssertEqual(source.reloadCount, 1)
    XCTAssertEqual(source.parentAttributesCount, 1)
    XCTAssertEqual(source.itemCounts, [east.countryId: 1, west.countryId: 1])
    XCTAssertTrue(controller.tableView.cellForRow(at: IndexPath(row: 0, section: 0)) === firstRow)
    XCTAssertTrue(controller.tableView.cellForRow(at: IndexPath(row: 1, section: 0)) === secondRow)
  }

  func test_StatusBurstReloadsRowsAfterRegionDeletion() throws {
    let east = Storage.shared().attributes(forCountry: "Slovenia_East")
    let west = Storage.shared().attributes(forCountry: "Slovenia_West")
    let source = DownloaderDataSourceMock(attrs: east, isRoot: false)
    source.items = [east, west]
    let (controller, window) = try makeController(source)
    defer { window.isHidden = true }
    source.resetCounts()
    source.items = [west]
    source.nextReloadChanged = true

    controller.processCountryEvent(east.countryId)
    controller.processCountryEvent(source.getParentCountryId())
    waitForStatusRefresh(controller)

    XCTAssertEqual(source.reloadCount, 1)
    XCTAssertEqual(source.parentAttributesCount, 1)
    XCTAssertEqual(controller.tableView.numberOfRows(inSection: 0), 1)
    let row = try XCTUnwrap(
      controller.tableView.cellForRow(at: IndexPath(row: 0, section: 0)) as? MWMMapDownloaderTableViewCell
    )
    XCTAssertEqual(row.nodeAttrs.countryId, west.countryId)
  }

  private func makeController(_ source: DownloaderDataSourceMock) throws -> (DownloadMapsViewController, UIWindow) {
    let storyboard = UIStoryboard(name: "Main", bundle: .main)
    let controller = try XCTUnwrap(
      storyboard.instantiateViewController(withIdentifier: "DownloadMapsViewController") as? DownloadMapsViewController
    )
    controller.dataSource = source
    let scene = try XCTUnwrap(UIApplication.shared.connectedScenes.first as? UIWindowScene)
    let window = UIWindow(windowScene: scene)
    window.frame = CGRect(x: 0, y: 0, width: 400, height: 640)
    window.rootViewController = controller
    window.isHidden = false
    controller.view.layoutIfNeeded()
    controller.tableView.layoutIfNeeded()
    return (controller, window)
  }

  private func waitForStatusRefresh(_ controller: DownloadMapsViewController) {
    let refreshed = expectation(description: "Batched status refresh")
    DispatchQueue.main.async { refreshed.fulfill() }
    wait(for: [refreshed], timeout: 3)
    controller.tableView.layoutIfNeeded()
  }
}

private final class DownloaderDataSourceMock: IDownloaderDataSource {
  let isRoot: Bool
  private let parentAttrs: MapNodeAttributes
  var items: [MapNodeAttributes]
  var reloadCount = 0
  var parentAttributesCount = 0
  var itemCounts: [String: Int] = [:]
  var nextReloadChanged = false
  var headerTitle: String
  var isEmpty: Bool { items.isEmpty }
  var isSearching: Bool { false }
  var title: String { isRoot ? "Downloaded" : "Slovenia" }

  init(attrs: MapNodeAttributes, isRoot: Bool) {
    items = [attrs]
    self.isRoot = isRoot
    parentAttrs = isRoot ? Storage.shared().attributesForRoot() : Storage.shared().attributes(forCountry: "Slovenia")
    headerTitle = "\(isRoot ? "Downloaded" : "Slovenia") (139 MB)"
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
  func title(for _: Int) -> String { headerTitle }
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
