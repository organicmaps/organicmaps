enum WritingResult {
  case success
  /// The fingerprint is computed from the staged copy that was installed, rather than from a snapshot of its source.
  case written(Fingerprint)
  /// Nothing was written because what the operation assumed is not true anymore. It is not a failure and not a
  /// success either: the file is reconciled again from what is observed next.
  case skipped(String)
  /// The written files have to be loaded by the app. There are two of them when the local version was preserved
  /// under a new name before it was replaced.
  case reloadCategoriesAtURLs([URL], source: StagedSynchronizationFile)
  /// Deletions are only requested by the writer: they are destructive and are authorized against the latest
  /// observations, on the queue where the synchronization state lives.
  case deleteCategory(atURL: URL)
  /// The expected content is verified once more, right before the file leaves the synchronized directory.
  case trashCloudItem(atURL: URL, expecting: Fingerprint)
  case failure(Error)
}

typealias WritingResultCompletionHandler = (WritingResult) -> Void

private let kBookmarksDirectoryName = "bookmarks"
private let kICloudSynchronizationDidChangeEnabledStateNotificationName = "iCloudSynchronizationDidChangeEnabledStateNotification"

final class SynchronizationManagerState: NSObject {
  let isAvailable: Bool
  let isOn: Bool
  let error: NSError?

  init(isAvailable: Bool, isOn: Bool, error: NSError?) {
    self.isAvailable = isAvailable
    self.isOn = isOn
    self.error = error
  }
}

@objcMembers
final class iCloudSynchronizaionManager: NSObject {
  fileprivate struct Observation {
    weak var observer: AnyObject?
    var onSynchronizationStateDidChangeHandler: ((SynchronizationManagerState) -> Void)?
  }

  let fileManager: FileManager
  private let localDirectoryMonitor: LocalDirectoryMonitor
  private let cloudDirectoryMonitor: CloudDirectoryMonitor
  private let settings: Settings.Type
  private let bookmarksManager: BookmarksManager
  private let stateResolver: SynchronizationStateResolver
  private let stateStore: SynchronizedStateStore
  private let fingerprintProvider: FingerprintProvider
  private let clock: ActiveSynchronizationClock
  private let presentFailureAlert: () -> Void
  private var fileWriter: SynchronizationFileWriter?
  private var confirmationTimer: Timer?
  /// Numbers the synchronizations: stopping ends the current one. A write outlives the session that requested
  /// it, and what its result means for the state is only acted on while that session runs: stopping resets the
  /// state, and what is built after it -- from other observations, of another iCloud account after a switch --
  /// knows nothing of that write, so accepting the result would confirm a write that has not happened.
  private var session = 0
  private var observers = [ObjectIdentifier: iCloudSynchronizaionManager.Observation]()
  private var hasPresentedFailureAlert = false
  private var synchronizationError: Error? {
    didSet { notifyObserversOnSynchronizationError(synchronizationError) }
  }

  static let shared: iCloudSynchronizaionManager = {
    let fileManager = FileManager.default
    let fileType = FileType.kml
    let cloudDirectoryMonitor = iCloudDocumentsMonitor(fileManager: fileManager, fileType: fileType)
    let stateStore = FileSynchronizedStateStore()
    let clock = ActiveSynchronizationClock()
    let fingerprintProvider = FileContentFingerprintProvider()
    let stateResolver = iCloudSynchronizationStateResolver(store: stateStore,
                                                           fingerprintProvider: fingerprintProvider,
                                                           clock: clock)
    do {
      let localDirectoryMonitor = try FileSystemDispatchSourceMonitor(fileManager: fileManager, directory: fileManager.bookmarksDirectoryUrl, fileType: fileType)
      return iCloudSynchronizaionManager(fileManager: fileManager,
                                         settings: Settings.self,
                                         bookmarksManager: BookmarksManager.shared(),
                                         cloudDirectoryMonitor: cloudDirectoryMonitor,
                                         localDirectoryMonitor: localDirectoryMonitor,
                                         stateResolver: stateResolver,
                                         stateStore: stateStore,
                                         fingerprintProvider: fingerprintProvider,
                                         clock: clock)
    } catch {
      fatalError("Failed to create shared iCloud storage manager with error: \(error)")
    }
  }()

  // MARK: - Initialization

  init(fileManager: FileManager,
       settings: Settings.Type,
       bookmarksManager: BookmarksManager,
       cloudDirectoryMonitor: CloudDirectoryMonitor,
       localDirectoryMonitor: LocalDirectoryMonitor,
       stateResolver: SynchronizationStateResolver,
       stateStore: SynchronizedStateStore,
       fingerprintProvider: FingerprintProvider,
       clock: ActiveSynchronizationClock,
       presentFailureAlert: @escaping () -> Void = {
         MWMAlertViewController.activeAlert().presentBugReportAlert(withTitle: L("icloud_synchronization_error_alert_title"))
       }) {
    self.fileManager = fileManager
    self.settings = settings
    self.bookmarksManager = bookmarksManager
    self.cloudDirectoryMonitor = cloudDirectoryMonitor
    self.localDirectoryMonitor = localDirectoryMonitor
    self.stateResolver = stateResolver
    self.stateStore = stateStore
    self.fingerprintProvider = fingerprintProvider
    self.clock = clock
    self.presentFailureAlert = presentFailureAlert
    super.init()
  }

  // MARK: - Public

  func start() {
    subscribeToSettingsNotifications()
    subscribeToApplicationLifecycleNotifications()
    subscribeToCloudIdentityNotifications()
    cloudDirectoryMonitor.delegate = self
    localDirectoryMonitor.delegate = self
    // The directories did not change, but what is known about their content did -- a file was read in the
    // background, or one that could not be read is worth trying again -- so they are reconciled again.
    fingerprintProvider.onContentsMayBeKnown = { [weak self] in
      guard let self, cloudDirectoryMonitor.state == .started, localDirectoryMonitor.state == .started else { return }
      processEvents(stateResolver.resolveEvent(.didUpdateKnownContents))
    }
  }

  func updateSynchronizationError(_ error: Error?) {
    guard (synchronizationError as NSError?) != (error as NSError?) else { return }
    if let error {
      LOG(.warning, "Synchronization Warning: \(error.localizedDescription)")
    }
    synchronizationError = error
  }
}

// MARK: - Private

private extension iCloudSynchronizaionManager {
  // MARK: - Synchronization Lifecycle

  func startSynchronization() {
    switch cloudDirectoryMonitor.state {
    case .starting, .started, .paused:
      resumeSynchronization()
    case .stopped:
      /* Files of another iCloud account have nothing in common with the previously synchronized ones. A missing
       token means the account is unknown, not that it is another one -- signed out, iCloud Drive off, container
       not ready yet -- and forgetting the history then would keep both versions of every file that differs. */
      if let cloudIdentity = cloudDirectoryMonitor.cloudIdentity {
        stateStore.resetIfCloudIdentityChanged(cloudIdentity)
      }
      clock.resume()
      cloudDirectoryMonitor.start { [weak self] result in
        guard let self else { return }
        switch result {
        case .failure(let error):
          self.processError(error)
        case .success(let cloudDirectoryUrl):
          self.localDirectoryMonitor.start { result in
            switch result {
            case .failure(let error):
              self.processError(error)
            case .success(let localDirectoryUrl):
              LOG(.info, "Start synchronization")
              self.fileWriter = SynchronizationFileWriter(fileManager: self.fileManager,
                                                          localDirectoryUrl: localDirectoryUrl,
                                                          cloudDirectoryUrl: cloudDirectoryUrl)
              // A container lookup can finish after the app entered the background.
              if !self.clock.isRunning {
                self.pauseSynchronization()
              }
            }
          }
        }
      }
    }
  }

  /** Synchronization can be stopped by a runtime error, but the user's preference is only changed by the user:
   turning it off silently would leave the app unsynchronized until someone notices. */
  func stopSynchronization(withError error: Error? = nil) {
    LOG(.info, "Stop synchronization")
    localDirectoryMonitor.stop()
    cloudDirectoryMonitor.stop()
    cancelConfirmation()
    clock.pause()
    session += 1
    fileWriter = nil
    stateResolver.resetState()
    fingerprintProvider.reset()
    // Observers are told in both cases: an error that stopped the engine, or that nothing is wrong anymore.
    synchronizationError = error

    guard error != nil, !hasPresentedFailureAlert else { return }
    hasPresentedFailureAlert = true
    presentFailureAlert()
  }

  func pauseSynchronization() {
    LOG(.info, "Pause synchronization")
    localDirectoryMonitor.pause()
    cloudDirectoryMonitor.pause()
    cancelConfirmation()
    clock.pause()
  }

  func resumeSynchronization() {
    LOG(.info, "Resume synchronization")
    localDirectoryMonitor.resume()
    cloudDirectoryMonitor.resume()
    clock.resume()
    // Nothing was observed while the app was in the background: everything must be observed anew.
    refreshContents()
    // A fingerprint may have completed while paused, when its callback could not reconcile these files.
    if cloudDirectoryMonitor.state == .started, localDirectoryMonitor.state == .started {
      processEvents(stateResolver.resolveEvent(.didUpdateKnownContents))
    }
  }

  /// Asks both directories to publish their content again. A file that stays missing is not reported by iCloud,
  /// so a fresh look is the only way to confirm that it is really gone.
  func refreshContents() {
    localDirectoryMonitor.refresh()
    cloudDirectoryMonitor.refresh()
  }

  func scheduleConfirmation() {
    guard confirmationTimer == nil else { return }
    confirmationTimer = Timer.scheduledTimer(withTimeInterval: iCloudSynchronizationStateResolver.Constants.absenceConfirmationInterval, repeats: false) { [weak self] _ in
      self?.confirmationTimer = nil
      self?.refreshContents()
    }
  }

  func cancelConfirmation() {
    confirmationTimer?.invalidate()
    confirmationTimer = nil
  }

  // MARK: - App Lifecycle

  func subscribeToApplicationLifecycleNotifications() {
    NotificationCenter.default.addObserver(self, selector: #selector(appWillEnterForeground), name: UIApplication.didBecomeActiveNotification, object: nil)
    NotificationCenter.default.addObserver(self, selector: #selector(appDidEnterBackground), name: UIApplication.didEnterBackgroundNotification, object: nil)
  }

  func unsubscribeFromApplicationLifecycleNotifications() {
    NotificationCenter.default.removeObserver(self, name: UIApplication.didBecomeActiveNotification, object: nil)
    NotificationCenter.default.removeObserver(self, name: UIApplication.didEnterBackgroundNotification, object: nil)
  }

  func subscribeToSettingsNotifications() {
    NotificationCenter.default.addObserver(self, selector: #selector(didChangeEnabledState), name: NSNotification.iCloudSynchronizationDidChangeEnabledState, object: nil)
  }

  func subscribeToCloudIdentityNotifications() {
    NotificationCenter.default.addObserver(self, selector: #selector(didChangeCloudIdentity), name: .NSUbiquityIdentityDidChange, object: nil)
  }

  /// The user signed in or out while the app was running: everything observed so far, and everything that was
  /// synchronized, belongs to the previous account. Starting again resets it once the new account is known.
  @objc func didChangeCloudIdentity() {
    LOG(.info, "The iCloud identity has changed")
    stopSynchronization()
    guard settings.iCLoudSynchronizationEnabled() else { return }
    startSynchronization()
  }

  @objc func appWillEnterForeground() {
    guard settings.iCLoudSynchronizationEnabled() else { return }
    startSynchronization()
  }

  @objc func appDidEnterBackground() {
    guard settings.iCLoudSynchronizationEnabled() else { return }
    pauseSynchronization()
  }

  @objc func didChangeEnabledState() {
    if settings.iCLoudSynchronizationEnabled() {
      startSynchronization()
    } else {
      stopSynchronization()
      // Absence observed after a manual restart is not evidence of deletion.
      stateStore.clearHistory()
    }
  }
}

// MARK: - iCloudStorageManger + LocalDirectoryMonitorDelegate

extension iCloudSynchronizaionManager: LocalDirectoryMonitorDelegate {
  func didReceiveLocalSnapshot(_ snapshot: LocalSnapshot) {
    processEvents(stateResolver.resolveEvent(.didUpdateLocalContents(snapshot)))
  }

  func didReceiveLocalMonitorError(_ error: Error) {
    processError(error)
  }
}

// MARK: - iCloudStorageManger + CloudDirectoryMonitorDelegate

extension iCloudSynchronizaionManager: CloudDirectoryMonitorDelegate {
  func didReceiveCloudSnapshot(_ snapshot: CloudSnapshot) {
    // Missing attributes do not prove that an item error has cleared.
    if let error = snapshot.synchronizationError {
      updateSynchronizationError(error)
    } else if snapshot.isComplete, snapshot.unavailableFileNames.isEmpty {
      updateSynchronizationError(nil)
    }
    processEvents(stateResolver.resolveEvent(.didUpdateCloudContents(snapshot)))
  }

  func didReceiveCloudMonitorError(_ error: Error) {
    processError(error)
  }
}

// MARK: - Private methods

private extension iCloudSynchronizaionManager {
  func processEvents(_ events: [OutgoingSynchronizationEvent]) {
    for event in events {
      guard let fileWriter else {
        // Synchronization was stopped: nothing should wait for a write that will not happen.
        stateResolver.resolveEvent(.didFailWriting(event))
        continue
      }
      var localFileUpdate: BookmarkFileUpdate?
      switch event {
      case .createLocalItem, .updateLocalItem:
        let path = localDirectoryMonitor.directory.appendingPathComponent(event.fileName).path
        guard let update = bookmarksManager.beginFileUpdate(atPath: path) else {
          stateResolver.resolveEvent(.didFailWriting(event))
          // A load need not change the directory, so it cannot be relied on to retry this transfer.
          scheduleConfirmation()
          continue
        }
        localFileUpdate = update
      default:
        break
      }
      fileWriter.processEvent(event, localFileUpdate: localFileUpdate,
                              completion: writingResultHandler(for: event, localFileUpdate: localFileUpdate))
    }
    if stateResolver.hasPendingConfirmations {
      scheduleConfirmation()
    }
  }

  /// A deletion crosses the queues before it is performed, so what it was decided from is checked once more
  /// against the latest observations: the file that is missing is still missing, by the same confirmed absence,
  /// and no write has been recorded for it since.
  func authorizesDeletion(_ event: OutgoingSynchronizationEvent) -> Bool {
    guard stateResolver.authorizes(event) else {
      LOG(.info, "Skip the outdated deletion: \(event)")
      stateResolver.resolveEvent(.didFailWriting(event))
      return false
    }
    return true
  }

  func writingResultHandler(for event: OutgoingSynchronizationEvent,
                            localFileUpdate: BookmarkFileUpdate? = nil) -> WritingResultCompletionHandler {
    let requestedInSession = session
    return { [weak self] result in
      guard let self else { return }
      if case .reloadCategoriesAtURLs(let urls, let source) = result {
        guard let localFileUpdate else {
          preconditionFailure("A local transfer requires the category's file update token")
        }
        // Disk changes must reach the app even if synchronization stopped during the transfer. The incoming
        // bytes stay staged until the asynchronous reload's final revision check has accepted them.
        urls.dropLast().forEach { self.bookmarksManager.loadCategoryIfNeeded(atFilePath: $0.path) }
        self.bookmarksManager.reloadCategory(with: localFileUpdate, fromFilePath: source.fileUrl.path) { applied in
          if applied {
            self.finishLocalWrite(event, source: source, awaitingObservation: true, requestedIn: requestedInSession)
            return
          }
          SynchronizationFileWriter.preserveIncomingFile(source, in: self.localDirectoryMonitor.directory,
                                                         fileManager: self.fileManager) { result in
            switch result {
            case .success(let url):
              self.bookmarksManager.loadCategoryIfNeeded(atFilePath: url.path)
              self.finishLocalWrite(event, source: source, awaitingObservation: false, requestedIn: requestedInSession)
            case .failure(let error):
              guard self.session == requestedInSession else { return }
              self.stateResolver.resolveEvent(.didFailWriting(event))
              self.processError(error)
            }
          }
        }
        return
      }
      guard session == requestedInSession else { return }
      var writtenContent: Fingerprint?
      switch result {
      case .success:
        break
      case .written(let content):
        writtenContent = content
      case .reloadCategoriesAtURLs:
        preconditionFailure("A local reload must complete before recording its transfer")
      case .skipped(let reason):
        // The content that was going to be written must not become the common base: it was not written.
        LOG(.info, "Skipped \(event): \(reason)")
        stateResolver.resolveEvent(.didFailWriting(event))
        return
      case .deleteCategory(let url):
        guard authorizesDeletion(event) else { return }
        guard case .removeLocalItem(let item, _) = event else {
          preconditionFailure("Only a local deletion can request category removal")
        }
        // A local save can finish after the writer's background check, before the monitor's debounce reports it.
        guard LocalMetadataItem(fileUrl: url)?.identity == item.identity else {
          stateResolver.resolveEvent(.didFailWriting(event))
          return
        }
        // Loading and a failed trash move are retried after another absence confirmation. The common base stays
        // known so that a file still on disk cannot be uploaded back as a new one.
        guard bookmarksManager.deleteCategory(atFilePath: url.path) else {
          LOG(.warning, "Failed to delete the category: \(event)")
          stateResolver.resolveEvent(.didFailWriting(event))
          return
        }
      case .trashCloudItem(let url, let expectedContent):
        guard authorizesDeletion(event) else { return }
        let localUrl = localDirectoryMonitor.directory.appendingPathComponent(url.lastPathComponent)
        guard !bookmarksManager.isCategoryFileSaving(atPath: localUrl.path), let fileWriter else {
          stateResolver.resolveEvent(.didFailWriting(event))
          return
        }
        // The trashing itself reports the result: this handler is called again with its own outcome.
        fileWriter.trashCloudItem(at: url, expecting: expectedContent, completion: writingResultHandler(for: event))
        return
      case .failure(let error):
        stateResolver.resolveEvent(.didFailWriting(event))
        return processError(error)
      }
      stateResolver.resolveEvent(.didFinishWriting(event, writtenContent: writtenContent))
    }
  }

  func finishLocalWrite(_ event: OutgoingSynchronizationEvent, source: StagedSynchronizationFile,
                        awaitingObservation: Bool, requestedIn requestedSession: Int) {
    guard session == requestedSession else { return }
    stateResolver.resolveEvent(.didFinishWriting(event, writtenContent: source.fingerprint,
                                                 awaitingObservation: awaitingObservation))
  }

  // MARK: - Error handling

  func processError(_ error: Error) {
    switch error {
    case let syncError as SynchronizationError:
      switch syncError {
      case .fileUnavailable,
           .fileNotUploadedDueToQuota,
           .ubiquityServerNotAvailable:
        // A transient condition: it is shown while it lasts and cleared by the next snapshot without it.
        updateSynchronizationError(syncError)
      case .iCloudIsNotAvailable:
        LOG(.warning, "Synchronization Warning: \(error.localizedDescription)")
        stopSynchronization()
      case .failedToOpenLocalDirectoryFileDescriptor,
           .containerNotFound:
        LOG(.warning, "Synchronization Error: \(error.localizedDescription)")
        stopSynchronization(withError: error)
      }
    default:
      // An iCloud error that reached the app as a plain NSError means the same thing as the mapped one.
      if let ubiquitousError = error.ubiquitousError {
        return processError(ubiquitousError)
      }
      LOG(.warning, "System Error: \(error.localizedDescription)")
      stopSynchronization(withError: error)
    }
  }
}

// MARK: - Observation

extension iCloudSynchronizaionManager {
  func addObserver(_ observer: AnyObject, synchronizationStateDidChangeHandler: @escaping (SynchronizationManagerState) -> Void) {
    let id = ObjectIdentifier(observer)
    observers[id] = Observation(observer: observer, onSynchronizationStateDidChangeHandler: synchronizationStateDidChangeHandler)
    notifyObserversOnSynchronizationError(synchronizationError)
  }

  func removeObserver(_ observer: AnyObject) {
    let id = ObjectIdentifier(observer)
    observers.removeValue(forKey: id)
  }

  private func notifyObserversOnSynchronizationError(_ error: Error?) {
    let state = SynchronizationManagerState(isAvailable: cloudDirectoryMonitor.isCloudAvailable(),
                                            isOn: settings.iCLoudSynchronizationEnabled(),
                                            error: error as? NSError)
    for (_, observable) in observers.removeUnreachable() {
      DispatchQueue.main.async {
        observable.onSynchronizationStateDidChangeHandler?(state)
      }
    }
  }
}

// MARK: - FileManager + Directories

extension FileManager {
  var bookmarksDirectoryUrl: URL {
    urls(for: .documentDirectory, in: .userDomainMask).first!.appendingPathComponent(kBookmarksDirectoryName, isDirectory: true)
  }
}

// MARK: - Notification + iCloudSynchronizationDidChangeEnabledState

extension Notification.Name {
  static let iCloudSynchronizationDidChangeEnabledStateNotification = Notification.Name(kICloudSynchronizationDidChangeEnabledStateNotificationName)
}

@objc public extension NSNotification {
  static let iCloudSynchronizationDidChangeEnabledState = Notification.Name.iCloudSynchronizationDidChangeEnabledStateNotification
}

// MARK: - Dictionary + RemoveUnreachable

private extension Dictionary where Key == ObjectIdentifier, Value == iCloudSynchronizaionManager.Observation {
  mutating func removeUnreachable() -> Self {
    for (id, observation) in self {
      if observation.observer == nil {
        removeValue(forKey: id)
      }
    }
    return self
  }
}
