extension NavigationDashboard {
  protocol Rendering: AnyObject {
    func render(_ viewModel: ViewModel)
    func updateElevationActivePoint(_ distance: Double?)
  }

  final class Presenter: NSObject {
    private weak var view: Rendering?
    private var viewModel: ViewModel = .initial
    private var isSearchOpened: Bool = false

    init(view: Rendering, opensExpanded: Bool = false) {
      self.view = view
      super.init()
      if opensExpanded {
        viewModel.latestVisiblePresentationStep = .regular
      }
    }

    func process(_ response: Response) {
      guard viewModel.dashboardState != .closed else { return }
      let newViewModel = resolve(action: response, with: viewModel)
      if viewModel != newViewModel {
        viewModel = newViewModel
        if case .updateElevationActivePoint = response {
          view?.updateElevationActivePoint(viewModel.routeElevationActivePointDistance)
        } else {
          view?.render(newViewModel)
        }
      }
    }

    /// The chart has already moved its own cursor before delivering a drag callback.
    func recordElevationActivePoint(_ distance: Double) {
      guard viewModel.dashboardState != .closed else { return }
      viewModel = resolve(action: .updateElevationActivePoint(distance), with: viewModel)
    }

    private func resolve(action: Response, with previousViewModel: ViewModel) -> ViewModel {
      var viewModel = previousViewModel
      switch action {
      case .none:
        break

      case .updateState(let state):
        viewModel.dashboardState = state
        viewModel.navigationInfo.state = state.navigationInfo
        if state == .planning {
          viewModel.progress = 0
        }
        if viewModel.planningMode == .default, state == .prepare || state == .planning || state == .error {
          viewModel.entity = MWMNavigationDashboardEntity()
          viewModel.estimates = NSAttributedString()
        }

      case .close:
        viewModel.dashboardState = .closed

      case .setHidden(let hidden):
        switch hidden {
        case true:
          viewModel.presentationStep = .hidden
          // Hide side buttons if it is not in navigation state
          if viewModel.dashboardState != .navigation {
            viewModel.dashboardState = .hidden
          }
        case false:
          // Skip presentation step updates when the screen is presented
          if viewModel.presentationStep == .hidden {
            let step: NavigationDashboardModalPresentationStep = viewModel.latestVisiblePresentationStep.forNavigationState(viewModel.dashboardState)
            viewModel.presentationStep = step
          }
          // Show side buttons if it is not in navigation state
          if viewModel.dashboardState != .navigation {
            viewModel.dashboardState = .prepare
          }
        }

      case .updatePresentationStep(let step):
        viewModel.presentationStep = step.forNavigationState(viewModel.dashboardState)

      case .showNavigationDashboard:
        viewModel.dashboardState = .navigation
        viewModel.presentationStep = .hidden

      case .updateRouteBuildingProgress(let progress, routerType: let routerType):
        viewModel.routerType = routerType
        viewModel.routingOptions = RoutingOptions(routerType: routerType)
        viewModel.progress = progress

      case .updateNavigationInfo(let entity):
        let estimates = buildEstimatesString(routerType: viewModel.routerType,
                                             navigationInfo: entity)
        viewModel.entity = entity
        viewModel.estimates = estimates

      case .updateTrackRecordingState(let state):
        viewModel.trackRecordingState = state

      case .updateElevationInfo(let elevationInfo, let activePointDistance):
        viewModel.routeElevationPreviewData = elevationInfo
        viewModel.routeElevationActivePointDistance = activePointDistance

      case .updateElevationActivePoint(let distance):
        viewModel.routeElevationActivePointDistance = distance

      case .updateNavigationInfoAvailableArea(let rect):
        viewModel.navigationInfo.availableArea = rect

      case .updateSearchState(let state):
        isSearchOpened = state == .searching || state == .mapPointPicker
        switch state {
        case .closed:
          viewModel = resolve(action: .setHidden(false), with: viewModel)
          viewModel.navigationSearchState = .minimizedNormal
        case .hidden:
          viewModel = resolve(action: .setHidden(PlacePageData.hasData), with: viewModel)
          viewModel.navigationSearchState = .minimizedNormal
        case .mapPointPicker, .searching:
          viewModel = resolve(action: .setHidden(true), with: viewModel)
          viewModel.navigationSearchState = .minimizedNormal
        @unknown default:
          fatalError("Unknown search state: \(state)")
        }

      case .updateDrivingOptionsState(let routingOptions):
        viewModel.routingOptions = routingOptions

      case .show(let points, let routerType):
        var canSaveRouteAsTrack = points.points.count > 1
        if !viewModel.canSaveRouteAsTrack { // track was saved in the previous session
          canSaveRouteAsTrack = points.points.count > 1 && (viewModel.routePoints.points != points.points || viewModel.routerType != routerType)
        }
        viewModel.routePoints = points
        viewModel.routerType = routerType
        viewModel.routingOptions = RoutingOptions(routerType: routerType)
        viewModel.canSaveRouteAsTrack = points.planningMode == .default && canSaveRouteAsTrack
        if !isSearchOpened, viewModel.presentationStep == .hidden {
          let step = viewModel.latestVisiblePresentationStep.forNavigationState(viewModel.dashboardState)
          viewModel.presentationStep = step
        }

      case .setRouteAsTrackSaved:
        viewModel.canSaveRouteAsTrack = false

      case .showError(let errorMessage):
        viewModel.errorMessage = errorMessage
      }
      if viewModel.dashboardState == .error || !viewModel.supportsElevationProfile ||
        (viewModel.dashboardState == .prepare && !viewModel.routePoints.hasStartAndFinish) {
        viewModel.routeElevationPreviewData = nil
        viewModel.routeElevationActivePointDistance = nil
      }
      return viewModel
    }

    private func buildEstimatesString(routerType: MWMRouterType,
                                      navigationInfo: MWMNavigationDashboardEntity) -> NSAttributedString {
      let result = NSMutableAttributedString()
      if let estimates = navigationInfo.estimate() {
        if routerType == .ruler {
          result.append(NSAttributedString(string: L("placepage_distance") + ": "))
        }
        result.append(estimates)
      }
      return result
    }
  }
}

private extension NavigationDashboardModalPresentationStep {
  func forNavigationState(_ state: MWMNavigationDashboardState) -> Self {
    guard state != .navigation else {
      return .hidden
    }
    return self
  }
}

private extension MWMNavigationDashboardState {
  var navigationInfo: MWMNavigationInfoViewState {
    switch self {
    case .navigation: return .navigation
    default: return .hidden
    }
  }
}
