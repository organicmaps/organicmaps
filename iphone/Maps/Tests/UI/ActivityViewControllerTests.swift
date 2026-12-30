@testable import Organic_Maps__Debug_
import XCTest

final class ActivityViewControllerTests: XCTestCase {
  private final class ShareSheet: ActivityViewController {
    let items: [Any]

    override init(activityItems: [Any], applicationActivities: [UIActivity]?) {
      items = activityItems
      super.init(activityItems: activityItems, applicationActivities: applicationActivities)
    }
  }

  private var group: MWMMarkGroupID!

  override func setUpWithError() throws {
    try super.setUpWithError()
    group = try importCategory(placemark: "<name>A/B/C</name><LineString><coordinates>19,0 19.001,0</coordinates></LineString>")
  }

  @MainActor
  func testTrackSharesOnlyTheFileWithTheTrackNameAsSubject() async throws {
    let manager = BookmarksManager.shared()
    let trackId = try XCTUnwrap(manager.trackIds(forCategory: group).first).uint64Value
    var (_, export) = await manager.shareTrack(trackId, fileType: .gpx)
    let sheet = try ShareSheet.share(for: XCTUnwrap(export), displayName: "A/B/C")
    export = nil

    XCTAssertEqual(sheet.items.count, 1)
    let file = try XCTUnwrap(sheet.items.first as? UIActivityItemSource)
    let url = try XCTUnwrap(file.activityViewController(sheet, itemForActivityType: .airDrop) as? URL)
    XCTAssertTrue(FileManager.default.fileExists(atPath: url.path))
    XCTAssertEqual(url.lastPathComponent, "ABC.gpx")
    XCTAssertEqual(file.activityViewController?(sheet, subjectForActivityType: .mail), "A/B/C")
  }

  @MainActor
  func testBackupKeepsItsMessageAndFilenameSubject() async throws {
    let (_, export) = await BookmarksManager.shared().shareAllCategories()
    let backup = try XCTUnwrap(export)
    let sheet = ShareSheet.share(for: backup, displayName: nil)

    XCTAssertEqual(sheet.items.count, 2)
    XCTAssertEqual(sheet.items.last as? String, L("share_bookmarks_email_body"))
    let item = try XCTUnwrap(sheet.items.first as? UIActivityItemSource)
    let subject = try XCTUnwrap(item.activityViewController?(sheet, subjectForActivityType: .mail))
    XCTAssertTrue(subject.hasPrefix("OrganicMapsBackup_"))
    XCTAssertEqual(backup.fileURL.lastPathComponent, "\(subject).kmz")

    let directory = backup.fileURL.deletingLastPathComponent()
    XCTAssertEqual(try FileManager.default.contentsOfDirectory(atPath: directory.path), [backup.fileURL.lastPathComponent])
  }
}
