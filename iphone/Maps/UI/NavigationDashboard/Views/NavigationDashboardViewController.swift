@objcMembers
final class NavigationDashboardViewController: UIViewController {
  private enum Constants {
    static let navigationInfoViewXibName = "MWMNavigationInfoView"
    static let navigationControlViewXibName = "NavigationControlView"

    static let grabberHeight: CGFloat = 5
    static let grabberWidth: CGFloat = 36
    static let grabberTopInset: CGFloat = 5

    static let closeButtonInsets = UIEdgeInsets(top: 0, left: 0, bottom: 0, right: -16)
    static let closeButtonSize: CGSize = .init(width: 28, height: 28)

    static let reverseRouteButtonSize: CGFloat = 44
    static let settingsButtonSize: CGFloat = 32

    static let transportOptionsCollectionInsets = UIEdgeInsets(top: 6, left: 16, bottom: 0, right: -20)
    static let transportOptionsCollectionHeight: CGFloat = 44

    static let routePointsSpacing: CGFloat = 8

    static let routeStatusInsets = UIEdgeInsets(top: 8, left: 16, bottom: 0, right: -16)
    static let routeStatusStackSpacing: CGFloat = 4
    static let actionButtonWidthMultiplier: CGFloat = 1.5

    static let routePointsDiscoverabilityPadding: CGFloat = 20
    static let panGestureThreshold: CGFloat = 5
    static let meaningfulDragThreshold: CGFloat = 10
  }

  typealias StepsController = ModalPresentationStepsController<NavigationDashboardModalPresentationStep>

  // MARK: - UI Components

  let availableAreaView = SearchOnMapAreaView()
  private let grabberView = UIButton(type: .custom)
  private let closeButton = CircleImageButton()
  private var transportOptionsView = TransportOptionsView()
  private let estimatesStackView = UIStackView()
  private let routeControlsStackView = UIStackView()
  private let routeStatusStackView = UIStackView()
  private let contentScrollView = UIScrollView()
  private let contentStackView = UIStackView()
  private var presentationStep: NavigationDashboardModalPresentationStep = .hidden {
    didSet {
      grabberView.accessibilityLabel = presentationStep == .regular
        ? L("routing_accessibility_collapse_details") : L("routing_accessibility_expand_details")
      if presentationStep == .compact, oldValue != .compact {
        contentScrollView.setContentOffset(.zero, animated: false)
      }
    }
  }

  private let estimatesView = EstimatesView()
  private var needsInitialAccessibilityFocus = false
  private let transportTransitStepsView = TransportTransitStepsView()
  private let elevationProfileContainerView = UIView()
  private var elevationProfileViewController: ElevationProfileViewController?
  private var currentRouteElevationPreviewData: RouteElevationPreviewData?
  private var currentRouteElevationActivePointDistance: Double?
  private let reverseRoutePointsButton = UIButton(type: .system)
  private let settingsButton = UIButton(type: .system)
  private let settingsBadge = BadgeWithNumber()
  private var routePointsView = RoutePointsView()
  private let bottomActionsMenu = RouteActionsBottomMenuView()
  private var searchButton: UIButton!
  private var bookmarksButton: UIButton!
  private var saveRouteAsTrackButton: UIButton!
  private var actionButtonWidthConstraints: [NSLayoutConstraint] = []
  private let startRouteButton = StartRouteButton()
  private var navigationInfoView: NavigationInfoView!
  private var navigationControlView: NavigationControlView!
  private let impactGenerator = UIImpactFeedbackGenerator(style: .medium)
  private var internalScrollViewContentOffset: CGFloat = .zero

  var interactor: NavigationDashboard.Interactor?
  private var presentationStepStrategy = NavigationDashboardModalPresentationStepStrategy()
  private var presentationStepsController: StepsController!

  // MARK: - Init

  init() {
    super.init(nibName: nil, bundle: nil)
    configureModalPresentation()
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  // MARK: - Lifecycle

  override func loadView() {
    view = TouchTransparentView()
    guard let navigationInfoView = Bundle.main.loadNibNamed(Constants.navigationInfoViewXibName,
                                                            owner: nil,
                                                            options: nil)?.first as? NavigationInfoView,
      let navigationControlView = Bundle.main.loadNibNamed(Constants.navigationControlViewXibName,
                                                           owner: nil,
                                                           options: nil)?.first as? NavigationControlView
    else {
      fatalError("Failed to load NavigationInfoView or NavigationControlView from nib")
    }
    navigationInfoView.ownerView = view
    navigationControlView.ownerView = view
    navigationControlView.delegate = interactor?.delegate
    self.navigationInfoView = navigationInfoView
    self.navigationControlView = navigationControlView
  }

  override func viewDidLoad() {
    super.viewDidLoad()
    setupView()
    layout()
  }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    updatePresentationGeometry(presentationStep)
    updateBottomActionsMenuShadow()
  }

  private func updateBottomActionsMenuShadow() {
    let routePointsBottomPoint = routePointsView.convert(CGPoint(x: 0, y: routePointsView.contentHeight), to: view)
    bottomActionsMenu.setShadowVisible(routePointsBottomPoint.y > bottomActionsMenu.origin.y)
  }

  override func viewSafeAreaInsetsDidChange() {
    super.viewSafeAreaInsetsDidChange()
    guard availableAreaView.superview != nil else { return }
    updateFrameOfPresentedViewInContainerView()
  }

  override func traitCollectionDidChange(_ previousTraitCollection: UITraitCollection?) {
    super.traitCollectionDidChange(previousTraitCollection)
    updateFrameOfPresentedViewInContainerView()
  }

  override func viewWillTransition(to size: CGSize, with coordinator: any UIViewControllerTransitionCoordinator) {
    super.viewWillTransition(to: size, with: coordinator)
    coordinator.animate(alongsideTransition: { _ in
      self.updateFrameOfPresentedViewInContainerView()
    })
  }

  func add(to parentViewController: MapViewController) {
    parentViewController.addChild(self)
    parentViewController.view.insertSubview(view, belowSubview: parentViewController.placePageContainer)
    view.frame = parentViewController.view.bounds
    view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    view.setNeedsLayout()
    view.layoutIfNeeded()
    didMove(toParent: parentViewController)
  }

  // MARK: - Setup Views

  private func setupView() {
    view.backgroundColor = .clear
    setupAvailableView()
    setupGrabberView()
    setupCloseButton()
    setupEstimatesView()
    setupRouteStatusView()
    setupElevationProfileView()
    setupReverseRoutePointsButton()
    setupSettingsButton()
    setupBottomMenuActions()
    setupTransportOptionsView()
    setupRoutePointsView()
    setupGestureRecognizers()
    impactGenerator.prepare()
  }

  private func configureModalPresentation() {
    let stepsController = StepsController(presentedView: availableAreaView,
                                          containerViewController: self,
                                          stepStrategy: presentationStepStrategy,
                                          currentStep: .hidden,
                                          didUpdateHandler: presentationUpdateHandler)
    stepsController.didFinishStepAnimation = { [weak self] step in
      guard let self, step != .hidden, self.needsInitialAccessibilityFocus else { return }
      self.needsInitialAccessibilityFocus = false
      guard self.canReachRouteSummary, UIAccessibility.isVoiceOverRunning else { return }
      UIAccessibility.post(notification: .screenChanged, argument: self.estimatesView)
    }
    presentationStepsController = stepsController
  }

  private var presentationUpdateHandler: (StepsController.StepUpdate) -> Void {
    { [weak self] update in
      guard let self else { return }
      switch update {
      case .didClose:
        self.interactor?.process(.close)
      case .didUpdateFrame(let frame):
        self.interactor?.process(.updateVisibleAreaInsets(visibleAreaInsets(for: frame)))
      case .didUpdateStep(let step):
        self.presentationStep = step
        self.interactor?.process(.didUpdatePresentationStep(step))
      }
    }
  }

  private func visibleAreaInsets(for frame: CGRect) -> UIEdgeInsets {
    if view.usesTabletLayout {
      // The side panel stays on the physical left in RTL too.
      let isVisible = frame.minY < view.bounds.height
      return UIEdgeInsets(top: 0, left: isVisible ? frame.maxX : 0, bottom: 0, right: 0)
    }
    let isCompact = traitCollection.verticalSizeClass == .compact
    let bottom = isCompact ? 0 : frame.height - frame.origin.y
    return UIEdgeInsets(top: 0, left: 0, bottom: bottom, right: 0)
  }

  private func setupGestureRecognizers() {
    let panGestureRecognizer = UIPanGestureRecognizer(target: self, action: #selector(handlePan(_:)))
    panGestureRecognizer.delegate = self
    availableAreaView.addGestureRecognizer(panGestureRecognizer)
  }

  @objc
  private func handlePan(_ gesture: UIPanGestureRecognizer) {
    let didMeaningfullyDrag = abs(gesture.translation(in: availableAreaView).y) > Constants.meaningfulDragThreshold
    if didMeaningfullyDrag, presentationStepStrategy.shouldUseCompactDiscoverabilityOffset {
      presentationStepStrategy.shouldUseCompactDiscoverabilityOffset = false
    }
    presentationStepsController.handlePan(gesture)
  }

  private func setupAvailableView() {
    availableAreaView.setStyle(.modalSheetBackground)
    availableAreaView.accessibilityElementsHidden = true
  }

  private func setupGrabberView() {
    grabberView.setStyle(.grabber)
    grabberView.isAccessibilityElement = true
    grabberView.accessibilityTraits = .button
    grabberView.addTarget(self, action: #selector(toggleRouteDetails), for: .touchUpInside)
  }

  @objc private func toggleRouteDetails() {
    guard presentationStep != .hidden else { return }
    presentationStepStrategy.shouldUseCompactDiscoverabilityOffset = false
    presentationStepsController.setStep(presentationStep == .regular ? .compact : .regular)
  }

  private func setupCloseButton() {
    closeButton.setImage(UIImage(resource: .icClose))
    closeButton.accessibilityLabel = L("close")
    closeButton.addTarget(self, action: #selector(didTapCloseButton), for: .touchUpInside)
    closeButton.setStyle(.black)
  }

  private func setupEstimatesView() {
    estimatesStackView.axis = .horizontal
    estimatesStackView.distribution = .equalSpacing
    routeControlsStackView.axis = .horizontal
    routeControlsStackView.alignment = .center
    routeControlsStackView.spacing = 4
    routeControlsStackView.isLayoutMarginsRelativeArrangement = true
    routeControlsStackView.directionalLayoutMargins = NSDirectionalEdgeInsets(top: 0, leading: 0, bottom: 0, trailing: 4)
  }

  private func setupRouteStatusView() {
    routeStatusStackView.axis = .vertical
    routeStatusStackView.distribution = .equalSpacing
    routeStatusStackView.spacing = Constants.routeStatusStackSpacing
    transportTransitStepsView.onContentHeightChanged = { [weak self] in
      self?.view.setNeedsLayout()
    }
    contentScrollView.contentInsetAdjustmentBehavior = .never
    contentScrollView.delegate = self
    contentStackView.axis = .vertical
    contentStackView.spacing = Constants.routePointsSpacing
  }

  private func setupElevationProfileView() {
    elevationProfileContainerView.backgroundColor = .clear
    elevationProfileContainerView.isHidden = true
  }

  private func setupSettingsButton() {
    settingsButton.setStyle(.blue)
    settingsButton.setImage(UIImage(resource: .icMenuSettings), for: .normal)
    settingsButton.accessibilityLabel = L("driving_options_title")
    settingsButton.addTarget(self, action: #selector(didTapSettingsButton), for: .touchUpInside)
    settingsBadge.badgeAddTo(settingsButton)
    settingsBadge.isHidden = true
  }

  private func setupReverseRoutePointsButton() {
    reverseRoutePointsButton.setStyle(.blue)
    var configuration = UIButton.Configuration.plain()
    configuration.image = UIImage(resource: .icSwap)
    configuration.contentInsets = NSDirectionalEdgeInsets(top: 0, leading: 12, bottom: 0, trailing: 0)
    reverseRoutePointsButton.configuration = configuration
    reverseRoutePointsButton.accessibilityLabel = L("reverse_route")
    reverseRoutePointsButton.addTarget(self, action: #selector(didTapReverseRoutePointsButton), for: .touchUpInside)
  }

  private func setupTransportOptionsView() {
    transportOptionsView.interactor = interactor
    transportOptionsView.onPanGesture = { [weak self] gesture in
      self?.handlePan(gesture)
    }
  }

  private func setupBottomMenuActions() {
    func createButton(image: UIImage, action: Selector) -> UIButton {
      let button = UIButton()
      button.setStyle(.flatNormalGrayButtonBig)
      button.setImage(image, for: .normal)
      button.addTarget(self, action: action, for: .touchUpInside)
      button.translatesAutoresizingMaskIntoConstraints = false
      let width = button.widthAnchor.constraint(equalTo: button.heightAnchor, multiplier: Constants.actionButtonWidthMultiplier)
      actionButtonWidthConstraints.append(width)
      width.isActive = true
      return button
    }

    searchButton = createButton(image: UIImage(resource: .icMenuSearch), action: #selector(didTapSearchButton))
    searchButton.accessibilityLabel = L("search")
    bookmarksButton = createButton(image: UIImage(resource: .icMenuBookmarkList), action: #selector(didTapBookmarksButton))
    bookmarksButton.accessibilityLabel = L("bookmarks_and_tracks")
    saveRouteAsTrackButton = createButton(image: UIImage(resource: .ic24PxImport), action: #selector(didTapSaveRouteAsTrackButton))
    saveRouteAsTrackButton.accessibilityLabel = L("routing_accessibility_save_as_track")

    startRouteButton.addTarget(self, action: #selector(didTapStartRouteButton), for: .touchUpInside)

    bottomActionsMenu.addActionView(searchButton)
    bottomActionsMenu.addActionView(bookmarksButton)
    bottomActionsMenu.addActionView(saveRouteAsTrackButton)
    bottomActionsMenu.addActionView(startRouteButton)
  }

  private func setupRoutePointsView() {
    routePointsView.interactor = interactor
  }

  private func updateElevationProfile(with routeElevationPreviewData: RouteElevationPreviewData?,
                                      activePointDistance: Double?) {
    if routeElevationPreviewData === currentRouteElevationPreviewData {
      if activePointDistance != currentRouteElevationActivePointDistance {
        updateElevationActivePoint(activePointDistance)
      }
      elevationProfileContainerView.isHidden = routeElevationPreviewData == nil
      return
    }
    currentRouteElevationPreviewData = routeElevationPreviewData
    currentRouteElevationActivePointDistance = activePointDistance

    guard let routeElevationPreviewData, let state = ElevationProfileBuilder.makeRoutePreviewState(
      routeElevationPreviewData: routeElevationPreviewData,
      activePointDistance: activePointDistance ?? 0
    ) else {
      removeElevationProfileIfNeeded()
      elevationProfileContainerView.isHidden = true
      return
    }

    if let elevationProfileViewController {
      elevationProfileViewController.setPresentationStyle(.routePreview)
      elevationProfileViewController.presenter?.update(with: state)
      elevationProfileContainerView.isHidden = false
      return
    }

    let viewController = ElevationProfileBuilder.build(state: state,
                                                       delegate: interactor,
                                                       presentationStyle: .routePreview)
    addChild(viewController)
    elevationProfileContainerView.addSubview(viewController.view)
    viewController.view.translatesAutoresizingMaskIntoConstraints = false
    NSLayoutConstraint.activate([
      viewController.view.leadingAnchor.constraint(equalTo: elevationProfileContainerView.leadingAnchor),
      viewController.view.trailingAnchor.constraint(equalTo: elevationProfileContainerView.trailingAnchor),
      viewController.view.topAnchor.constraint(equalTo: elevationProfileContainerView.topAnchor),
      viewController.view.bottomAnchor.constraint(equalTo: elevationProfileContainerView.bottomAnchor),
    ])
    viewController.didMove(toParent: self)
    elevationProfileViewController = viewController
    elevationProfileContainerView.isHidden = false
  }

  private func removeElevationProfileIfNeeded() {
    guard let elevationProfileViewController else { return }
    elevationProfileViewController.willMove(toParent: nil)
    elevationProfileViewController.view.removeFromSuperview()
    elevationProfileViewController.removeFromParent()
    self.elevationProfileViewController = nil
    currentRouteElevationPreviewData = nil
    currentRouteElevationActivePointDistance = nil
  }

  // MARK: - Actions

  @objc
  private func didTapCloseButton() {
    interactor?.process(.close)
  }

  @objc
  private func didTapSettingsButton() {
    interactor?.process(.settingsButtonDidTap)
  }

  @objc
  private func didTapSearchButton() {
    impactGenerator.impactOccurred()
    interactor?.process(.searchButtonDidTap)
  }

  @objc
  private func didTapBookmarksButton() {
    impactGenerator.impactOccurred()
    interactor?.process(.bookmarksButtonDidTap)
  }

  @objc
  private func didTapSaveRouteAsTrackButton() {
    impactGenerator.impactOccurred()
    interactor?.process(.saveRouteAsTrackButtonDidTap)
  }

  @objc
  private func didTapReverseRoutePointsButton() {
    impactGenerator.impactOccurred()
    interactor?.process(.reverseRoutePoints)
  }

  @objc
  private func didTapStartRouteButton() {
    impactGenerator.impactOccurred()
    interactor?.process(.startButtonDidTap)
  }

  // MARK: - Layout

  private func layout() {
    view.addSubview(availableAreaView)
    availableAreaView.addSubview(grabberView)
    availableAreaView.addSubview(closeButton)
    availableAreaView.addSubview(transportOptionsView)

    estimatesStackView.addArrangedSubview(estimatesView)
    routeControlsStackView.addArrangedSubview(reverseRoutePointsButton)
    routeControlsStackView.addArrangedSubview(settingsButton)
    estimatesStackView.addArrangedSubview(routeControlsStackView)

    routeStatusStackView.addArrangedSubview(estimatesStackView)
    routeStatusStackView.addArrangedSubview(transportTransitStepsView)
    routeStatusStackView.addArrangedSubview(elevationProfileContainerView)
    contentStackView.addArrangedSubview(routeStatusStackView)
    contentStackView.addArrangedSubview(routePointsView)
    contentScrollView.addSubview(contentStackView)
    availableAreaView.addSubview(contentScrollView)
    view.addSubview(bottomActionsMenu)

    grabberView.translatesAutoresizingMaskIntoConstraints = false
    closeButton.translatesAutoresizingMaskIntoConstraints = false
    transportOptionsView.translatesAutoresizingMaskIntoConstraints = false
    contentScrollView.translatesAutoresizingMaskIntoConstraints = false
    contentStackView.translatesAutoresizingMaskIntoConstraints = false
    routeStatusStackView.translatesAutoresizingMaskIntoConstraints = false
    reverseRoutePointsButton.translatesAutoresizingMaskIntoConstraints = false
    settingsButton.translatesAutoresizingMaskIntoConstraints = false
    routePointsView.translatesAutoresizingMaskIntoConstraints = false
    bottomActionsMenu.translatesAutoresizingMaskIntoConstraints = false

    routeStatusStackView.setContentHuggingPriority(.defaultHigh, for: .vertical)
    closeButton.setContentHuggingPriority(.defaultHigh, for: .horizontal)
    settingsButton.setContentHuggingPriority(.defaultHigh, for: .horizontal)
    transportOptionsView.setContentCompressionResistancePriority(.defaultHigh, for: .vertical)

    NSLayoutConstraint.activate([
      grabberView.centerXAnchor.constraint(equalTo: availableAreaView.centerXAnchor),
      grabberView.widthAnchor.constraint(equalToConstant: Constants.grabberWidth),
      grabberView.topAnchor.constraint(equalTo: availableAreaView.topAnchor, constant: Constants.grabberTopInset),
      grabberView.heightAnchor.constraint(equalToConstant: Constants.grabberHeight),

      closeButton.trailingAnchor.constraint(equalTo: availableAreaView.safeAreaLayoutGuide.trailingAnchor, constant: Constants.closeButtonInsets.right),
      closeButton.topAnchor.constraint(equalTo: transportOptionsView.topAnchor, constant: Constants.closeButtonInsets.top),
      closeButton.widthAnchor.constraint(equalToConstant: Constants.closeButtonSize.width),
      closeButton.heightAnchor.constraint(equalToConstant: Constants.closeButtonSize.height),

      transportOptionsView.leadingAnchor.constraint(equalTo: availableAreaView.safeAreaLayoutGuide.leadingAnchor, constant: Constants.transportOptionsCollectionInsets.left),
      transportOptionsView.trailingAnchor.constraint(equalTo: closeButton.leadingAnchor, constant: Constants.transportOptionsCollectionInsets.right),
      transportOptionsView.topAnchor.constraint(equalTo: grabberView.bottomAnchor, constant: Constants.transportOptionsCollectionInsets.top),
      transportOptionsView.heightAnchor.constraint(equalToConstant: Constants.transportOptionsCollectionHeight),

      contentScrollView.leadingAnchor.constraint(equalTo: availableAreaView.leadingAnchor, constant: Constants.routeStatusInsets.left),
      contentScrollView.trailingAnchor.constraint(equalTo: availableAreaView.trailingAnchor, constant: Constants.routeStatusInsets.right),
      contentScrollView.topAnchor.constraint(equalTo: transportOptionsView.bottomAnchor, constant: Constants.routeStatusInsets.top),
      contentScrollView.bottomAnchor.constraint(equalTo: bottomActionsMenu.topAnchor)
        .withPriority(UILayoutPriority(999)),
      contentScrollView.heightAnchor.constraint(greaterThanOrEqualToConstant: 0),

      contentStackView.leadingAnchor.constraint(equalTo: contentScrollView.contentLayoutGuide.leadingAnchor),
      contentStackView.trailingAnchor.constraint(equalTo: contentScrollView.contentLayoutGuide.trailingAnchor),
      contentStackView.topAnchor.constraint(equalTo: contentScrollView.contentLayoutGuide.topAnchor),
      contentStackView.bottomAnchor.constraint(equalTo: contentScrollView.contentLayoutGuide.bottomAnchor),
      contentStackView.widthAnchor.constraint(equalTo: contentScrollView.frameLayoutGuide.widthAnchor),

      settingsButton.heightAnchor.constraint(equalToConstant: Constants.settingsButtonSize),
      settingsButton.widthAnchor.constraint(equalTo: settingsButton.heightAnchor),
      reverseRoutePointsButton.heightAnchor.constraint(equalToConstant: Constants.reverseRouteButtonSize),
      reverseRoutePointsButton.widthAnchor.constraint(equalTo: reverseRoutePointsButton.heightAnchor),

      bottomActionsMenu.leadingAnchor.constraint(equalTo: availableAreaView.leadingAnchor),
      bottomActionsMenu.trailingAnchor.constraint(equalTo: availableAreaView.trailingAnchor),
      bottomActionsMenu.bottomAnchor.constraint(equalTo: view.bottomAnchor),
    ])
    presentationStepsController.setInitialState()
  }

  private func updateFrameOfPresentedViewInContainerView() {
    presentationStepsController.updateFrame()
    view.layoutIfNeeded()
  }

  private var canReachRouteSummary: Bool {
    guard !availableAreaView.accessibilityElementsHidden,
          viewIfLoaded?.window?.windowScene?.activationState == .foregroundActive,
          let map = parent as? MapViewController,
          map.navigationController?.topViewController === map, map.presentedViewController == nil
    else { return false }
    return !map.alertController.isAlertDisplayed()
  }

  private func updatePresentationStep(_ step: NavigationDashboardModalPresentationStep) {
    view.layoutIfNeeded()
    updatePresentationGeometry(step)
  }

  private func updatePresentationGeometry(_ step: NavigationDashboardModalPresentationStep) {
    // Measure content independently of the current scroll offset.
    let contentTop = contentScrollView.frame.minY
    let regularHeight = contentTop + contentStackView.bounds.height
      + bottomActionsMenu.frame.height

    let compactBaseHeight = contentTop + routePointsView.origin.y
      + bottomActionsMenu.frame.height

    let estimatesBottom = contentTop + estimatesStackView.convert(CGPoint(x: .zero, y: estimatesStackView.bounds.maxY),
                                                                  to: contentStackView).y
    let estimatesHeight = estimatesBottom + bottomActionsMenu.frame.height

    let containerHeight = view.bounds.height
    let shouldShowEstimatesStep = !elevationProfileContainerView.isHidden && estimatesHeight < compactBaseHeight

    let hasContentSizeChanges =
      presentationStepStrategy.regularHeight != regularHeight ||
      presentationStepStrategy.compactBaseHeight != compactBaseHeight ||
      presentationStepStrategy.estimatesHeight != estimatesHeight ||
      presentationStepStrategy.shouldShowEstimatesStep != shouldShowEstimatesStep

    presentationStepStrategy.regularHeight = regularHeight
    presentationStepStrategy.compactBaseHeight = compactBaseHeight
    presentationStepStrategy.estimatesHeight = estimatesHeight
    presentationStepStrategy.compactDiscoverabilityOffset = Constants.routePointsDiscoverabilityPadding
    presentationStepStrategy.shouldShowEstimatesStep = shouldShowEstimatesStep

    let compactOrigin = presentationStepStrategy.frame(.compact, for: availableAreaView, in: self).minY
    let halfScreenOrigin = presentationStepStrategy.frame(.halfScreen, for: availableAreaView, in: self).minY
    let shouldShowHalfScreenStep = traitCollection.verticalSizeClass == .regular &&
      compactOrigin > halfScreenOrigin &&
      regularHeight > containerHeight * NavigationDashboardModalPresentationStepStrategy.halfScreenActivationHeightFactor
    let shouldForceContentFrameUpdate = hasContentSizeChanges ||
      presentationStepStrategy.shouldShowHalfScreenStep != shouldShowHalfScreenStep
    presentationStepStrategy.shouldShowHalfScreenStep = shouldShowHalfScreenStep

    let resolvedStep = presentationStepStrategy.resolvedStep(step)
    presentationStepsController.setStep(resolvedStep,
                                        forced: shouldForceContentFrameUpdate || resolvedStep != step)
  }

  private func close() {
    needsInitialAccessibilityFocus = false
    availableAreaView.accessibilityElementsHidden = true
    interactor?.invalidate()
    navigationControlView.isVisible = false
    bottomActionsMenu.setHidden(true)
    removeElevationProfileIfNeeded()
    willMove(toParent: nil)
    presentationStepsController.close { [weak self] in
      self?.view.removeFromSuperview()
      self?.removeFromParent()
    }
  }
}

// MARK: - UIGestureRecognizerDelegate

extension NavigationDashboardViewController: UIGestureRecognizerDelegate {
  func gestureRecognizerShouldBegin(_: UIGestureRecognizer) -> Bool {
    true
  }

  func gestureRecognizer(_ gestureRecognizer: UIGestureRecognizer, shouldRecognizeSimultaneouslyWith otherGestureRecognizer: UIGestureRecognizer) -> Bool {
    if gestureRecognizer is UIPanGestureRecognizer, otherGestureRecognizer is UIPanGestureRecognizer {
      // threshold is used to soften transition from the internal scroll zero content offset
      return internalScrollViewContentOffset < Constants.panGestureThreshold
    }
    return false
  }
}

// MARK: - SearchOnMapScrollViewDelegate

extension NavigationDashboardViewController: UIScrollViewDelegate {
  func scrollViewDidScroll(_ scrollView: UIScrollView) {
    let hasContainerReachedTheTop = Int(availableAreaView.frame.origin.y) <= Int(presentationStepsController.maxAvailableFrame.origin.y)
    let isScrollViewScrollingDown = scrollView.contentOffset.y <= 0
    let scrollViewHasZeroContentOffset = abs(internalScrollViewContentOffset) < Constants.panGestureThreshold
    let shouldLockScrollView =
      (scrollViewHasZeroContentOffset && hasContainerReachedTheTop && isScrollViewScrollingDown) ||
      (!hasContainerReachedTheTop && scrollViewHasZeroContentOffset)
    if shouldLockScrollView {
      scrollView.contentOffset.y = 0
    }
    internalScrollViewContentOffset = scrollView.contentOffset.y
    updateBottomActionsMenuShadow()
  }
}

// MARK: - Public Methods

extension NavigationDashboardViewController: NavigationDashboard.Rendering {
  func updateElevationActivePoint(_ distance: Double?) {
    currentRouteElevationActivePointDistance = distance
    elevationProfileViewController?.presenter?.updateActivePointDistance(distance ?? 0)
  }

  func render(_ viewModel: NavigationDashboard.ViewModel) {
    let isFollowTrackPlanning = viewModel.planningMode == .navigateTrack
    settingsButton.isHidden = isFollowTrackPlanning
    searchButton.isHidden = isFollowTrackPlanning
    bookmarksButton.isHidden = isFollowTrackPlanning
    saveRouteAsTrackButton.isHidden = isFollowTrackPlanning
    let actionWidthPriority: UILayoutPriority = isFollowTrackPlanning ? .defaultHigh : .required
    for constraint in actionButtonWidthConstraints where constraint.priority != actionWidthPriority {
      constraint.isActive = false
      constraint.priority = actionWidthPriority
      constraint.isActive = true
    }
    var routeResultAnnouncement: String?
    switch viewModel.dashboardState {
    case .closed:
      close()
      return

    case .navigation:
      navigationInfoView.onNavigationInfoUpdated(viewModel.entity)
      if let navigationSearchState = viewModel.navigationSearchState {
        navigationInfoView.setSearchState(navigationSearchState, animated: true)
      }
      navigationControlView.isVisible = true
      navigationControlView.onNavigationInfoUpdated(viewModel.entity)
      navigationControlView.setTrackRecordingState(viewModel.trackRecordingState)

    case .error:
      routeResultAnnouncement = estimatesView.setState(viewModel.estimatesState)
      transportTransitStepsView.setNavigationInfo(nil)
      updateElevationProfile(with: nil, activePointDistance: nil)
      saveRouteAsTrackButton.isEnabled = viewModel.isSaveRouteAsTrackEnabled
      navigationControlView.isVisible = false

    case .prepare, .ready, .planning:
      routePointsView.setRoutePoints(viewModel.routePoints)
      transportOptionsView.set(transportOptions: viewModel.transportOptions,
                               selectedRouterType: viewModel.routerType,
                               isFollowTrackPlanning: isFollowTrackPlanning)
      routeResultAnnouncement = estimatesView.setState(viewModel.estimatesState)
      transportTransitStepsView.setNavigationInfo(isFollowTrackPlanning ? nil : viewModel.entity)
      updateElevationProfile(with: viewModel.routeElevationPreviewData,
                             activePointDistance: viewModel.routeElevationActivePointDistance)
      elevationProfileViewController?.isChartZoomEnabled = !isFollowTrackPlanning
      elevationProfileViewController?.allowsTrackEntrySelection = isFollowTrackPlanning
      settingsButton.isEnabled = viewModel.routerType.hasRoutingSettings
      settingsBadge.isHidden = !viewModel.routingOptions.hasOptions
      settingsBadge.number = viewModel.routingOptions.enabledOptionsCount
      settingsButton.accessibilityValue = viewModel.routingOptions.enabledOptionsCount == 0
        ? nil
        : String(format: L("routing_accessibility_options_count"), viewModel.routingOptions.enabledOptionsCount)
      saveRouteAsTrackButton.isEnabled = viewModel.isSaveRouteAsTrackEnabled
      navigationControlView.isVisible = false

    case .hidden:
      break

    @unknown default:
      fatalError("Unknown dashboard state: \(viewModel.dashboardState)")
    }

    navigationInfoView.state = viewModel.navigationInfo.state
    navigationInfoView.availableArea = viewModel.navigationInfo.availableArea

    let isOpening = availableAreaView.accessibilityElementsHidden && viewModel.presentationStep != .hidden
    if isOpening || viewModel.presentationStep == .hidden {
      needsInitialAccessibilityFocus = isOpening
    }
    bottomActionsMenu.setHidden(viewModel.isBottomActionsMenuHidden)
    availableAreaView.accessibilityElementsHidden = viewModel.presentationStep == .hidden
    startRouteButton.setState(viewModel.startButtonState)
    reverseRoutePointsButton.isEnabled = viewModel.canReverseRoutePoints
    reverseRoutePointsButton.accessibilityValue = viewModel.routePoints.track?.destination

    presentationStep = viewModel.presentationStep
    updatePresentationStep(viewModel.presentationStep)
    // The opening focus reads the result itself if the build already finished.
    if let routeResultAnnouncement, !needsInitialAccessibilityFocus,
       canReachRouteSummary, UIAccessibility.isVoiceOverRunning {
      UIAccessibility.post(notification: .announcement, argument: routeResultAnnouncement)
    }
  }
}
