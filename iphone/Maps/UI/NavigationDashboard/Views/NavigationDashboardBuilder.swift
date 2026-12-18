@objcMembers
final class NavigationDashboardBuilder: NSObject {
  static func build(delegate: MWMRoutePreviewDelegate & RouteNavigationControlsDelegate,
                    usesTabletLayout: Bool) -> NavigationDashboardViewController {
    let viewController = NavigationDashboardViewController()
    // The iPad side panel opens expanded, while sheets open compact as on iPhone.
    // The unfolded Duo panel already shows its compact step at full height.
    let presenter = NavigationDashboard.Presenter(view: viewController, opensExpanded: isiPad && usesTabletLayout)
    let interactor = NavigationDashboard.Interactor(presenter: presenter)
    interactor.delegate = delegate
    viewController.interactor = interactor
    return viewController
  }
}
