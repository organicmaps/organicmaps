protocol PlacePageViewProtocol: AnyObject {
  var interactor: PlacePageInteractorProtocol? { get set }
  var view: UIView! { get }

  func showNextStop()
  func scrollToReveal(_ anchor: UIView)
  func layoutIfNeeded()
  func updateWithLayout(_ layout: IPlacePageLayout)
  func showAlert(_ alert: UIAlertController)
}

final class PlacePageScrollView: UIScrollView {
  private enum Constants {
    /// Keeps the blur from the shadow's lower edge below the frame, even with the upward offset.
    static let bottomShadowHeight: CGFloat = 10
    /// Ignores sub-point leftovers of the scroll offset at the end of the content.
    static let hiddenContentTolerance: CGFloat = 1
  }

  /// Shows that a part of the content is hidden under the action bar.
  private let bottomShadowView = RectShadowView()

  override func awakeFromNib() {
    super.awakeFromNib()
    // The view sits right below the frame, which clips the shadow to the part that falls on the content.
    bottomShadowView.setStyle(.ppActionBarShadowView)
    bottomShadowView.isHidden = true
    bottomShadowView.translatesAutoresizingMaskIntoConstraints = false
    addSubview(bottomShadowView)
    NSLayoutConstraint.activate([
      bottomShadowView.leadingAnchor.constraint(equalTo: frameLayoutGuide.leadingAnchor),
      bottomShadowView.trailingAnchor.constraint(equalTo: frameLayoutGuide.trailingAnchor),
      bottomShadowView.topAnchor.constraint(equalTo: frameLayoutGuide.bottomAnchor),
      bottomShadowView.heightAnchor.constraint(equalToConstant: Constants.bottomShadowHeight),
    ])
  }

  /// Runs on every scroll frame and after the content or the frame changes size.
  override func layoutSubviews() {
    super.layoutSubviews()
    let isHidden = contentSize.height - bounds.maxY <= Constants.hiddenContentTolerance
    guard bottomShadowView.isHidden != isHidden else { return }
    bottomShadowView.setHidden(isHidden)
  }

  override func point(inside point: CGPoint, with _: UIEvent?) -> Bool {
    point.y > 0
  }

  override func scrollRectToVisible(_ rect: CGRect, animated: Bool) {
    guard isScrollEnabled else { return }
    super.scrollRectToVisible(rect, animated: animated)
  }
}

/// With an explicit path, Core Animation draws the shadow without an offscreen pass for the layer's alpha.
private final class RectShadowView: UIView {
  override func layoutSubviews() {
    super.layoutSubviews()
    layer.shadowPath = UIBezierPath(rect: bounds).cgPath
  }
}

@objc final class PlacePageViewController: UIViewController {
  private enum Constants {
    static let additionalPreviewOffset: CGFloat = 80
    static let additionalRevealOffset: CGFloat = 12
    static let fastSwipeDownVelocity: CGFloat = -3.0
    static let fastSwipeUpVelocity: CGFloat = 2.0
  }

  @IBOutlet private var scrollView: PlacePageScrollView!
  @IBOutlet private var scrollViewTopConstraint: NSLayoutConstraint!
  @IBOutlet private var stackView: UIStackView!
  @IBOutlet private var actionBarContainerView: UIView!
  @IBOutlet private var panGesture: UIPanGestureRecognizer!

  private let headerStackView = UIStackView()
  private let backgroundView = UIView()
  private var beginDragging = false
  private var previousTraitCollection: UITraitCollection?
  private var appliedTabletLayout: Bool?
  private var appliedSheetSize: CGSize?
  private var scrollSteps: [PlacePageState] = []
  private var currentScrollContentOffset: CGPoint?
  private var previousScrollContentOffset: CGPoint?
  private var userDefinedStep: PlacePageState?
  private var isNavigationBarVisible: Bool { layout?.navigationBar?.parent === self }
  private var isFirstOpening = true
  private var didFinishOpening = false
  private var didResolveInitialAccessibilityFocus = false
  private var isVisible: Bool = false
  private var closingAnimator: UIViewPropertyAnimator?

  private var usesTabletLayout: Bool { view.usesTabletLayout }

  var layout: IPlacePageLayout!
  var interactor: PlacePageInteractorProtocol?
  var isPreviewPlus: Bool = false

  // MARK: - VC Lifecycle

  override func viewDidLoad() {
    super.viewDidLoad()

    MWMKeyboard.add(self)

    setupView()
    setupLayout(layout)
  }

  override func viewWillLayoutSubviews() {
    super.viewWillLayoutSubviews()
    let usesTabletLayout = usesTabletLayout
    scrollViewTopConstraint.constant = usesTabletLayout ? -view.safeAreaInsets.top : 0
    scrollView.contentInsetAdjustmentBehavior = usesTabletLayout ? .never : .automatic
  }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    updatePresentationAfterLayout()
    updateBackgroundViewFrame()
  }

  override func viewDidAppear(_ animated: Bool) {
    super.viewDidAppear(animated)
    isVisible = true
    updatePreviewOffset { [weak self] in
      guard let self else { return }
      self.didFinishOpening = true
      self.postInitialAccessibilityFocusIfReady()
    }
  }

  @objc func prepareAccessibilityFocusForNewSelection() {
    didFinishOpening = false
    didResolveInitialAccessibilityFocus = false
  }

  @objc func postInitialAccessibilityFocusIfReady() {
    guard !didResolveInitialAccessibilityFocus, didFinishOpening, isVisible, closingAnimator == nil,
          view.window != nil, let map = parent as? MapViewController,
          map.navigationController?.topViewController === map, !map.bookmarksCoordinator.isReturningToMap
    else { return }

    didResolveInitialAccessibilityFocus = true
    let header = isNavigationBarVisible ? layout.navigationBar as? PlacePageHeaderViewController : layout.headerViewController
    guard UIAccessibility.isVoiceOverRunning, UIApplication.shared.applicationState == .active,
          map.presentedViewController == nil, !map.alertController.isAlertDisplayed(),
          layout.headerViewController.presentedViewController == nil,
          let header, header.presentedViewController == nil else { return }
    UIAccessibility.post(notification: .screenChanged, argument: header.accessibilityTitle)
  }

  override func viewWillDisappear(_ animated: Bool) {
    super.viewWillDisappear(animated)
    currentScrollContentOffset = scrollView.contentOffset
    isVisible = false
  }

  // MARK: - Actions

  override func accessibilityPerformEscape() -> Bool {
    guard closingAnimator == nil, let interactor else { return false }
    interactor.close()
    return true
  }

  @IBAction func onPan(gesture: UIPanGestureRecognizer) {
    let xOffset = gesture.translation(in: view.superview).x
    gesture.setTranslation(CGPoint.zero, in: view.superview)
    let outwardDirection: CGFloat = view.effectiveUserInterfaceLayoutDirection == .rightToLeft ? 1 : -1
    let outwardDistance = max(0, (view.minX + xOffset) * outwardDirection)
    view.minX = outwardDistance * outwardDirection
    let alpha = max(0, 1 - outwardDistance / view.width)
    view.alpha = alpha

    let state = gesture.state
    if state == .ended || state == .cancelled {
      if alpha < 0.8 {
        interactor?.close()
      } else {
        UIView.animate(withDuration: AppConstants.defaultAnimationDuration) {
          self.view.minX = 0
          self.view.alpha = 1
        }
      }
    }
  }

  // MARK: - Private methods

  private func updatePresentationAfterLayout() {
    let usesTabletLayout = usesTabletLayout
    let previousTraits = previousTraitCollection
    previousTraitCollection = traitCollection
    let presentationChanged = appliedTabletLayout != usesTabletLayout
    let sizeClassChanged = previousTraits?.verticalSizeClass != traitCollection.verticalSizeClass ||
      (!usesTabletLayout && previousTraits?.horizontalSizeClass != traitCollection.horizontalSizeClass)
    // A narrower sheet wraps the text, so the stops change with the width too.
    let sheetSizeChanged = !usesTabletLayout && appliedSheetSize != scrollView.size
    guard presentationChanged || sizeClassChanged || sheetSizeChanged else { return }
    appliedTabletLayout = usesTabletLayout
    appliedSheetSize = usesTabletLayout ? nil : scrollView.size

    // Changing the inset can move the offset. Install the new range before applying a stop.
    if presentationChanged, usesTabletLayout {
      previousScrollContentOffset = nil
      scrollView.contentInset = .zero
    } else if sheetSizeChanged {
      scrollView.contentInset.top = scrollView.height
    }
    if presentationChanged {
      panGesture.isEnabled = usesTabletLayout
      updateActionBarCorners(usesTabletLayout: usesTabletLayout)
    }
    // viewDidAppear measures the first stops.
    guard previousTraits != nil, closingAnimator == nil, !scrollSteps.isEmpty else { return }

    updateSteps()
    if usesTabletLayout {
      // The side panel has no stops, so it keeps its scroll position unless it replaces the sheet.
      if presentationChanged {
        scrollView.contentOffset = .zero
        interactor?.updateVisibleAreaInsets(.zero, updatingViewport: true)
      }
      return
    }
    // A hardware keyboard leaves the whole sheet visible while editing.
    if layout.headerViewController.isEditingTitle, MWMKeyboard.keyboardHeight() > 0 {
      updateContentOffsetForTitleEditing()
    } else if presentationChanged {
      // The side panel has no stops, so the sheet shows the full place page.
      showStop(.full, animated: false)
    } else {
      restoreSheetPosition(scrollOffset: scrollView.contentOffset.y)
    }
    updateTopBound(view.height + scrollView.contentOffset.y)
  }

  private func updateSteps() {
    layoutIfNeeded()
    updateBackgroundViewFrame()
    scrollSteps = layout.calculateSteps(inScrollView: scrollView,
                                        compact: traitCollection.verticalSizeClass == .compact)
  }

  private func findNextStop(_ offset: CGFloat, velocity: CGFloat) -> PlacePageState {
    if velocity == 0 {
      return findNearestStop(offset)
    }

    var result: PlacePageState
    if velocity < 0 {
      guard let first = scrollSteps.first else { return .closed(-scrollView.height) }
      result = first
      for item in scrollSteps.suffix(from: 1) {
        if offset > item.offset {
          result = item
        }
      }
    } else {
      guard let last = scrollSteps.last else { return .closed(-scrollView.height) }
      result = last
      for item in scrollSteps.reversed().suffix(from: 1) {
        if offset < item.offset {
          result = item
        }
      }
    }

    return result
  }

  private func setupView() {
    view.insertSubview(backgroundView, at: 0)
    backgroundView.setStyle(.ppBackgroundView)

    scrollView.decelerationRate = .fast
    scrollView.setStyle(.ppView)

    headerStackView.axis = .vertical
    headerStackView.distribution = .fill

    stackView.backgroundColor = .clear
  }

  private func updateActionBarCorners(usesTabletLayout: Bool) {
    let bottomCorners: CACornerMask = [.layerMinXMaxYCorner, .layerMaxXMaxYCorner]
    actionBarContainerView.layer.setCornerRadius(.modalSheet, maskedCorners: usesTabletLayout ? bottomCorners : [])
    actionBarContainerView.layer.masksToBounds = usesTabletLayout
  }

  private func setupLayout(_ layout: IPlacePageLayout) {
    let showSeparator = layout.sectionSpacing > 0
    stackView.spacing = layout.sectionSpacing
    fillHeader(with: layout.headerViewControllers)
    fillBody(with: layout.bodyViewControllers, showSeparator: showSeparator)
    layout.headerViewController.view.accessibilityElementsHidden = isNavigationBarVisible

    layout.headerViewController.didStartEditingTitle = { [weak self] isEditing in
      self?.scrollView.isScrollEnabled = !isEditing
    }
    layout.headerViewController.didChangeEditedTitle = { [weak self] in
      self?.updateContentOffsetForTitleEditing()
    }

    scrollView.isScrollEnabled = true
    // Keep only an active drag: its release re-targets with the new steps.
    // isDragging alone stays true while decelerating.
    beginDragging = scrollView.isTracking && scrollView.isDragging
    addActionBar(layout.actionBar)
  }

  private func fillHeader(with viewControllers: [UIViewController]) {
    viewControllers.forEach { [self] viewController in
      if !stackView.arrangedSubviews.contains(headerStackView) {
        stackView.addArrangedSubview(headerStackView)
      }
      headerStackView.addArrangedSubview(viewController.view)
    }
  }

  private func fillBody(with viewControllers: [UIViewController], showSeparator: Bool = true) {
    // A section draws both lines of the gap above it, the upper one outside its bounds at the top of the gap: neither
    // the content nor the preview ends with a line at the action bar, and a hidden section takes its gap and lines.
    let upperLineInsets = UIEdgeInsets(top: -stackView.spacing, left: 0, bottom: 0, right: 0)
    viewControllers.forEach { [self] viewController in
      addChild(viewController)
      stackView.addArrangedSubview(viewController.view)
      viewController.didMove(toParent: self)
      if showSeparator {
        viewController.view.addSeparator(.top)
        viewController.view.addSeparator(.top, insets: upperLineInsets)
      }
    }
  }

  private func cleanupLayout() {
    guard let layout else { return }
    let childViewControllers = [layout.actionBar, layout.navigationBar].compactMap { $0 } + layout.headerViewControllers + layout.bodyViewControllers
    for childViewController in childViewControllers {
      childViewController.willMove(toParent: nil)
      childViewController.view.removeFromSuperview()
      childViewController.removeFromParent()
    }
    headerStackView.arrangedSubviews.forEach { $0.removeFromSuperview() }
    stackView.arrangedSubviews.forEach { $0.removeFromSuperview() }
  }

  private func findNearestStop(_ offset: CGFloat) -> PlacePageState {
    var result = scrollSteps[0]
    for ppState in scrollSteps.suffix(from: 1) {
      if abs(result.offset - offset) > abs(ppState.offset - offset) {
        result = ppState
      }
    }
    return result
  }

  private func addActionBar(_ actionBarViewController: UIViewController) {
    addChild(actionBarViewController)
    actionBarViewController.view.translatesAutoresizingMaskIntoConstraints = false
    actionBarContainerView.addSubview(actionBarViewController.view)
    actionBarViewController.didMove(toParent: self)
    NSLayoutConstraint.activate([
      actionBarViewController.view.leadingAnchor.constraint(equalTo: actionBarContainerView.leadingAnchor),
      actionBarViewController.view.topAnchor.constraint(equalTo: actionBarContainerView.topAnchor),
      actionBarViewController.view.trailingAnchor.constraint(equalTo: actionBarContainerView.trailingAnchor),
      actionBarViewController.view.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor),
    ])
  }

  private func addNavigationBar(_ header: UIViewController) {
    header.view.translatesAutoresizingMaskIntoConstraints = false
    view.addSubview(header.view)
    addChild(header)
    NSLayoutConstraint.activate([
      header.view.leadingAnchor.constraint(equalTo: view.leadingAnchor),
      header.view.topAnchor.constraint(equalTo: view.topAnchor),
      header.view.trailingAnchor.constraint(equalTo: view.trailingAnchor),
    ])
  }

  private func scrollTo(_ point: CGPoint, animated: Bool = true, forced: Bool = false, completion: (() -> Void)? = nil) {
    if usesTabletLayout || beginDragging, !forced {
      completion?()
      return
    }
    if forced {
      beginDragging = true
    }
    let contentOffset = CGPoint(x: point.x, y: min(scrollView.contentSize.height - scrollView.height, point.y))
    let bound = view.frame.height + contentOffset.y
    if animated {
      if isFirstOpening {
        updateTopBound(bound)
        isFirstOpening = false
      }
      ModalPresentationAnimator.animate(animations: { [weak scrollView] in
        scrollView?.contentOffset = contentOffset
        self.updateBackgroundViewFrame()
        self.layoutIfNeeded()
      }, completion: { complete in
        if complete {
          completion?()
        }
      })
    } else {
      scrollView?.contentOffset = contentOffset
      updateBackgroundViewFrame()
      completion?()
    }
  }

  private func showStop(_ stop: PlacePageState, animated: Bool) {
    scrollTo(CGPoint(x: 0, y: stop.offset), animated: animated, forced: true)
    userDefinedStep = stop
  }

  /// Shows the position the user left in the current size: the opening one until they move the place page, otherwise
  /// the same kind of stop or, at the full stop, the same scroll offset clamped to the content end.
  private func restoreSheetPosition(scrollOffset: CGFloat) {
    let offset: CGFloat
    switch userDefinedStep {
    case nil:
      offset = openingOffset()
    case .full:
      offset = max(0, scrollOffset)
    case let stop?:
      // Keep the chosen extended preview even while landscape can only show the regular preview.
      offset = (stop.counterpart(in: scrollSteps) ?? .full).offset
    }
    scrollTo(CGPoint(x: 0, y: offset), animated: false, forced: true)
  }

  /// The preview shows a part of the next section, or the opening anchor, to show that there is more.
  private func openingOffset() -> CGFloat {
    var offset = isPreviewPlus ? scrollSteps[2].offset : scrollSteps[1].offset + Constants.additionalPreviewOffset
    if let anchor = layout.openingAnchor {
      // As with the preview, a part of the next section shows that there is more, but not past the full place page.
      let anchorOffset = scrollView.convert(anchor.bounds, from: anchor).maxY - scrollView.height
      offset = max(offset, min(anchorOffset + Constants.additionalPreviewOffset, PlacePageState.full.offset))
    }
    return offset
  }

  private func updateTopBound(_ bound: CGFloat, updatingViewport: Bool = true) {
    if !usesTabletLayout {
      let isCompact = traitCollection.verticalSizeClass == .compact
      let insets = UIEdgeInsets(top: 0, left: 0, bottom: isCompact ? 0 : bound, right: 0)
      interactor?.updateVisibleAreaInsets(insets, updatingViewport: updatingViewport)
    }
  }

  private func updateBackgroundViewFrame() {
    backgroundView.frame = CGRect(x: 0,
                                  y: max(scrollView.origin.y, -scrollView.contentOffset.y),
                                  width: scrollView.width,
                                  height: stackView.height + actionBarContainerView.height)
  }
}

// MARK: - PlacePageViewProtocol

extension PlacePageViewController: PlacePageViewProtocol {
  func layoutIfNeeded() {
    guard layout != nil else { return }
    view.layoutIfNeeded()
  }

  func updateWithLayout(_ layout: IPlacePageLayout) {
    currentScrollContentOffset = scrollView.contentOffset
    cleanupLayout()
    self.layout = layout
    setupLayout(layout)
    updatePreviewOffset()
    // A kept offset doesn't call scrollViewDidScroll, so pin the new header here.
    onOffsetChanged(scrollView.contentOffset.y)
  }

  func updatePreviewOffset(completion: (() -> Void)? = nil) {
    updateSteps()
    guard !beginDragging, isVisible else {
      completion?()
      return
    }
    let estimatedYOffset = openingOffset()
    var offset = CGPoint(x: 0, y: estimatedYOffset)
    if let userDefinedStep {
      switch userDefinedStep {
      case .preview, .previewPlus:
        offset.y = (userDefinedStep.counterpart(in: scrollSteps) ?? .full).offset
      case .full:
        offset.y = currentScrollContentOffset?.y ?? scrollSteps.last?.offset ?? 0
      case .closed:
        break
      }
    } else if let currentScrollContentOffset {
      // Keep previous offset during layout update if possible.
      offset.y = max(estimatedYOffset, currentScrollContentOffset.y)
    }
    scrollTo(offset, completion: completion)
  }

  func showNextStop() {
    guard scrollView.isScrollEnabled else { return }
    if let nextStop = scrollSteps.last(where: { $0.offset > scrollView.contentOffset.y }) {
      showStop(nextStop, animated: true)
    }
  }

  func scrollToReveal(_ anchor: UIView) {
    guard !usesTabletLayout, scrollView.isScrollEnabled else { return }
    let bottomY = scrollView.convert(anchor.bounds, from: anchor).maxY
    let offset = CGPoint(x: 0, y: bottomY - scrollView.height + Constants.additionalRevealOffset)
    scrollTo(offset, forced: true)
  }

  @objc
  func close(completion: @escaping (() -> Void)) {
    // The completion removes the current Place Page, so it must run only once.
    guard closingAnimator?.state != .active else { return }
    view.isUserInteractionEnabled = false
    updateTopBound(.zero)
    closingAnimator = ModalPresentationAnimator.animate(
      animations: {
        if self.usesTabletLayout {
          self.view.alpha = 0
        } else {
          let frame = self.view.frame.offsetBy(dx: 0, dy: self.view.height - self.stackView.convert(self.stackView.origin, to: self.view).y)
          self.view.frame = frame
        }
      },
      completion: { _ in
        self.closingAnimator = nil
        self.interactor?.didClose()
        self.interactor = nil
        MWMKeyboard.remove(self)
        completion()
      }
    )
  }

  @objc
  func finishClosingIfNeeded() {
    guard let closingAnimator, closingAnimator.state == .active else { return }
    closingAnimator.stopAnimation(false)
    closingAnimator.finishAnimation(at: .end)
  }

  func showAlert(_ alert: UIAlertController) {
    present(alert, animated: true)
  }
}

// MARK: - UIScrollViewDelegate

extension PlacePageViewController: UIScrollViewDelegate {
  func scrollViewDidScroll(_ scrollView: UIScrollView) {
    currentScrollContentOffset = scrollView.contentOffset

    if scrollView.contentOffset.y < -scrollView.height + 1,
       scrollView.isTracking, scrollView.isDragging, !layout.headerViewController.isEditingTitle {
      interactor?.close()
    }
    let bound = view.height + scrollView.contentOffset.y
    updateTopBound(bound, updatingViewport: false) // Skip updating viewport on every drag.
    onOffsetChanged(scrollView.contentOffset.y)
    updateBackgroundViewFrame()
  }

  func scrollViewWillBeginDragging(_: UIScrollView) {
    beginDragging = true
  }

  func scrollViewWillEndDragging(_ scrollView: UIScrollView,
                                 withVelocity velocity: CGPoint,
                                 targetContentOffset: UnsafeMutablePointer<CGPoint>) {
    if velocity.y < Constants.fastSwipeDownVelocity {
      interactor?.close()
      return
    }

    guard let lastStop = scrollSteps.last else { return }
    let isFullyExpanded = isNavigationBarVisible || scrollView.contentOffset.y >= lastStop.offset

    if velocity.y > Constants.fastSwipeUpVelocity, !isFullyExpanded {
      showStop(lastStop, animated: true)
      return
    }

    if targetContentOffset.pointee.y > lastStop.offset {
      // Scrolling inside the content keeps the full stop.
      userDefinedStep = lastStop
      return
    }

    let nextStep = findNextStop(scrollView.contentOffset.y, velocity: velocity.y)
    if case .closed = nextStep, !usesTabletLayout, !layout.headerViewController.isEditingTitle {
      targetContentOffset.pointee = scrollView.contentOffset
      interactor?.close()
      return
    }
    targetContentOffset.pointee = CGPoint(x: 0, y: nextStep.offset)
    userDefinedStep = nextStep
  }

  private func onOffsetChanged(_ offset: CGFloat) {
    setNavigationBarVisible(offset > 0)
  }

  private func setNavigationBarVisible(_ visible: Bool) {
    guard visible != isNavigationBarVisible, let navigationBar = layout?.navigationBar else { return }
    layout?.headerViewController.view.accessibilityElementsHidden = visible
    if visible {
      addNavigationBar(navigationBar)
    } else {
      navigationBar.removeFromParent()
      navigationBar.view.removeFromSuperview()
    }
  }

  private func updateContentOffsetForTitleEditing() {
    guard !usesTabletLayout else { return }
    let keyboardHeight = MWMKeyboard.keyboardHeight()
    var yOffset: CGFloat?
    if keyboardHeight > 0 {
      let yOffsetFromKeyboard = layout.headerViewController.view.height
      let visibleScrollHeight = scrollView.frame.height + actionBarContainerView.frame.height - keyboardHeight
      yOffset = yOffsetFromKeyboard - visibleScrollHeight
      if previousScrollContentOffset == nil {
        previousScrollContentOffset = scrollView.contentOffset
      }
    } else if let previousScrollContentOffset {
      // The size could change while editing, so measure the position again.
      self.previousScrollContentOffset = nil
      scrollView.contentInset.bottom = 0
      restoreSheetPosition(scrollOffset: previousScrollContentOffset.y)
      return
    }

    guard let yOffset else { return }

    let bottomInset = max(0, keyboardHeight - actionBarContainerView.frame.height)
    scrollView.contentInset.bottom = bottomInset

    let minOffset = -scrollView.adjustedContentInset.top
    let maxOffset = max(minOffset, scrollView.contentSize.height + scrollView.adjustedContentInset.bottom - scrollView.height)
    let contentOffset = CGPoint(x: 0, y: min(maxOffset, max(minOffset, yOffset)))
    scrollView.contentOffset = contentOffset
    currentScrollContentOffset = contentOffset
    updateBackgroundViewFrame()
  }
}

// MARK: - MWMKeyboardObserver

extension PlacePageViewController: MWMKeyboardObserver {
  func onKeyboardWillAnimate() {}

  func onKeyboardAnimation() {
    guard isVisible else { return }
    updateContentOffsetForTitleEditing()
  }
}
