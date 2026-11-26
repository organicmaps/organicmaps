class BottomTabBarViewController: UIViewController {
  var presenter: BottomTabBarPresenterProtocol!

  @IBOutlet var searchButton: MWMButton!
  @IBOutlet var helpButton: MWMButton!
  @IBOutlet var bookmarksButton: MWMButton!
  @IBOutlet var moreButton: MWMButton!
  @IBOutlet var downloadBadge: UIView!

  private enum InitialFocus {
    case waitingForMap
    case waitingForTabBar
    case finished
  }

  private var initialFocus: InitialFocus = .waitingForMap
  private var didActivatePhoneScene = false
  private var isAnimatingVisibility = false
  private var avaliableArea = CGRect.zero
  @objc var isHidden: Bool = false {
    didSet {
      if isHidden, initialFocus == .waitingForTabBar {
        initialFocus = .finished
      }
      updateFrame(animated: true)
    }
  }

  @objc var isApplicationBadgeHidden: Bool = true {
    didSet {
      updateBadge()
    }
  }

  @objc static var controller: BottomTabBarViewController? { MWMMapViewControlsManager.manager()?.tabBarController }

  override func viewDidLoad() {
    super.viewDidLoad()
    view.alpha = 0 // Hide the view until it receives a first available area update.
    helpButton.accessibilityLabel = L("about_menu_title")
    searchButton.accessibilityLabel = L("search")
    bookmarksButton.accessibilityLabel = L("bookmarks_and_tracks")
    moreButton.accessibilityLabel = L("menu")
    downloadBadge.isAccessibilityElement = false
  }

  override func viewWillAppear(_ animated: Bool) {
    super.viewWillAppear(animated)
    presenter.viewWillAppear()
  }

  func updateAboutButtonIcon(isCrowdfunding: Bool) {
    let icon: ImageResource = isCrowdfunding ? .icCrowdfunding : (Settings.isNY() ? .icChristmasTree : .logo)
    helpButton.setImage(UIImage(resource: icon), for: .normal)
    updateBadge()
  }

  static func updateAvailableArea(_ frame: CGRect) {
    BottomTabBarViewController.controller?.updateAvailableArea(frame)
  }

  @IBAction func onSearchButtonPressed(_: Any) {
    presenter.onSearchButtonPressed()
  }

  @IBAction func onHelpButtonPressed(_: Any) {
    presenter.onHelpButtonPressed()
  }

  @IBAction func onBookmarksButtonPressed(_: Any) {
    presenter.onBookmarksButtonPressed()
  }

  @IBAction func onMenuButtonPressed(_: Any) {
    presenter.onMenuButtonPressed()
  }

  @objc func mapDidFinishAppearance() {
    guard initialFocus == .waitingForMap,
          UIAccessibility.isVoiceOverRunning, let map = parent as? MapViewController,
          map.canFocusInitialMapTabBar()
    else {
      initialFocus = .finished
      return
    }
    initialFocus = .waitingForTabBar
    focusBookmarksIfReady()
  }

  func phoneSceneDidBecomeActive() {
    guard !didActivatePhoneScene else {
      initialFocus = .finished
      return
    }
    didActivatePhoneScene = true
    focusBookmarksIfReady()
  }

  private func focusBookmarksIfReady() {
    guard initialFocus == .waitingForTabBar, didActivatePhoneScene, !isAnimatingVisibility,
          !isHidden, view.alpha == 1, view.window?.windowScene?.activationState == .foregroundActive
    else { return }
    initialFocus = .finished
    guard UIAccessibility.isVoiceOverRunning, let map = parent as? MapViewController,
          map.canFocusInitialMapTabBar()
    else { return }
    view.layoutIfNeeded()
    UIAccessibility.post(notification: .screenChanged, argument: bookmarksButton)
  }

  private func updateAvailableArea(_ frame: CGRect) {
    avaliableArea = frame
    updateFrame(animated: false)
    view.layoutIfNeeded()
  }

  private func updateFrame(animated: Bool) {
    if avaliableArea == .zero {
      return
    }
    let newFrame = CGRect(x: avaliableArea.minX,
                          y: isHidden ? avaliableArea.minY + avaliableArea.height : avaliableArea.minY,
                          width: avaliableArea.width,
                          height: avaliableArea.height)
    let alpha: CGFloat = isHidden ? 0 : 1
    if animated {
      isAnimatingVisibility = true
      UIView.animate(withDuration: AppConstants.defaultAnimationDuration,
                     delay: 0,
                     options: [.beginFromCurrentState],
                     animations: {
                       self.view.frame = newFrame
                       self.view.alpha = alpha
                     }, completion: { [weak self] finished in
                       guard let self, finished else { return }
                       self.isAnimatingVisibility = false
                       self.focusBookmarksIfReady()
                     })
    } else {
      view.frame = newFrame
      view.alpha = alpha
      focusBookmarksIfReady()
    }
  }

  private func updateBadge() {
    downloadBadge.isHidden = isApplicationBadgeHidden
    moreButton.accessibilityValue = isApplicationBadgeHidden ? nil : L("map_updates_available")
  }
}
