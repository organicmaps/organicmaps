@testable import Organic_Maps__Debug_
import XCTest

typealias UbiquityIdentityToken = NSCoding & NSCopying & NSObjectProtocol

class iCloudDirectoryMonitorTests: XCTestCase {
  var cloudMonitor: iCloudDocumentsMonitor!
  var mockFileManager: FileManagerMock!
  var mockDelegate: UbiquitousDirectoryMonitorDelegateMock!
  var cloudContainerIdentifier: String = "iCloud.app.organicmaps.debug"

  override func setUp() {
    super.setUp()
    mockFileManager = FileManagerMock()
    mockDelegate = UbiquitousDirectoryMonitorDelegateMock()
    cloudMonitor = iCloudDocumentsMonitor(fileManager: mockFileManager, cloudContainerIdentifier: cloudContainerIdentifier, fileType: .kml)
    cloudMonitor.delegate = mockDelegate
  }

  override func tearDown() {
    cloudMonitor = nil
    mockFileManager = nil
    mockDelegate = nil
    super.tearDown()
  }

  func testInitialization() {
    XCTAssertNotNil(cloudMonitor)
    XCTAssertEqual(cloudMonitor.containerIdentifier, cloudContainerIdentifier)
  }

  func testCloudAvailability() {
    mockFileManager.stubUbiquityIdentityToken = NSString(string: "mockToken")
    XCTAssertTrue(cloudMonitor.isCloudAvailable())

    mockFileManager.stubUbiquityIdentityToken = nil
    XCTAssertFalse(cloudMonitor.isCloudAvailable())
  }

  func testStartThatIsNotStoppedMeanwhileCompletes() {
    let fileManager = FileManagerMock()
    let monitor = makeMonitor(with: fileManager)

    let started = expectation(description: "The start completes")
    monitor.start { result in
      guard case .success = result else { return XCTFail("The start must succeed, got \(result)") }
      started.fulfill()
    }
    wait(for: [started], timeout: 5)

    XCTAssertEqual(monitor.state, .started)
  }

  /// Asking iCloud where the directory is takes a while, and the synchronization can be switched off, fail or
  /// change the account meanwhile: the answer belongs to a start that nothing waits for anymore.
  func testStartThatIsStoppedMeanwhileStartsNothing() {
    let fileManager = FileManagerMock()
    fileManager.containerUrlLookup.enter()
    let monitor = makeMonitor(with: fileManager)

    let started = expectation(description: "The start completes")
    started.isInverted = true
    monitor.start { _ in started.fulfill() }
    XCTAssertEqual(monitor.state, .starting)

    monitor.stop()
    XCTAssertEqual(monitor.state, .stopped)
    fileManager.containerUrlLookup.leave()

    wait(for: [started], timeout: 1)
    XCTAssertEqual(monitor.state, .stopped)
  }

  func testCancelledLookupCannotCacheThePreviousAccountsDirectory() {
    let fileManager = FileManagerMock()
    let oldContainer = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    let newContainer = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    let lookupStarted = expectation(description: "The old account lookup starts")
    let releaseLookup = DispatchGroup()
    releaseLookup.enter()
    fileManager.containerUrlLookupHandler = {
      lookupStarted.fulfill()
      releaseLookup.wait()
      return oldContainer
    }
    let monitor = makeMonitor(with: fileManager)
    addTeardownBlock {
      try? FileManager.default.removeItem(at: oldContainer)
      try? FileManager.default.removeItem(at: newContainer)
    }
    let cancelled = expectation(description: "The cancelled start does not complete")
    cancelled.isInverted = true
    monitor.start { _ in cancelled.fulfill() }
    wait(for: [lookupStarted], timeout: 5)
    monitor.stop()
    releaseLookup.leave()
    wait(for: [cancelled], timeout: 1)

    fileManager.containerUrlLookupHandler = { newContainer }
    let started = expectation(description: "The new account starts")
    monitor.start { result in
      guard case .success(let url) = result else { return XCTFail("Unexpected result: \(result)") }
      XCTAssertEqual(url.path, newContainer.appendingPathComponent("Documents").path)
      started.fulfill()
    }
    wait(for: [started], timeout: 5)
  }

  // MARK: - Metadata observations

  func testItemWithoutUrlIsPresentButNotActionable() {
    let observation = CloudMetadataItem.observation(from: MetadataItemMock([NSMetadataItemFSNameKey: "file.kml"]))
    guard case .unusable(let fileName, let fileUrl, let missingAttributes) = observation else {
      return XCTFail("A named item without other attributes must be observed as unusable")
    }
    XCTAssertEqual(fileName, "file.kml")
    XCTAssertNil(fileUrl)
    XCTAssertTrue(missingAttributes.contains(NSMetadataItemURLKey))
  }

  func testItemWithoutNameIsIdentifiedByUrl() {
    let observation = CloudMetadataItem.observation(from: MetadataItemMock([
      NSMetadataItemURLKey: URL(fileURLWithPath: "/cloud/file.kml"),
    ]))
    guard case .unusable(let fileName, _, _) = observation else {
      return XCTFail("An item with a URL must be observed as unusable and not as unidentifiable")
    }
    XCTAssertEqual(fileName, "file.kml")
  }

  func testUnusableItemOutsideOfTheDirectoryDoesNotStandForTheFileInIt() {
    let directory = URL(fileURLWithPath: "/cloud")
    // A copy iCloud is moving to the trash: its attributes are already gone, but its URL is not the directory.
    let query = MetadataQueryMock([MetadataItemMock([
      NSMetadataItemFSNameKey: "file.kml",
      NSMetadataItemURLKey: URL(fileURLWithPath: "/cloud/.Trash/file.kml"),
    ])])

    let snapshot = iCloudDocumentsMonitor.snapshot(of: query, in: directory)
    XCTAssertTrue(snapshot.unavailableFileNames.isEmpty)
    XCTAssertTrue(snapshot.isComplete)
    guard case .absent = snapshot.state(of: "file.kml") else {
      return XCTFail("A file that is only in the trash is absent from the directory")
    }
  }

  func testUnusableItemInTheDirectoryProvesThatTheFileIsThere() {
    let directory = URL(fileURLWithPath: "/cloud")
    let query = MetadataQueryMock([MetadataItemMock([
      NSMetadataItemFSNameKey: "file.kml",
      NSMetadataItemURLKey: URL(fileURLWithPath: "/cloud/file.kml"),
    ])])

    let snapshot = iCloudDocumentsMonitor.snapshot(of: query, in: directory)
    XCTAssertEqual(snapshot.unavailableFileNames, ["file.kml"])
    guard case .unavailable = snapshot.state(of: "file.kml") else {
      return XCTFail("The file exists but cannot be used yet")
    }
  }

  func testItemWithoutNameAndUrlIsUnidentifiable() {
    let observation = CloudMetadataItem.observation(from: MetadataItemMock([:]))
    guard case .unidentifiable = observation else {
      return XCTFail("An item that cannot be identified must not be attributed to any file")
    }
  }

  /// iCloud reports a file and its trashed copy under the same name until the trashed one is indexed away.
  func testTheMostRecentFileWinsWhenTheSameNameIsObservedTwice() {
    let older = CloudMetadataItem.stub(fileName: "file.kml", lastModificationDate: 1)
    let newer = CloudMetadataItem.stub(fileName: "file.kml", lastModificationDate: 2)

    let snapshot = CloudSnapshot(items: [newer, older])
    XCTAssertEqual(snapshot.items, [newer])
    guard case .present(let item) = snapshot.state(of: "file.kml") else {
      return XCTFail("The file must be present in the snapshot")
    }
    XCTAssertEqual(item, newer)
  }

  func testCompleteItemIsActionable() {
    let observation = CloudMetadataItem.observation(from: MetadataItemMock([
      NSMetadataItemFSNameKey: "file.kml",
      NSMetadataItemURLKey: URL(fileURLWithPath: "/cloud/file.kml"),
      NSMetadataItemFSContentChangeDateKey: Date(timeIntervalSince1970: 100.7),
      NSMetadataItemFSSizeKey: NSNumber(value: 42),
      NSMetadataUbiquitousItemDownloadingStatusKey: NSMetadataUbiquitousItemDownloadingStatusCurrent,
    ]))
    guard case .actionable(let item) = observation else {
      return XCTFail("An item with all the required attributes must be actionable")
    }
    XCTAssertEqual(item.fileName, "file.kml")
    // Not truncated to a whole second: two changes within the same second would look like one.
    XCTAssertEqual(item.lastModificationDate, 100.7, accuracy: 0.000001)
    XCTAssertEqual(item.size, 42)
    XCTAssertTrue(item.isDownloaded)
    XCTAssertFalse(item.hasUnresolvedConflicts)
  }

  func testItemWithoutSizeIsPresentButNotActionable() {
    let observation = CloudMetadataItem.observation(from: MetadataItemMock([
      NSMetadataItemFSNameKey: "file.kml",
      NSMetadataItemURLKey: URL(fileURLWithPath: "/cloud/file.kml"),
      NSMetadataItemFSContentChangeDateKey: Date(timeIntervalSince1970: 100),
      NSMetadataUbiquitousItemDownloadingStatusKey: NSMetadataUbiquitousItemDownloadingStatusCurrent,
    ]))
    guard case .unusable(_, _, let missingAttributes) = observation else {
      return XCTFail("A missing size cannot form a reliable content identity")
    }
    XCTAssertTrue(missingAttributes.contains(NSMetadataItemFSSizeKey))
  }

  func testGatheringQueryCannotConfirmAbsence() {
    let query = MetadataQueryMock([])
    query.stubIsGathering = true
    let snapshot = iCloudDocumentsMonitor.snapshot(of: query, in: URL(fileURLWithPath: "/cloud"))

    XCTAssertFalse(snapshot.isComplete)
    guard case .unknown = snapshot.state(of: "file.kml") else {
      return XCTFail("Initial gathering has not observed the whole directory")
    }
  }

  /// A monitor with an available account and a container of its own.
  private func makeMonitor(with fileManager: FileManagerMock) -> iCloudDocumentsMonitor {
    let containerUrl = FileManager.default.temporaryDirectory.appendingPathComponent(UUID().uuidString)
    fileManager.stubUbiquityIdentityToken = NSString(string: "mockToken")
    fileManager.stubCloudDirectory = containerUrl
    let monitor = iCloudDocumentsMonitor(fileManager: fileManager,
                                         cloudContainerIdentifier: cloudContainerIdentifier,
                                         fileType: .kml)
    addTeardownBlock {
      monitor.stop()
      try? FileManager.default.removeItem(at: containerUrl)
    }
    return monitor
  }
}
