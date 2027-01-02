extension NavigationDashboard {
  final class Interactor: NSObject {
    private let presenter: Presenter
    private let router: MWMRouter.Type
    private let mapViewController: MapViewController
    private let searchManager: SearchOnMapManager
    // Track previews use the core entry unless a chart gesture is in progress.
    private var chartSelectionDistance: Double?
    private var displayedElevationDistance: Double? {
      chartSelectionDistance ?? router.routeElevationActivePointDistance()?.doubleValue
    }

    private var presentationStep: NavigationDashboardModalPresentationStep = .hidden
    private var isValid = true

    weak var delegate: MWMRoutePreviewDelegate?

    init(presenter: Presenter,
         router: MWMRouter.Type = MWMRouter.self,
         mapViewController: MapViewController = MapViewController.shared()!,
         searchManager: SearchOnMapManager = MapViewController.shared()!.searchManager) {
      self.presenter = presenter
      self.router = router
      self.mapViewController = mapViewController
      self.searchManager = searchManager
      super.init()
    }

    func invalidate() {
      guard isValid else { return }
      isValid = false
      // Closing frame callbacks are ignored after retirement.
      mapViewController.updateVisibleAreaInsets(for: self, insets: .zero, updatingViewport: true)
    }

    func process(_ request: Request) {
      guard isValid else { return }
      let response = resolve(request)
      presenter.process(response)
    }

    private var planningMode: PlanningMode { router.hasTrackNavigationSession() ? .navigateTrack : .default }

    private func resolve(_ event: Request) -> Response {
      switch event {
      case .updateState(let state):
        return .updateState(state)

      case .updateRoutePoints:
        return showRoutePoints()

      case .selectRouterType(let routerType):
        assert(planningMode.transportOptions.contains(routerType))
        if router.hasTrackNavigationSession() {
          let result = router.setFollowTrackProfile(routerType)
          showTrackError(result)
          return showRoutePoints()
        }
        router.setType(routerType)
        router.rebuild(withBestRouter: false)
        return .none

      case .selectRoutePoint(let selection):
        delegate?.routePreviewDidSelect(selection)
        searchManager.startSearching(isRouting: true)
        return .setHidden(true)

      case .addRoutePointButtonDidTap:
        guard !router.isRoutePointsLimitReached() else {
          Toast.show(withText: L("routing_max_stops_reached"))
          return .none
        }
        let selection = MWMRoutePointSelection(point: nil,
                                               type: .intermediate,
                                               shouldAppend: true)
        delegate?.routePreviewDidSelect(selection)
        searchManager.startSearching(isRouting: true)
        return .setHidden(true)

      case .deleteRoutePoint(let point):
        router.removePointAndRebuild(point)
        return showRoutePoints()

      case .startNavigation:
        clearRouteElevationActivePoint()
        return .showNavigationDashboard

      case .stopNavigation:
        clearRouteElevationActivePoint()
        return .close

      case .showError(let errorMessage):
        return .showError(errorMessage)

      case .startButtonDidTap:
        delegate?.routingStartButtonDidTap()
        return .none

      case .settingsButtonDidTap:
        delegate?.routePreviewDidPressDrivingOptions()
        return .none

      case .searchButtonDidTap:
        searchManager.startSearching(isRouting: false)
        return .setHidden(true)

      case .bookmarksButtonDidTap:
        mapViewController.bookmarksCoordinator.open()
        return .none

      case .saveRouteAsTrackButtonDidTap:
        guard router.saveRouteAsTrack() else {
          Toast.show(withText: L("routing_save_route_error"))
          return .none
        }
        return .setRouteAsTrackSaved

      case .updateRouteBuildingProgress(let progress, let routerType):
        return .updateRouteBuildingProgress(progress, routerType: routerType)

      case .updateNavigationInfo(let entity):
        return .updateNavigationInfo(entity)

      case .updateTrackRecordingState(let state):
        return .updateTrackRecordingState(state)

      case .updateElevationInfo(let elevationInfo, let activePointDistance):
        return .updateElevationInfo(elevationInfo, activePointDistance: activePointDistance)

      case .updateNavigationInfoAvailableArea(let frame):
        return .updateNavigationInfoAvailableArea(frame)

      case .updateSearchState(let state):
        if state == .closed {
          delegate?.routePreviewDidCancelPointSelection()
        }
        return .updateSearchState(state)

      case .updateDrivingOptionsState:
        let routingOptions = RoutingOptions(routerType: router.renderType())
        return .updateDrivingOptionsState(routingOptions)

      case .moveRoutePoint(let from, let to):
        router.movePoint(at: from, to: to)
        router.rebuild(withBestRouter: false)
        return showRoutePoints()

      case .reverseRoutePoints:
        if router.hasTrackNavigationSession() {
          let result = router.reverseFollowedTrack()
          if result == .ok {
            // At a loop trailhead the new preview selects the other end of the chart.
            chartSelectionDistance = nil
          } else {
            showTrackError(result)
          }
        } else {
          router.reverseRoute()
        }
        return showRoutePoints()

      case .updateVisibleAreaInsets(let insets):
        mapViewController.updateVisibleAreaInsets(for: self, insets: insets, updatingViewport: true)
        return .none

      case .setHidden(let hidden):
        return .setHidden(hidden)

      case .didUpdatePresentationStep(let step):
        let shouldRestoreActivePoint = presentationStep == .hidden && step != .hidden
        presentationStep = step
        if shouldRestoreActivePoint {
          restoreRouteElevationActivePoint()
        }
        return .updatePresentationStep(step)

      case .close:
        router.stopRouting()
        return .close
      }
    }

    private func showRoutePoints() -> Response {
      let points = router.followedTrackInfo().map(RoutePoints.init(track:))
        ?? RoutePoints(points: router.points())
      return .show(points: points, routerType: router.renderType())
    }

    private func restoreAcceptedTrackEntry() {
      chartSelectionDistance = nil
      presenter.process(.updateElevationActivePoint(displayedElevationDistance))
      restoreRouteElevationActivePoint()
    }

    private func showTrackError(_ result: MWMFollowTrackResult) {
      guard result != .ok, result != .busy else { return }
      Toast.show(withText: result.planningErrorMessage)
    }

    fileprivate func clearRouteElevationActivePoint() {
      guard isValid else { return }
      chartSelectionDistance = nil
      router.resetRouteElevationActivePoint()
    }

    fileprivate func restoreRouteElevationActivePoint() {
      guard isValid, let distance = displayedElevationDistance else { return }
      router.setRouteElevationActivePointDistance(distance, keepInView: false)
    }
  }
}

// MARK: - ElevationProfileViewControllerDelegate

extension NavigationDashboard.Interactor: ElevationProfileViewControllerDelegate {
  func routeElevationSection(atDistance distance: Double) -> (entry: Double, finish: Int)? {
    guard isValid else { return nil }
    let section = router.routeElevationSection(atDistance: distance)
    guard section.finishPointIndex >= 0 else { return nil }
    return (section.entryPointIndex, section.finishPointIndex)
  }

  func updateMapPoint(distance: Double) {
    guard isValid else { return }
    chartSelectionDistance = distance
    presenter.recordElevationActivePoint(distance)
    router.setRouteElevationActivePointDistance(distance, keepInView: true)
  }

  func didFinishSelectingPoint(distance: Double) {
    guard isValid, router.hasTrackNavigationSession(), !router.isOnRoute() else { return }
    chartSelectionDistance = nil
    guard router.routeElevationActivePointDistance()?.doubleValue != distance else { return }
    let result = router.updateFollowedTrackEntry(atDistance: distance)
    // An accepted edit shows its entry when the build finishes. An inspection keeps the chart cursor.
    guard result != .ok else { return }
    restoreAcceptedTrackEntry()
    showTrackError(result)
  }

  func didCancelSelectingPoint() {
    guard isValid, router.hasTrackNavigationSession(), !router.isOnRoute() else { return }
    restoreAcceptedTrackEntry()
  }
}

// MARK: - NavigationDashboardView

extension NavigationDashboard.Interactor: NavigationDashboardView {
  func setHidden(_ hidden: Bool) {
    process(.setHidden(hidden))
  }

  func onNavigationInfoUpdated(_ entity: MWMNavigationDashboardEntity) {
    process(.updateNavigationInfo(entity))
  }

  func setTrackRecordingState(_ state: TrackRecordingState) {
    process(.updateTrackRecordingState(state))
  }

  func setDrivingOptionState(_ state: MWMDrivingOptionsState) {
    process(.updateDrivingOptionsState(state))
  }

  func searchManager(withDidChange state: SearchOnMapState) {
    process(.updateSearchState(state))
  }

  func updateNavigationInfoAvailableArea(_ frame: CGRect) {
    process(.updateNavigationInfoAvailableArea(frame))
  }

  func setRouteBuilderProgress(_ router: MWMRouterType, progress: CGFloat) {
    process(.updateRouteBuildingProgress(progress, routerType: router))
  }

  func statePrepare() {
    if !router.hasTrackNavigationSession() {
      clearRouteElevationActivePoint()
    }
    process(.updateState(.prepare))
  }

  func clearRouteElevationPreview() {
    guard !router.hasTrackNavigationSession() else { return }
    process(.updateElevationInfo(nil, activePointDistance: nil))
  }

  func statePlanning() {
    process(.updateState(.planning))
    process(.updateRoutePoints)
  }

  func stateReady() {
    guard isValid else { return }
    process(.updateState(.ready))
    buildElevationInfoIfNeeded()
    process(.updateRoutePoints)
  }

  func stateClosed() {
    guard isValid else { return }
    clearRouteElevationActivePoint()
    process(.updateState(.closed))
  }

  func onRouteStart() {
    process(.startNavigation)
  }

  func onRouteStop() {
    process(.stopNavigation)
  }

  func onRoutePointsUpdated() {
    process(.updateRoutePoints)
  }

  func stateNavigation() {
    process(.updateState(.navigation))
    process(.startNavigation)
  }

  func stateError(_ errorMessage: String) {
    process(.updateState(.error))
    process(.showError(errorMessage))
  }

  private func buildElevationInfoIfNeeded() {
    guard isValid else { return }
    // Place Page deselects its marker after the route-ready callback, even without elevation data.
    defer {
      DispatchQueue.main.async { [weak self] in self?.restoreRouteElevationActivePoint() }
    }
    guard let elevationInfo = router.routeElevationProfileData() else {
      if !router.hasTrackNavigationSession() {
        clearRouteElevationActivePoint()
      }
      process(.updateElevationInfo(nil, activePointDistance: nil))
      return
    }

    let maxDistance = elevationInfo.elevationProfileData?.points.last?.distance ?? 0
    let activePointDistance = displayedElevationDistance.map { min(max(0, $0), maxDistance) }
    if chartSelectionDistance != nil {
      chartSelectionDistance = activePointDistance
    }
    process(.updateElevationInfo(elevationInfo, activePointDistance: activePointDistance))
  }
}
