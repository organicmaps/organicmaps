@testable import Organic_Maps__Debug_
import XCTest

final class SynchronizedStateStoreTests: XCTestCase {
  func testHistoryCanBeRestoredAndClearedOnDisk() throws {
    let directory = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    try FileManager.default.createDirectory(at: directory, withIntermediateDirectories: true)
    defer { try? FileManager.default.removeItem(at: directory) }
    let fileManager = StateStoreFileManager(directory: directory)
    let storageUrl = directory.appendingPathComponent("iCloudSynchronizationState.json")
    let first = FileSynchronizedStateStore(fileManager: fileManager)
    let content = Fingerprint(hashing: Data("A".utf8))
    let state = SynchronizedFileState(fingerprint: content)
    let identity = try NSKeyedArchiver.archivedData(withRootObject: "account" as NSString, requiringSecureCoding: true)
    first.resetIfCloudIdentityChanged(identity)
    first.setState(state, for: "restored.kml")
    first.setState(state, for: "kept.kml")
    withExtendedLifetime(first) {
      waitForFiles(["restored.kml", "kept.kml"], at: storageUrl)
    }

    let restarted = FileSynchronizedStateStore(fileManager: fileManager)
    restarted.resetIfCloudIdentityChanged(identity)
    XCTAssertEqual(restarted.state(for: "restored.kml"), state)
    restarted.setState(nil, for: "restored.kml")
    waitForFiles(["kept.kml"], at: storageUrl)

    restarted.setState(state, for: "pending.kml")
    restarted.clearHistory()
    XCTAssertTrue(restarted.fileNames.isEmpty)
    XCTAssertTrue(FileSynchronizedStateStore(fileManager: fileManager).fileNames.isEmpty)
    // The queued save captures its store weakly.
    withExtendedLifetime(restarted) {
      waitForFiles([], at: storageUrl)
    }
  }

  private func waitForFiles(_ expected: Set<String>, at url: URL) {
    let saved = XCTNSPredicateExpectation(predicate: NSPredicate { _, _ in
      guard let data = try? Data(contentsOf: url),
            let json = try? JSONSerialization.jsonObject(with: data) as? [String: Any],
            let files = json["files"] as? [String: Any] else { return false }
      return Set(files.keys) == expected
    }, object: nil)
    let result = XCTWaiter.wait(for: [saved], timeout: 5)
    XCTAssertEqual(result, .completed, "Expected saved history for \(expected.sorted())")
  }
}

private final class StateStoreFileManager: FileManager {
  let directory: URL

  init(directory: URL) {
    self.directory = directory
    super.init()
  }

  override func urls(for _: FileManager.SearchPathDirectory, in _: FileManager.SearchPathDomainMask) -> [URL] {
    [directory]
  }
}
