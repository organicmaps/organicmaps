protocol BottomTabBarInteractorProtocol: AnyObject {
  func configureTabBar()
  func openSearch()
  func openHelp()
  func openBookmarks()
  func openMenu()
}

class BottomTabBarInteractor {
  private weak var viewController: BottomTabBarViewController?
  private weak var mapViewController: MapViewController?
  private weak var controlsManager: MWMMapViewControlsManager?
  private let searchManager: SearchOnMapManager

  init(viewController: BottomTabBarViewController, mapViewController: MapViewController, controlsManager: MWMMapViewControlsManager) {
    self.viewController = viewController
    self.mapViewController = mapViewController
    self.controlsManager = controlsManager
    searchManager = mapViewController.searchManager
    subscribeOnAppLifecycleNotifications()
  }

  private func subscribeOnAppLifecycleNotifications() {
    NotificationCenter.default.addObserver(self, selector: #selector(configureTabBar), name: UIApplication.willEnterForegroundNotification, object: nil)
  }

  static func aboutButtonIcon(hasDonateUrl: Bool, isCrowdfunding: Bool, isNY: Bool) -> ImageResource {
    guard hasDonateUrl else { return .logo }
    if isCrowdfunding { return .icCrowdfunding }
    return isNY ? .icChristmasTree : .logo
  }
}

extension BottomTabBarInteractor: BottomTabBarInteractorProtocol {
  @objc
  func configureTabBar() {
    let icon = Self.aboutButtonIcon(hasDonateUrl: Settings.donateUrl() != nil,
                                    isCrowdfunding: Settings.canShowCrowdfundingPromo(),
                                    isNY: Settings.isNY())
    viewController?.updateAboutButtonIcon(icon)
  }

  func openSearch() {
    searchManager.isSearching ? searchManager.close() : searchManager.startSearching(isRouting: false)
  }

  func openHelp() {
    let aboutViewController = AboutController(onDidAppearCompletionHandler: configureTabBar)
    MapViewController.shared()?.navigationController?.pushViewController(aboutViewController, animated: true)
  }

  func openBookmarks() {
    mapViewController?.bookmarksCoordinator.open()
  }

  func openMenu() {
    guard let state = controlsManager?.menuState else {
      fatalError("ERROR: Failed to retrieve the current MapViewControlsManager's state.")
    }
    switch state {
    case .inactive, .layers: controlsManager?.menuState = .active
    case .active: controlsManager?.menuState = .inactive
    case .hidden:
      // When the current controls manager's state is hidden, accidental taps on the menu button during the hiding animation should be skipped.
      break
    @unknown default: fatalError("ERROR: Unexpected MapViewControlsManager's state: \(state)")
    }
  }
}
