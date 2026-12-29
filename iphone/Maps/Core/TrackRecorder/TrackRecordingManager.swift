enum LocationError: Error {
  case locationIsProhibited
}

enum StartTrackRecordingResult {
  case success
  case failure(Error)
}

enum StopTrackRecordingResult {
  case success
  case trackIsEmpty
}

@objc
protocol TrackRecordingObservable: AnyObject {
  var recordingState: TrackRecordingState { get }
  var trackRecordingInfo: TrackInfo { get }
  var trackRecordingElevationProfileData: ElevationProfileData? { get }

  func addObserver(_ observer: AnyObject, recordingIsActiveDidChangeHandler: @escaping TrackRecordingStateHandler)
  func removeObserver(_ observer: AnyObject)
  func contains(_ observer: AnyObject) -> Bool
}

/// A handler type for extracting elevation profile data on demand.
typealias ElevationProfileDataExtractionHandler = () -> ElevationProfileData?

/// A callback type that notifies observers about track recording state changes.
/// - Parameters:
///   - state: The current recording state.
///   - info: The current track recording info.
///   - elevationProfileExtractor: A closure to fetch elevation profile data lazily.
typealias TrackRecordingStateHandler = (TrackRecordingState, TrackInfo, ElevationProfileDataExtractionHandler) -> Void

@objcMembers
final class TrackRecordingManager: NSObject {
  fileprivate struct Observation {
    weak var observer: AnyObject?
    var recordingStateDidChangeHandler: TrackRecordingStateHandler?
  }

  static let shared: TrackRecordingManager = {
    let trackRecorder = FrameworkHelper.self
    let locationManager = LocationManager.self
    var activityManager: TrackRecordingActivityManager? = nil
#if canImport(ActivityKit)
    if #available(iOS 16.2, *), !ProcessInfo.processInfo.isiOSAppOnMac {
      activityManager = TrackRecordingLiveActivityManager.shared
    }
#endif
    return TrackRecordingManager(trackRecorder: trackRecorder,
                                 locationService: locationManager,
                                 activityManager: activityManager,
                                 defaults: .standard)
  }()

  /// The tracker stays enabled while paused. Its last accepted points, navigation and map GPS
  /// all survive closing the sheet, a background transition or relaunch.
  private struct Session: Codable {
    var elapsed: TimeInterval = 0
    var started: Date? = Date()
    var nextSegment = false

    var activeTime: TimeInterval {
      elapsed + max(0, -(started?.timeIntervalSinceNow ?? 0))
    }
  }

  private static let sessionKey = "DirtRoam.recordingSession"
  private let defaults: UserDefaults?
  private var session: Session? {
    didSet {
      let data = session.flatMap { try? JSONEncoder().encode($0) }
      defaults?.set(data, forKey: Self.sessionKey)
    }
  }

  private let trackRecorder: TrackRecorder.Type
  private var locationService: LocationService.Type
  private var activityManager: TrackRecordingActivityManager?
  private var observations: [Observation] = []
  private(set) var trackRecordingInfo: TrackInfo = .empty()

  var trackRecordingElevationProfileData: ElevationProfileData? {
    trackRecorder.trackRecordingElevationInfo()
  }

  var recordingState: TrackRecordingState {
    trackRecorder.isTrackRecordingEnabled() ? .active : .inactive
  }

  init(trackRecorder: TrackRecorder.Type,
       locationService: LocationService.Type,
       activityManager: TrackRecordingActivityManager?,
       defaults: UserDefaults? = nil) {
    self.defaults = defaults
    if let data = defaults?.data(forKey: Self.sessionKey) {
      session = try? JSONDecoder().decode(Session.self, from: data)
    }
    self.trackRecorder = trackRecorder
    self.locationService = locationService
    self.activityManager = activityManager
    super.init()
    subscribeOnTheAppLifecycleEvents()
  }

  // MARK: - Public methods

  func setup() {
    do {
      try checkIsLocationEnabled()
      switch recordingState {
      case .inactive:
        session = nil
      case .active:
        subscribeOnTrackRecordingProgressUpdates()
      }
    } catch {
      handleError(error)
    }
  }

  func isActive() -> Bool {
    recordingState == .active
  }

  var isPaused: Bool { session != nil && session?.started == nil }

  var elapsedText: String {
    guard let session else { return trackRecordingInfo.duration }
    let seconds = Int(session.activeTime)
    return String(format: "%02d:%02d:%02d", seconds / 3600, seconds / 60 % 60, seconds % 60)
  }

  func togglePause() {
    guard isActive() else { return }
    var current = session ?? Session()
    if isPaused {
      current.started = Date()
      current.nextSegment = true
      try? activityManager?.start(with: trackRecordingInfo)
    } else {
      current.elapsed = current.activeTime
      current.started = nil
      activityManager?.stop()
    }
    session = current
    notifyObservers()
  }

  // Core Location can deliver an entire batch after resuming. Exclude fixes taken during the pause.
  @objc(shouldRecordLocationAt:)
  func shouldRecordLocation(at timestamp: Date) -> Bool {
    guard let session else { return true }
    guard let started = session.started else { return false }
    return timestamp >= started
  }

  func consumeSegmentStart() -> Bool {
    guard session?.nextSegment == true else { return false }
    session?.nextSegment = false
    return true
  }

  func start() {
    start(completion: nil)
  }

  func start(completion: ((StartTrackRecordingResult) -> Void)? = nil) {
    do {
      switch recordingState {
      case .inactive:
        try checkIsLocationEnabled()
        subscribeOnTrackRecordingProgressUpdates()
        session = Session()
        trackRecorder.startTrackRecording()
        notifyObservers()
        do {
          try activityManager?.start(with: trackRecordingInfo)
        } catch {
          LOG(.warning, "Failed to start activity manager")
          handleError(error)
        }
      case .active:
        break
      }
      completion?(.success)
    } catch {
      handleError(error)
      completion?(.failure(error))
    }
  }

  func stopAndSave(withName name: String = "", completion: ((StopTrackRecordingResult) -> Void)? = nil) {
    unsubscribeFromTrackRecordingProgressUpdates()
    session = nil
    trackRecordingInfo = .empty()
    activityManager?.stop()
    let saved = trackRecorder.saveTrackRecording(withName: name)
    notifyObservers()

    guard saved else {
      Toast.show(withText: L("track_recording_toast_nothing_to_save"))
      completion?(.trackIsEmpty)
      return
    }

    completion?(.success)
  }

  func discard() {
    unsubscribeFromTrackRecordingProgressUpdates()
    trackRecorder.discardTrackRecording()
    session = nil
    trackRecordingInfo = .empty()
    activityManager?.stop()
    notifyObservers()
  }

  // MARK: - Private methods

  private func subscribeOnTheAppLifecycleEvents() {
    NotificationCenter.default.addObserver(self,
                                           selector: #selector(notifyObservers),
                                           name: UIApplication.didBecomeActiveNotification,
                                           object: nil)
  }

  private func checkIsLocationEnabled() throws {
    if locationService.isLocationProhibited() {
      throw LocationError.locationIsProhibited
    }
  }

  private func subscribeOnTrackRecordingProgressUpdates() {
    trackRecorder.setTrackRecordingUpdateHandler { [weak self] info in
      guard let self else { return }
      self.trackRecordingInfo = info
      self.notifyObservers()
      if !self.isPaused { self.activityManager?.update(info) }
    }
  }

  private func unsubscribeFromTrackRecordingProgressUpdates() {
    trackRecorder.setTrackRecordingUpdateHandler(nil)
  }

  private func handleError(_ error: Error) {
    switch error {
    case LocationError.locationIsProhibited:
      // Show alert to enable location
      locationService.checkLocationStatus()
    default:
      LOG(.error, error.localizedDescription)
    }
  }
}

// MARK: - TrackRecordingObserver

extension TrackRecordingManager: TrackRecordingObservable {
  @objc
  func addObserver(_ observer: AnyObject, recordingIsActiveDidChangeHandler: @escaping TrackRecordingStateHandler) {
    guard !observations.contains(where: { $0.observer === observer }) else { return }
    let observation = Observation(observer: observer, recordingStateDidChangeHandler: recordingIsActiveDidChangeHandler)
    observations.append(observation)
    recordingIsActiveDidChangeHandler(recordingState, trackRecordingInfo) {
      self.trackRecordingElevationProfileData
    }
  }

  @objc
  func removeObserver(_ observer: AnyObject) {
    observations.removeAll { $0.observer === observer }
  }

  @objc
  func contains(_ observer: AnyObject) -> Bool {
    observations.contains { $0.observer === observer }
  }

  @objc
  private func notifyObservers() {
    observations.removeAll { $0.observer == nil }
    for observation in observations {
      observation.recordingStateDidChangeHandler?(recordingState, trackRecordingInfo) { self.trackRecordingElevationProfileData }
    }
  }
}
