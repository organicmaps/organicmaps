protocol PlacePageInteractorProtocol: AnyObject {
  func didClose()
  func updateVisibleAreaInsets(_ insets: UIEdgeInsets, updatingViewport: Bool)
  func close()
}

class PlacePageInteractor: NSObject {
  var presenter: PlacePagePresenterProtocol?
  weak var trackActivePointPresenter: TrackActivePointPresenter?

  private let bookmarksManager = BookmarksManager.shared()
  private let trackRecordingManager = TrackRecordingManager.shared
  private var placePageData: PlacePageData
  private weak var trackDeletionConfirmationDialog: UIAlertController?
  private var pendingOrigin: Timer?

  init(data: PlacePageData) {
    placePageData = data
    super.init()
    addToBookmarksManagerObserverList()
    subscribeOnTrackActivePointUpdatesIfNeeded()
  }

  deinit {
    cancelOriginWait()
    removeFromBookmarksManagerObserverList()
  }

  private func updatePlacePageIfNeeded() {
    func updatePlacePage() {
      FrameworkHelper.updatePlacePageData()
    }

    switch placePageData.objectType {
    case .POI, .trackRecording:
      break
    case .bookmark:
      guard let bookmarkData = placePageData.bookmarkData, bookmarksManager.hasBookmark(bookmarkData.bookmarkId) else {
        presenter?.close()
        return
      }
      updatePlacePage()
    case .track, .relationTrack:
      guard let trackData = placePageData.trackData, bookmarksManager.hasTrack(trackData.trackId) else {
        if let trackDeletionConfirmationDialog {
          trackDeletionConfirmationDialog.dismiss(animated: true)
        }
        presenter?.close()
        return
      }
      updatePlacePage()
    @unknown default:
      fatalError("Unknown object type")
    }
  }

  private func subscribeOnTrackActivePointUpdatesIfNeeded() {
    unsubscribeFromTrackActivePointUpdates()
    let isActivePointTrackingEnabled = placePageData.objectType == .track || placePageData.objectType == .relationTrack
    guard isActivePointTrackingEnabled, let trackData = placePageData.trackData else {
      return
    }
    bookmarksManager.setElevationActivePointChanged(trackData.trackId) { [weak self] distance in
      self?.trackActivePointPresenter?.updateActivePointDistance(distance)
      trackData.updateActivePointDistance(distance)
    }
    bookmarksManager.setElevationMyPositionChanged(trackData.trackId) { [weak self] distance in
      self?.trackActivePointPresenter?.updateMyPositionDistance(distance)
    }
  }

  private func unsubscribeFromTrackActivePointUpdates() {
    bookmarksManager.resetElevationActivePointChanged()
    bookmarksManager.resetElevationMyPositionChanged()
  }

  private func addToBookmarksManagerObserverList() {
    bookmarksManager.add(self)
  }

  private func removeFromBookmarksManagerObserverList() {
    bookmarksManager.remove(self)
  }
}

extension PlacePageInteractor: PlacePageInteractorProtocol {
  func didClose() {
    cancelOriginWait()
    removeFromBookmarksManagerObserverList()
    unsubscribeFromTrackActivePointUpdates()
    presenter = nil
  }

  func updateVisibleAreaInsets(_ insets: UIEdgeInsets, updatingViewport: Bool) {
    presenter?.updateVisibleAreaInsets(insets, updatingViewport: updatingViewport)
  }

  func close() {
    cancelOriginWait()
    presenter?.close()
  }
}

// MARK: - PlacePageInfoViewControllerDelegate

extension PlacePageInteractor: PlacePageInfoViewControllerDelegate {
  var shouldShowOpenInApp: Bool {
    !OpenInApplication.availableApps.isEmpty
  }

  func didPressCall(to phone: PlacePagePhone) {
    MWMPlacePageManagerHelper.call(phone)
  }

  func didPressWebsite() {
    MWMPlacePageManagerHelper.openWebsite(placePageData)
  }

  func didPressHeritageWebsite() {
    MWMPlacePageManagerHelper.openHeritageWebsite(placePageData)
  }

  func didPressWebsiteMenu() {
    MWMPlacePageManagerHelper.openWebsiteMenu(placePageData)
  }

  func didPressWikimediaCommons() {
    MWMPlacePageManagerHelper.openWikimediaCommons(placePageData)
  }

  func didPressFacebook() {
    MWMPlacePageManagerHelper.openFacebook(placePageData)
  }

  func didPressInstagram() {
    MWMPlacePageManagerHelper.openInstagram(placePageData)
  }

  func didPressTwitter() {
    MWMPlacePageManagerHelper.openTwitter(placePageData)
  }

  func didPressVk() {
    MWMPlacePageManagerHelper.openVk(placePageData)
  }

  func didPressLine() {
    MWMPlacePageManagerHelper.openLine(placePageData)
  }

  func didPressEmail() {
    MWMPlacePageManagerHelper.openEmail(placePageData)
  }

  func didCopy(_ content: String) {
    UIPasteboard.general.string = content
    let message = String(format: L("copied_to_clipboard"), content)
    UIImpactFeedbackGenerator(style: .medium).impactOccurred()
    presenter?.showToast(message)
  }

  func didSelectPublicTransportRoute(scrollAnchor: UIView) {
    presenter?.scrollToReveal(scrollAnchor)
  }

  func didPressOpenInApp(from sourceView: UIView) {
    let availableApps = OpenInApplication.availableApps
    guard !availableApps.isEmpty else {
      LOG(.warning, "Applications selection sheet should not be presented when the list of available applications is empty.")
      return
    }
    let openInAppActionSheet = UIAlertController.presentInAppActionSheet(from: sourceView, apps: availableApps) { [weak self] selectedApp in
      guard let self else { return }
      let link = selectedApp.linkWith(coordinates: self.placePageData.locationCoordinate, destinationName: self.placePageData.previewData.title)
      self.presenter?.openURL(link)
    }
    presenter?.showAlert(openInAppActionSheet)
  }
}

// MARK: - WikiDescriptionViewControllerDelegate

extension PlacePageInteractor: WikiDescriptionViewControllerDelegate {
  func didPressMore() {
    MWMPlacePageManagerHelper.showPlaceDescription(placePageData.wikiDescriptionHtml)
  }

  func didPressWikipedia() {
    MWMPlacePageManagerHelper.openWikipedia(placePageData)
  }
}

// MARK: - PlacePageButtonsViewControllerDelegate

extension PlacePageInteractor: PlacePageOSMContributionViewControllerDelegate {
  func didPressAddPlace() {
    MWMPlacePageManagerHelper.addPlace(placePageData.locationCoordinate)
  }

  func didPressEditPlace() {
    MWMPlacePageManagerHelper.editPlace()
  }

  func didPressUpdateMap() {
    // Offered by the map-only status: the combined one also reads downloading while the terrain downloads.
    guard let countryId = placePageData.mapNodeAttributes?.countryId else { return }
    Storage.shared().downloadNode(countryId)
  }

  func didPressOSMInfo() {
    presenter?.openURL("https://welcome.openstreetmap.org")
  }
}

// MARK: - PlacePageEditBookmarkOrTrackViewControllerDelegate

extension PlacePageInteractor: PlacePageEditBookmarkOrTrackViewControllerDelegate {
  func didUpdate(color: UIColor, category: MWMMarkGroupID, for data: PlacePageEditData) {
    switch data {
    case .bookmark:
      MWMPlacePageManagerHelper.updateBookmark(placePageData,
                                               title: placePageData.previewData.title,
                                               color: color,
                                               category: category)
    case .track:
      MWMPlacePageManagerHelper.updateTrack(placePageData,
                                            title: placePageData.previewData.title,
                                            color: color,
                                            category: category)
    }
  }

  func didPressEdit(_ data: PlacePageEditData) {
    switch data {
    case .bookmark:
      MWMPlacePageManagerHelper.editBookmark(placePageData)
    case .track:
      MWMPlacePageManagerHelper.editTrack(placePageData)
    }
  }
}

// MARK: - ActionBarViewControllerDelegate

extension PlacePageInteractor: ActionBarViewControllerDelegate {
  @objc private func cancelOriginWait() {
    guard let pendingOrigin else { return }
    pendingOrigin.invalidate()
    self.pendingOrigin = nil
    NotificationCenter.default.removeObserver(self, name: UIApplication.willResignActiveNotification, object: nil)
  }

  private func prepareDrive(from actionBar: ActionBarViewController) {
    LocationManager.enableLocationAlert()
    guard !LocationManager.isLocationProhibited() else { LocationManager.checkLocationStatus(); return }
    if !LocationManager.isStarted() { LocationManager.start() }
    guard let map = MapViewController.shared() else { return }
    let destination = placePageData.locationCoordinate
    let name = placePageData.previewData.title ?? "Punto del mapa"
    func hasRecentOrigin() -> Bool {
      guard let fix = LocationManager.lastLocation() else { return false }
      return CLLocationCoordinate2DIsValid(fix.coordinate) && fix.horizontalAccuracy >= 0 &&
        abs(fix.timestamp.timeIntervalSinceNow) <= 30
    }
    if hasRecentOrigin() {
      map.driveToDirtPoint(destination, title: name)
      return
    }

    // Registering a location observer replays the cached fix through the recorder.
    // Read the shared origin instead, and only while this destination is still visible.
    Toast.show(withText: "Buscando tu posición para calcular la ruta…")
    let deadline = ProcessInfo.processInfo.systemUptime + 10
    let timer = Timer(timeInterval: 0.4, repeats: true) { [weak self, weak actionBar, weak map] timer in
      guard let self else { timer.invalidate(); return }
      guard let map, let actionBar, let page = actionBar.parent as? PlacePageViewController,
            page.interactor === self, page.viewIfLoaded?.isUserInteractionEnabled == true,
            actionBar.viewIfLoaded?.window != nil, actionBar.usesPlannerShortcuts,
            map.navigationController?.topViewController === map, map.presentedViewController == nil,
            !map.controlsView.isHidden, !map.placePageContainer.isHidden, !LocationManager.isLocationProhibited(),
            UIApplication.shared.applicationState == .active else {
        self.cancelOriginWait()
        return
      }
      if ProcessInfo.processInfo.systemUptime >= deadline {
        self.cancelOriginWait()
        Toast.show(withText: "No se pudo obtener tu posición. Vuelve a intentar cuando tengas señal GPS.")
      } else if hasRecentOrigin() {
        self.cancelOriginWait()
        map.driveToDirtPoint(destination, title: name)
      }
    }
    pendingOrigin = timer
    NotificationCenter.default.addObserver(self, selector: #selector(cancelOriginWait),
                                           name: UIApplication.willResignActiveNotification, object: nil)
    RunLoop.main.add(timer, forMode: .common)
  }

  func actionBar(_ actionBar: ActionBarViewController, didPressButton type: ActionBarButtonType) {
    cancelOriginWait()
    switch type {
    case .bookmark:
      if placePageData.bookmarkData != nil {
        MWMPlacePageManagerHelper.removeBookmark(placePageData)
      } else {
        MWMPlacePageManagerHelper.addBookmark(placePageData)
      }
    case .call:
      // since `.call` is a case in an obj-c enum, it can't have associated data, so there is no easy way to
      // pass the exact phone, and we have to ask the user here which one to use, if there are multiple ones
      let phones = placePageData.infoData?.phones ?? []
      let hasOnePhoneNumber = phones.count == 1
      if hasOnePhoneNumber {
        MWMPlacePageManagerHelper.call(phones[0])
      } else if phones.count > 1 {
        showPhoneNumberPicker(phones, handler: MWMPlacePageManagerHelper.call)
      }
    case .download:
      startMapDownloading()
    case .routeAddStop, .routeAddDestination, .routeReplaceStop:
      MWMPlacePageManagerHelper.routeAddStop(placePageData)
    case .routeFrom:
      if actionBar.usesPlannerShortcuts {
        DirtRoamPlanner.start(at: placePageData.locationCoordinate, measure: false)
      } else {
        MWMPlacePageManagerHelper.route(from: placePageData)
      }
    case .routeRemoveStop:
      MWMPlacePageManagerHelper.routeRemoveStop(placePageData)
    case .routeTo:
      if actionBar.usesPlannerShortcuts {
        prepareDrive(from: actionBar)
      } else {
        MWMPlacePageManagerHelper.route(to: placePageData)
      }
    case .routeAlongTrack:
      guard let trackId = placePageData.trackData?.trackId else {
        assertionFailure("Track place page without trackData")
        return
      }
      let result = MWMRouter.navigateTrack(trackId)
      guard result == .ok else {
        Toast.show(withText: result.planningErrorMessage)
        return
      }
      presenter?.close()
    case .avoidToll:
      MWMPlacePageManagerHelper.avoidRoadType(.toll)
    case .avoidDirty:
      MWMPlacePageManagerHelper.avoidRoadType(.dirty)
    case .avoidFerry:
      MWMPlacePageManagerHelper.avoidRoadType(.ferry)
    case .avoidSteps:
      MWMPlacePageManagerHelper.avoidRoadType(.steps)
    case .avoidDifficultTrails:
      MWMPlacePageManagerHelper.avoidRoadType(.difficultTrail)
    case .more:
      fatalError("More button should've been handled in ActionBarViewContoller")
    case .track:
      guard let trackId = placePageData.trackData?.trackId, bookmarksManager.hasTrack(trackId) else {
        presenter?.close()
        return
      }
      showTrackDeletionConfirmationDialog()
    case .saveTrackRecording:
      trackRecordingManager.stopAndSave { [weak self] result in
        switch result {
        case .success:
          // During guidance the core doesn't show the saved track, so nothing replaces this place page.
          if MWMRouter.isOnRoute() {
            self?.presenter?.close()
          }
        case .trackIsEmpty:
          self?.presenter?.close()
        }
      }
    case .deleteTrackRecording:
      showTrackRecordingDiscardingConfirmationDialog()
    @unknown default:
      fatalError()
    }
  }

  private func startMapDownloading() {
    guard let mapNodeAttributes = placePageData.mapNodeAttributes else {
      fatalError("Download button can't be displayed if mapNodeAttributes is empty")
    }
    switch mapNodeAttributes.nodeStatus {
    case .downloading, .inQueue, .applying:
      Storage.shared().cancelDownloadNode(mapNodeAttributes.countryId)
    case .notDownloaded, .partly, .onDiskOutOfDate, .error:
      Storage.shared().downloadNode(mapNodeAttributes.countryId)
    case .undefined, .onDisk:
      fatalError("Download button shouldn't be displayed when node is in these states")
    @unknown default:
      fatalError()
    }
  }

  private func showTrackDeletionConfirmationDialog() {
    let alert = UIAlertController(title: nil,
                                  message: L("placepage_delete_track_confirmation_alert_message"),
                                  preferredStyle: .actionSheet)
    let deleteAction = UIAlertAction(title: L("delete"), style: .destructive) { [weak self] _ in
      guard let self = self else { return }
      guard self.placePageData.trackData != nil else {
        fatalError("The track data should not be nil during the track deletion")
      }
      MWMPlacePageManagerHelper.removeTrack(self.placePageData)
      self.presenter?.close()
    }
    let cancelAction = UIAlertAction(title: L("cancel"), style: .cancel)
    alert.addAction(deleteAction)
    alert.addAction(cancelAction)
    trackDeletionConfirmationDialog = alert
    presenter?.showAlert(alert)
  }

  private func showTrackRecordingDiscardingConfirmationDialog() {
    let alert = UIAlertController(title: L("placepage_delete_track_recording_confirmation_alert_title"),
                                  message: nil,
                                  preferredStyle: .alert)
    let discardAction = UIAlertAction(title: L("delete"), style: .destructive) { [weak self] _ in
      guard let self = self else { return }
      self.trackRecordingManager.discard()
      self.presenter?.close()
    }
    let continueRecordingAction = UIAlertAction(title: L("continue_track_recording"), style: .cancel)
    alert.addAction(discardAction)
    alert.addAction(continueRecordingAction)
    presenter?.showAlert(alert)
  }

  private func showPhoneNumberPicker(_ phones: [PlacePagePhone], handler: @escaping (PlacePagePhone) -> Void) {
    let alert = UIAlertController(title: nil, message: nil, preferredStyle: .actionSheet)
    for phone in phones {
      alert.addAction(UIAlertAction(title: phone.phone, style: .default, handler: { _ in
        handler(phone)
      }))
    }
    alert.addAction(UIAlertAction(title: L("cancel"), style: .cancel))
    presenter?.showAlert(alert)
  }
}

// MARK: - ElevationProfileViewControllerDelegate

extension PlacePageInteractor: ElevationProfileViewControllerDelegate {
  func updateMapPoint(distance: Double) {
    guard let trackData = placePageData.trackData, trackData.elevationProfileData?.isTrackRecording == false else { return }
    bookmarksManager.setElevationActivePointDistance(distance, trackId: trackData.trackId)
    placePageData.trackData?.updateActivePointDistance(distance)
  }
}

// MARK: - PlacePageHeaderViewController

extension PlacePageInteractor: PlacePageHeaderViewControllerDelegate {
  func previewDidPressClose() {
    close()
  }

  func previewDidPressExpand() {
    presenter?.showNextStop()
  }

  func previewDidSelectTrackCandidate(_ track: PlacePageTrackSelectionData) {
    FrameworkHelper.selectTrackCandidate(track)
  }

  func previewDidPressShare(from sourceView: UIView) {
    presenter?.showShareSheet(for: placePageData, from: sourceView)
  }

  func previewDidPressExportTrack(_ type: FileType, from sourceView: UIView) {
    guard let trackId = placePageData.trackData?.trackId else {
      fatalError("Track data should not be nil during the track export")
    }
    bookmarksManager.shareTrack(trackId, fileType: type) { [weak self] status, url in
      guard let self else { return }
      switch status {
      case .success:
        guard let url else { fatalError("Invalid sharing url") }
        let title = self.placePageData.previewData.title ?? "DirtRoam"
        let shareViewController = ActivityViewController.share(for: url, message: L("share_bookmarks_email_body"),
                                                               displayName: title) { [weak self] _, _, _, _ in
          self?.bookmarksManager.finishSharing()
        }
        self.presenter?.showActivity(shareViewController, from: sourceView)
      case .emptyCategory:
        self.presenter?.showInfoAlert(title: L("bookmarks_error_title_share_empty"),
                                      message: L("bookmarks_error_message_share_empty"))
      case .archiveError, .fileError:
        self.presenter?.showInfoAlert(title: L("dialog_routing_system_error"),
                                      message: L("bookmarks_error_message_share_general"))
      }
    }
  }

  func previewDidCopy(_ content: String) {
    didCopy(content)
  }

  func previewDidFinishEditingTitle(_ newTitle: String) {
    switch placePageData.objectType {
    case .bookmark:
      guard let bookmarkData = placePageData.bookmarkData else {
        fatalError("bookmarkData can't be nil")
      }
      MWMPlacePageManagerHelper.updateBookmark(placePageData,
                                               title: newTitle,
                                               color: bookmarkData.color,
                                               category: bookmarkData.bookmarkGroupId)
    case .track:
      guard let trackData = placePageData.trackData else {
        fatalError("trackData can't be nil")
      }
      MWMPlacePageManagerHelper.updateTrack(placePageData,
                                            title: newTitle,
                                            color: trackData.color,
                                            category: trackData.groupId)
    default:
      fatalError("Editing title is only supported for bookmarks and tracks")
    }
  }
}

// MARK: - BookmarksObserver

extension PlacePageInteractor: BookmarksObserver {
  func onBookmarksLoadFinished() {
    updatePlacePageIfNeeded()
  }

  func onBookmarksDeleted(_ bookmarkIds: [NSNumber]) {
    if let bookmarkId = placePageData.bookmarkData?.bookmarkId,
       bookmarkIds.contains(NSNumber(value: bookmarkId)) {
      FrameworkHelper.updateAfterDeleteBookmark()
    }
  }

  func onBookmarksCategoryDeleted(_ groupId: MWMMarkGroupID) {
    if placePageData.bookmarkData?.bookmarkGroupId == groupId || placePageData.trackData?.groupId == groupId {
      presenter?.close()
    }
  }

  func onTracksDeleted(_ trackIds: [NSNumber]) {
    if let trackId = placePageData.trackData?.trackId,
       trackIds.contains(NSNumber(value: trackId)) {
      presenter?.close()
    }
  }
}
