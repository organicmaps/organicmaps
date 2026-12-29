@testable import Organic_Maps__Debug_
import XCTest

final class TrackRecordingManagerTests: XCTestCase {
  private var trackRecordingManager: TrackRecordingManager!

  private var mockTrackRecorder: MockTrackRecorder.Type!
  private var mockLocationService: MockLocationService.Type!
  private var mockActivityManager: MockTrackRecordingActivityManager!

  override func setUp() {
    super.setUp()
    mockTrackRecorder = MockTrackRecorder.self
    mockLocationService = MockLocationService.self
    mockActivityManager = MockTrackRecordingActivityManager()

    trackRecordingManager = TrackRecordingManager(
      trackRecorder: mockTrackRecorder,
      locationService: mockLocationService,
      activityManager: mockActivityManager
    )
  }

  override func tearDown() {
    trackRecordingManager = nil
    mockTrackRecorder.reset()
    mockLocationService.reset()
    mockActivityManager = nil
    super.tearDown()
  }

  func test_GivenInitialSetup_WhenLocationEnabled_ThenStateIsInactive() {
    mockLocationService.locationIsProhibited = false
    mockTrackRecorder.trackRecordingIsEnabled = false

    trackRecordingManager.setup()
    XCTAssertTrue(trackRecordingManager.recordingState == .inactive)
  }

  func test_GivenInitialSetup_WhenLocationDisabled_ThenShouldHandleErrorAndIncativeState() {
    mockLocationService.locationIsProhibited = true

    trackRecordingManager.setup()

    XCTAssertTrue(mockLocationService.checkLocationStatusCalled)
    XCTAssertTrue(trackRecordingManager.recordingState == .inactive)
  }

  func test_GivenStartRecording_WhenLocationEnabled_ThenSuccess() {
    mockLocationService.locationIsProhibited = false
    mockTrackRecorder.trackRecordingIsEnabled = false

    trackRecordingManager.start()

    XCTAssertTrue(mockTrackRecorder.startTrackRecordingCalled)
    XCTAssertTrue(mockActivityManager.startCalled)
    XCTAssertTrue(trackRecordingManager.recordingState == .active)
  }

  func testPauseIgnoresDelayedGPSAndBeginsOneNewSegmentOnResume() {
    trackRecordingManager.start()
    trackRecordingManager.togglePause()
    let duringPause = Date()
    XCTAssertTrue(trackRecordingManager.isPaused)
    XCTAssertTrue(trackRecordingManager.isActive())
    XCTAssertFalse(trackRecordingManager.shouldRecordLocation(at: duringPause))
    XCTAssertFalse(mockTrackRecorder.discardTrackRecordingCalled)
    XCTAssertFalse(mockTrackRecorder.saveTrackRecordingCalled)

    trackRecordingManager.togglePause()
    XCTAssertFalse(trackRecordingManager.isPaused)
    XCTAssertFalse(trackRecordingManager.shouldRecordLocation(at: duringPause))
    XCTAssertTrue(trackRecordingManager.shouldRecordLocation(at: Date()))
    XCTAssertTrue(trackRecordingManager.consumeSegmentStart())
    XCTAssertFalse(trackRecordingManager.consumeSegmentStart())
  }

  func testPausedSessionSurvivesRelaunchAndDoesNotLeakIntoNextRecording() {
    let key = UUID().uuidString
    let defaults = UserDefaults(suiteName: key)!
    defer { defaults.removePersistentDomain(forName: key) }
    func manager() -> TrackRecordingManager {
      TrackRecordingManager(trackRecorder: mockTrackRecorder, locationService: mockLocationService,
                            activityManager: mockActivityManager, defaults: defaults)
    }
    var recording = manager()
    recording.start()
    recording.togglePause()
    recording = manager()
    recording.setup()
    XCTAssertTrue(recording.isPaused)
    recording.discard()
    recording.start()
    XCTAssertFalse(recording.isPaused)
    XCTAssertFalse(recording.consumeSegmentStart())
  }

  func test_GivenStartRecording_WhenLocationDisabled_ThenShouldFail() {
    mockLocationService.locationIsProhibited = true
    let expectation = expectation(description: "Location is prohibited")
    trackRecordingManager.start { result in
      switch result {
      case .success:
        XCTFail("Should not succeed")
      case .failure(let error):
        switch error {
        case LocationError.locationIsProhibited:
          expectation.fulfill()
        default:
          XCTFail("Unexpected error: \(error)")
        }
      }
    }
    wait(for: [expectation], timeout: 1.0)
    XCTAssertFalse(mockTrackRecorder.startTrackRecordingCalled)
    XCTAssertTrue(trackRecordingManager.recordingState == .inactive)
  }

  func test_GivenStopRecording_WhenLocationEnabled_ThenSuccess() {
    mockTrackRecorder.trackRecordingIsEnabled = true
    mockTrackRecorder.saveResult = true

    var completed = false
    trackRecordingManager.stopAndSave(withName: "Test Track") { result in
      switch result {
      case .success:
        completed = true
      case .trackIsEmpty:
        XCTFail("Track should not be empty")
      }
    }
    XCTAssertTrue(completed)
    XCTAssertTrue(mockTrackRecorder.saveTrackRecordingCalled)
    XCTAssertFalse(mockTrackRecorder.discardTrackRecordingCalled)
    XCTAssertTrue(mockActivityManager.stopCalled)
    XCTAssertTrue(trackRecordingManager.recordingState == .inactive)
  }

  func test_GivenStopRecording_WhenTrackIsEmpty_ThenShouldFail() {
    mockTrackRecorder.trackRecordingIsEnabled = true
    mockTrackRecorder.saveResult = false
    let expectation = expectation(description: "Track recording should be empty")
    trackRecordingManager.stopAndSave(withName: "Test Track") { result in
      switch result {
      case .success:
        XCTFail("Should not succeed")
      case .trackIsEmpty:
        expectation.fulfill()
      }
    }
    wait(for: [expectation], timeout: 1.0)
    XCTAssertTrue(mockTrackRecorder.saveTrackRecordingCalled)
    XCTAssertFalse(mockTrackRecorder.discardTrackRecordingCalled)
    XCTAssertTrue(trackRecordingManager.recordingState == .inactive)
  }

  func test_GivenActiveRecording_WhenDiscarded_ThenClearsRecording() {
    mockTrackRecorder.trackRecordingIsEnabled = true

    trackRecordingManager.discard()

    XCTAssertTrue(mockTrackRecorder.discardTrackRecordingCalled)
    XCTAssertFalse(mockTrackRecorder.saveTrackRecordingCalled)
    XCTAssertTrue(mockActivityManager.stopCalled)
    XCTAssertTrue(trackRecordingManager.recordingState == .inactive)
  }

  func test_GivenElevationInfoIsUnavailable_WhenGetTrackRecordingElevationProfileData_ThenReturnsNil() {
    mockTrackRecorder.trackRecordingElevationProfileData = nil

    XCTAssertNil(trackRecordingManager.trackRecordingElevationProfileData)
  }

  func test_GivenElevationInfoIsAvailable_WhenGetTrackRecordingElevationProfileData_ThenReturnsData() {
    let elevationProfileData = ElevationProfileData()
    mockTrackRecorder.trackRecordingElevationProfileData = elevationProfileData

    XCTAssertTrue(trackRecordingManager.trackRecordingElevationProfileData === elevationProfileData)
  }
}

// MARK: - Mock Classes

final class MockTrackRecorder: TrackRecorder {
  static var trackRecordingIsEnabled = false
  static var saveResult = false
  static var startTrackRecordingCalled = false
  static var discardTrackRecordingCalled = false
  static var saveTrackRecordingCalled = false
  static var onSave: (() -> Void)?
  static var trackRecordingElevationProfileData: ElevationProfileData?

  static func reset() {
    trackRecordingIsEnabled = false
    saveResult = false
    startTrackRecordingCalled = false
    discardTrackRecordingCalled = false
    saveTrackRecordingCalled = false
    onSave = nil
    trackRecordingElevationProfileData = nil
  }

  static func isTrackRecordingEnabled() -> Bool {
    trackRecordingIsEnabled
  }

  static func startTrackRecording() {
    startTrackRecordingCalled = true
    trackRecordingIsEnabled = true
  }

  static func discardTrackRecording() {
    discardTrackRecordingCalled = true
    trackRecordingIsEnabled = false
  }

  static func saveTrackRecording(withName _: String) -> Bool {
    saveTrackRecordingCalled = true
    trackRecordingIsEnabled = false
    onSave?()
    return saveResult
  }

  static func setTrackRecordingUpdateHandler(_: ((TrackInfo) -> Void)?) {}

  static func trackRecordingElevationInfo() -> ElevationProfileData? {
    trackRecordingElevationProfileData
  }
}

final class MockLocationService: LocationService {
  static var locationIsProhibited = false
  static var checkLocationStatusCalled = false

  static func reset() {
    locationIsProhibited = false
    checkLocationStatusCalled = false
  }

  static func isLocationProhibited() -> Bool {
    locationIsProhibited
  }

  static func checkLocationStatus() {
    checkLocationStatusCalled = true
  }
}

final class MockTrackRecordingActivityManager: TrackRecordingActivityManager {
  var startCalled = false
  var stopCalled = false

  func start(with _: TrackInfo) throws {
    startCalled = true
  }

  func stop() {
    stopCalled = true
  }

  func update(_: TrackInfo) {}
}
