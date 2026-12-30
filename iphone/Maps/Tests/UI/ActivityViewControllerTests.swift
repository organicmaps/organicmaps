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

  @MainActor
  func testTrackSharesOnlyTheFileWithTheTrackNameAsSubject() throws {
    let cases: [(String, String?, String)] = [("ABC.gpx", "A/B/C", "A/B/C"), ("Tracé.geojson", nil, "Tracé")]
    for (filename, name, subject) in cases {
      let url = FileManager.default.temporaryDirectory.appendingPathComponent(filename)
      let sheet = ShareSheet.share(for: url, type: .track, displayName: name, completionHandler: nil)

      XCTAssertEqual(sheet.items.count, 1)
      let file = try XCTUnwrap(sheet.items.first as? UIActivityItemSource)
      XCTAssertEqual(file.activityViewController(sheet, itemForActivityType: .airDrop) as? URL, url)
      XCTAssertEqual(file.activityViewController?(sheet, subjectForActivityType: .mail), subject)
    }
  }

  @MainActor
  func testBackupKeepsItsMessageAndFilenameSubject() throws {
    let url = FileManager.default.temporaryDirectory.appendingPathComponent("Bookmarks.kmz")
    let sheet = ShareSheet.share(for: url, type: .bookmarks, displayName: nil, completionHandler: nil)

    XCTAssertEqual(sheet.items.count, 2)
    XCTAssertEqual(sheet.items.last as? String, L("share_bookmarks_email_body"))
    let file = try XCTUnwrap(sheet.items.first as? UIActivityItemSource)
    XCTAssertEqual(file.activityViewController?(sheet, subjectForActivityType: .mail), "Bookmarks")
  }
}
