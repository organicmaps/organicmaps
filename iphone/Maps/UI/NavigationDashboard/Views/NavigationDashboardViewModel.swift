enum NavigationDashboard {
  struct ViewModel: Equatable {
    var planningMode: PlanningMode { routePoints.planningMode }
    var transportOptions: [MWMRouterType] { planningMode.transportOptions }
    var routePoints: RoutePoints
    var routerType: MWMRouterType
    var entity: MWMNavigationDashboardEntity
    var trackRecordingState: TrackRecordingState
    var routingOptions: RoutingOptions
    var routeElevationPreviewData: RouteElevationPreviewData?
    var routeElevationActivePointDistance: Double?
    var navigationInfo: NavigationInfo
    var estimates: NSAttributedString
    var dashboardState: MWMNavigationDashboardState
    var presentationStep: NavigationDashboardModalPresentationStep {
      didSet {
        if presentationStep != .hidden {
          latestVisiblePresentationStep = presentationStep
        }
      }
    }

    var latestVisiblePresentationStep: NavigationDashboardModalPresentationStep
    var progress: CGFloat
    var navigationSearchState: NavigationSearchState?
    var canSaveRouteAsTrack: Bool
    var errorMessage: String?
  }

  struct NavigationInfo: Equatable {
    var state: MWMNavigationInfoViewState
    var availableArea: CGRect
  }
}

extension NavigationDashboard.ViewModel {
  static var initial: Self {
    NavigationDashboard.ViewModel(
      routePoints: MWMRouter.followedTrackInfo().map(NavigationDashboard.RoutePoints.init(track:)) ?? .empty,
      routerType: MWMRouter.renderType(),
      entity: MWMNavigationDashboardEntity(),
      trackRecordingState: TrackRecordingManager.shared.recordingState,
      routingOptions: RoutingOptions(routerType: MWMRouter.renderType()),
      routeElevationPreviewData: nil,
      routeElevationActivePointDistance: nil,
      navigationInfo: .hidden,
      estimates: NSAttributedString(),
      dashboardState: .hidden,
      presentationStep: .hidden,
      latestVisiblePresentationStep: .compact,
      progress: 0,
      navigationSearchState: nil,
      canSaveRouteAsTrack: false,
      errorMessage: nil
    )
  }

  var isBottomActionsMenuHidden: Bool { presentationStep == .hidden }
  var isStartButtonHidden: Bool { routerType == .water }
  var isWaterCalculating: Bool { routerType == .water && dashboardState == .planning }

  var supportsElevationProfile: Bool {
    planningMode == .navigateTrack || routerType == .pedestrian || routerType == .bicycle
  }

  var canReverseRoutePoints: Bool {
    guard progress == 1 else { return false }
    if let track = routePoints.track {
      return track.canReverse && (dashboardState == .ready || (dashboardState == .prepare && MWMRouter.isRouteBuilt()))
    }
    // A fixed start leaves a valid preview in RouteNoFollowing, where isRouteBuilt() is false.
    return routePoints.hasStartAndFinish &&
      (dashboardState == .ready || dashboardState == .prepare) &&
      MWMRouter.isRouteValid()
  }

  var isSaveRouteAsTrackEnabled: Bool { canSaveRouteAsTrack && MWMRouter.isRouteValid() }

  private var showsLoadingState: Bool { planningMode != .navigateTrack && progress < 1 }

  var startButtonState: StartRouteButton.State {
    if routerType == .water {
      return .disabled
    }
    if !routePoints.hasStartAndFinish ||
      dashboardState == .error {
      return .disabled
    }
    if showsLoadingState {
      return .loading(progress: progress)
    }
    // A map change can cancel the route and leave the itinerary.
    if planningMode == .default, !MWMRouter.isRouteValid() {
      return .disabled
    }
    let isStartEnabled = routerType != .ruler && routerType != .publicTransport
    return isStartEnabled ? .enabled : .disabled
  }

  var estimatesState: EstimatesView.State {
    if dashboardState == .error, let errorMessage {
      return .error(errorMessage)
    }
    if showsLoadingState || (planningMode == .default && dashboardState == .planning) {
      return .loading
    }
    return .estimates(estimates)
  }
}

extension NavigationDashboard.NavigationInfo {
  static let hidden = NavigationDashboard.NavigationInfo(
    state: .hidden,
    availableArea: MapViewController.shared()?.navigationInfoArea.areaFrame ?? .screenBounds
  )
}

extension CGRect {
  static var screenBounds: CGRect {
    UIScreen.main.bounds
  }
}
