private final class MapPointPickerContentView: TouchTransparentView {
  var onAccessibilityScroll: ((UIAccessibilityScrollDirection) -> Bool)?

  override func accessibilityScroll(_ direction: UIAccessibilityScrollDirection) -> Bool {
    onAccessibilityScroll?(direction) ?? false
  }
}

private final class MapPointPickerDoneButton: UIButton {
  override var accessibilityValue: String? {
    get {
      let center = FrameworkHelper.mercatorViewportCenter()
      return FrameworkHelper.address(at: center) ?? FrameworkHelper.formattedCoordinates(at: center)
    }
    set { super.accessibilityValue = newValue }
  }
}

@objcMembers
final class MapPointPickerViewController: UIViewController {
  private enum Constants {
    static let navigationBarHeight: CGFloat = 44
    static let buttonHorizontalInset: CGFloat = 16
    static let hintInsets = UIEdgeInsets(top: 12, left: 20, bottom: 12, right: 20)
    static let accessibilityPanStep: CGFloat = 0.25
    static let accessibilityPanTimeout: TimeInterval = 0.5
  }

  var doneHandler: ((CGPoint) -> Void)?
  var cancelHandler: (() -> Void)?

  private let pickerTitle: String
  private let hint: String
  private let enableBounds: Bool
  private let initialMercatorPosition: NSValue?
  private let shouldChangeViewport: Bool

  private let headerView = UIView()
  private let navigationBarView = UIView()
  private let titleLabel = UILabel()
  private let hintLabel = UILabel()
  private let cancelButton = UIButton(type: .system)
  private let doneButton = MapPointPickerDoneButton(type: .system)
  private var isChoosePositionModeActive = false
  private var isDismissing = false
  private var dismissalCompletion: (() -> Void)?
  private var accessibilityPanTimeout: DispatchWorkItem?
  private var shouldConfirmAfterPan = false

  init(title: String,
       hint: String,
       enableBounds: Bool,
       initialMercatorPosition: NSValue?,
       shouldChangeViewport: Bool) {
    pickerTitle = title
    self.hint = hint
    self.enableBounds = enableBounds
    self.initialMercatorPosition = initialMercatorPosition
    self.shouldChangeViewport = shouldChangeViewport
    super.init(nibName: nil, bundle: nil)
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  override func loadView() {
    let contentView = MapPointPickerContentView()
    contentView.onAccessibilityScroll = { [weak self] direction in
      self?.panForAccessibility(direction) ?? false
    }
    view = contentView
  }

  override func viewDidLoad() {
    super.viewDidLoad()
    setupViews()
    layoutViews()
  }

  deinit {
    stopChoosePositionMode()
  }

  func present(in parentViewController: UIViewController) {
    parentViewController.addChild(self)
    view.frame = parentViewController.view.bounds
    view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    parentViewController.view.addSubview(view)
    didMove(toParent: parentViewController)

    // Keep zoom and recenter controls available while positioning the crosshair.
    // Cross-platform alignment is tracked in https://github.com/organicmaps/organicmaps/issues/13602.
    startChoosePositionMode()
    view.layoutIfNeeded()
    headerView.transform = CGAffineTransform(translationX: 0, y: -headerView.bounds.height)
    UIView.animate(withDuration: AppConstants.defaultAnimationDuration, animations: {
      self.headerView.transform = .identity
    }, completion: { _ in
      guard self.parent != nil, !self.isDismissing else { return }
      UIAccessibility.post(notification: .screenChanged, argument: self.titleLabel)
    })
    parentViewController.setNeedsStatusBarAppearanceUpdate()
  }

  func close() {
    dismiss(completion: nil)
  }

  private func setupViews() {
    headerView.setStyle(.menuBackground)
    navigationBarView.setStyle(.primaryBackground)

    titleLabel.text = pickerTitle
    titleLabel.accessibilityTraits.insert(.header)
    titleLabel.textAlignment = .center
    titleLabel.configureSingleLineAutoScaling()
    titleLabel.setContentCompressionResistancePriority(.defaultLow, for: .horizontal)
    titleLabel.setStyle(.navigationBarItem)

    hintLabel.text = hint
    hintLabel.textAlignment = .center
    hintLabel.numberOfLines = 0
    hintLabel.setFontStyle(.regular12, color: .blackSecondary)

    configure(button: cancelButton, title: L("cancel"), action: #selector(cancelButtonDidTap))
    configure(button: doneButton, title: L("done"), action: #selector(doneButtonDidTap))
    doneButton.accessibilityHint = L("routing_accessibility_choose_on_map_hint")
  }

  private func configure(button: UIButton, title: String, action: Selector) {
    button.setTitle(title, for: .normal)
    button.setStyle(.navigationBarItem)
    button.widthAnchor.constraint(greaterThanOrEqualToConstant: Constants.navigationBarHeight).isActive = true
    button.addTarget(self, action: action, for: .touchUpInside)
  }

  private func layoutViews() {
    view.addSubview(headerView)
    headerView.addSubview(navigationBarView)
    headerView.addSubview(hintLabel)
    navigationBarView.addSubview(cancelButton)
    navigationBarView.addSubview(titleLabel)
    navigationBarView.addSubview(doneButton)

    for item in [headerView, navigationBarView, hintLabel, cancelButton, titleLabel, doneButton] {
      item.translatesAutoresizingMaskIntoConstraints = false
    }

    NSLayoutConstraint.activate([
      headerView.topAnchor.constraint(equalTo: view.topAnchor),
      headerView.leadingAnchor.constraint(equalTo: view.leadingAnchor),
      headerView.trailingAnchor.constraint(equalTo: view.trailingAnchor),

      navigationBarView.topAnchor.constraint(equalTo: headerView.topAnchor),
      navigationBarView.leadingAnchor.constraint(equalTo: headerView.leadingAnchor),
      navigationBarView.trailingAnchor.constraint(equalTo: headerView.trailingAnchor),
      navigationBarView.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor,
                                                constant: Constants.navigationBarHeight),

      cancelButton.leadingAnchor.constraint(equalTo: navigationBarView.leadingAnchor,
                                            constant: Constants.buttonHorizontalInset),
      cancelButton.bottomAnchor.constraint(equalTo: navigationBarView.bottomAnchor),
      cancelButton.heightAnchor.constraint(greaterThanOrEqualToConstant: Constants.navigationBarHeight),

      doneButton.trailingAnchor.constraint(equalTo: navigationBarView.trailingAnchor,
                                           constant: -Constants.buttonHorizontalInset),
      doneButton.bottomAnchor.constraint(equalTo: navigationBarView.bottomAnchor),
      doneButton.heightAnchor.constraint(greaterThanOrEqualToConstant: Constants.navigationBarHeight),

      // Keep centering below the title's compression resistance (250) so it shifts before shrinking.
      titleLabel.centerXAnchor.constraint(equalTo: navigationBarView.centerXAnchor)
        .withPriority(UILayoutPriority(249)),
      titleLabel.centerYAnchor.constraint(equalTo: cancelButton.centerYAnchor),
      titleLabel.leadingAnchor.constraint(greaterThanOrEqualTo: cancelButton.trailingAnchor, constant: 8),
      titleLabel.trailingAnchor.constraint(lessThanOrEqualTo: doneButton.leadingAnchor, constant: -8),

      hintLabel.topAnchor.constraint(equalTo: navigationBarView.bottomAnchor, constant: Constants.hintInsets.top),
      hintLabel.leadingAnchor.constraint(equalTo: headerView.leadingAnchor, constant: Constants.hintInsets.left),
      hintLabel.trailingAnchor.constraint(equalTo: headerView.trailingAnchor, constant: -Constants.hintInsets.right),
      hintLabel.bottomAnchor.constraint(equalTo: headerView.bottomAnchor, constant: -Constants.hintInsets.bottom),
    ])
  }

  private func startChoosePositionMode() {
    guard !isChoosePositionModeActive else { return }
    FrameworkHelper.startChoosePositionMode(withEnableBounds: enableBounds,
                                            initialMercatorPosition: initialMercatorPosition,
                                            shouldChangeViewport: shouldChangeViewport)
    isChoosePositionModeActive = true
  }

  private func stopChoosePositionMode() {
    guard isChoosePositionModeActive, !FrameworkHelper.isFrameworkDestroyed() else { return }
    FrameworkHelper.stopChoosePositionMode()
    isChoosePositionModeActive = false
  }

  private func panForAccessibility(_ direction: UIAccessibilityScrollDirection) -> Bool {
    guard isChoosePositionModeActive, !isDismissing else { return false }
    let step = Constants.accessibilityPanStep
    let offset: UIOffset
    switch direction {
    case .left: offset = UIOffset(horizontal: step, vertical: 0)
    case .right: offset = UIOffset(horizontal: -step, vertical: 0)
    case .up: offset = UIOffset(horizontal: 0, vertical: -step)
    case .down: offset = UIOffset(horizontal: 0, vertical: step)
    default: return false
    }
    guard accessibilityPanTimeout == nil else { return true }

    // At a map boundary, the renderer may have no viewport change to report.
    let timeout = DispatchWorkItem { [weak self] in self?.mapViewportDidChange() }
    accessibilityPanTimeout = timeout
    DispatchQueue.main.asyncAfter(deadline: .now() + Constants.accessibilityPanTimeout, execute: timeout)
    FrameworkHelper.moveMap(offset, animated: false)
    return true
  }

  func mapViewportDidChange() {
    guard let timeout = accessibilityPanTimeout else { return }
    timeout.cancel()
    accessibilityPanTimeout = nil
    if shouldConfirmAfterPan {
      shouldConfirmAfterPan = false
      doneButtonDidTap()
    } else {
      UIAccessibility.post(notification: .pageScrolled, argument: doneButton.accessibilityValue)
    }
  }

  private func dismiss(completion: (() -> Void)?) {
    guard !isDismissing else {
      // A parent close invalidates a button result captured before the dismissal animation finishes.
      if completion == nil {
        dismissalCompletion = nil
      }
      return
    }
    isDismissing = true
    accessibilityPanTimeout?.cancel()
    accessibilityPanTimeout = nil
    dismissalCompletion = completion
    cancelButton.isEnabled = false
    doneButton.isEnabled = false
    stopChoosePositionMode()
    let parentViewController = parent
    willMove(toParent: nil)
    UIView.animate(withDuration: AppConstants.defaultAnimationDuration,
                   animations: {
                     self.headerView.transform = CGAffineTransform(translationX: 0, y: -self.headerView.bounds.height)
                   },
                   completion: { _ in
                     self.view.removeFromSuperview()
                     self.removeFromParent()
                     parentViewController?.setNeedsStatusBarAppearanceUpdate()
                     let completion = self.dismissalCompletion
                     self.dismissalCompletion = nil
                     completion?()
                   })
  }

  @objc private func doneButtonDidTap() {
    if accessibilityPanTimeout != nil {
      shouldConfirmAfterPan = true
      return
    }
    let point = FrameworkHelper.mercatorViewportCenter()
    dismiss { [doneHandler] in doneHandler?(point) }
  }

  @objc private func cancelButtonDidTap() {
    dismiss { [cancelHandler] in cancelHandler?() }
  }
}
