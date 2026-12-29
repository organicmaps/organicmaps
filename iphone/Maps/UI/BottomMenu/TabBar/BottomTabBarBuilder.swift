@MainActor
@objc class BottomTabBarBuilder: NSObject {
  @objc static func build(mapViewController _: MapViewController,
                          controlsManager _: MWMMapViewControlsManager) -> BottomTabBarViewController {
    let viewController = BottomTabBarViewController(nibName: nil, bundle: nil)
    viewController.presenter = BottomTabBarPresenter(interactor: BottomTabBarInteractor())
    return viewController
  }
}
