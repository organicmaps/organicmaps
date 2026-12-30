@objcMembers
final class MapPointPickerViewController: UIViewController {
  private enum Constants {
    static let navigationBarHeight: CGFloat = 44
    static let buttonHorizontalInset: CGFloat = 16
    static let hintInsets = UIEdgeInsets(top: 12, left: 20, bottom: 12, right: 20)
    /// Half of the 40 pt crosshair and a small gap.
    static let crosshairCenterSpacing: CGFloat = 28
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
  private let hintScrollView = UIScrollView()
  private let hintLabel = UILabel()
  private let cancelButton = UIButton(type: .system)
  private let doneButton = UIButton(type: .system)
  private var isChoosePositionModeActive = false
  private var isDismissing = false
  private var dismissalCompletion: (() -> Void)?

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
    view = TouchTransparentView()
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
    UIView.animate(withDuration: AppConstants.defaultAnimationDuration) {
      self.headerView.transform = .identity
    }
    hintScrollView.flashScrollIndicators()
    parentViewController.setNeedsStatusBarAppearanceUpdate()
  }

  func close() {
    dismiss(completion: nil)
  }

  private func setupViews() {
    headerView.setStyle(.menuBackground)
    navigationBarView.setStyle(.primaryBackground)

    titleLabel.text = pickerTitle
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
  }

  private func configure(button: UIButton, title: String, action: Selector) {
    button.setTitle(title, for: .normal)
    button.setStyle(.navigationBarItem)
    button.widthAnchor.constraint(greaterThanOrEqualToConstant: Constants.navigationBarHeight).isActive = true
    button.addTarget(self, action: action, for: .touchUpInside)
    button.accessibilityLabel = title
  }

  private func layoutViews() {
    view.addSubview(headerView)
    headerView.addSubview(navigationBarView)
    headerView.addSubview(hintScrollView)
    hintScrollView.addSubview(hintLabel)
    navigationBarView.addSubview(cancelButton)
    navigationBarView.addSubview(titleLabel)
    navigationBarView.addSubview(doneButton)

    for item in [headerView, navigationBarView, hintScrollView, hintLabel, cancelButton, titleLabel, doneButton] {
      item.translatesAutoresizingMaskIntoConstraints = false
    }

    NSLayoutConstraint.activate([
      headerView.topAnchor.constraint(equalTo: view.topAnchor),
      headerView.leadingAnchor.constraint(equalTo: view.leadingAnchor),
      headerView.trailingAnchor.constraint(equalTo: view.trailingAnchor),
      // Stay above the crosshair, which is halfway between the top of the view and the bottom safe area.
      NSLayoutConstraint(item: headerView, attribute: .bottom, relatedBy: .lessThanOrEqual,
                         toItem: view.safeAreaLayoutGuide, attribute: .bottom,
                         multiplier: 0.5, constant: -Constants.crosshairCenterSpacing),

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

      hintScrollView.topAnchor.constraint(equalTo: navigationBarView.bottomAnchor),
      hintScrollView.leadingAnchor.constraint(equalTo: headerView.leadingAnchor),
      hintScrollView.trailingAnchor.constraint(equalTo: headerView.trailingAnchor),
      hintScrollView.bottomAnchor.constraint(equalTo: headerView.bottomAnchor),
      // Fit the hint. Keep this below the label's compression resistance (750) so a long hint scrolls, not truncates.
      hintScrollView.heightAnchor.constraint(equalTo: hintScrollView.contentLayoutGuide.heightAnchor)
        .withPriority(.defaultLow),

      hintLabel.topAnchor.constraint(equalTo: hintScrollView.contentLayoutGuide.topAnchor,
                                     constant: Constants.hintInsets.top),
      hintLabel.leadingAnchor.constraint(equalTo: hintScrollView.contentLayoutGuide.leadingAnchor,
                                         constant: Constants.hintInsets.left),
      hintLabel.trailingAnchor.constraint(equalTo: hintScrollView.contentLayoutGuide.trailingAnchor,
                                          constant: -Constants.hintInsets.right),
      hintLabel.bottomAnchor.constraint(equalTo: hintScrollView.contentLayoutGuide.bottomAnchor,
                                        constant: -Constants.hintInsets.bottom),
      hintLabel.widthAnchor.constraint(equalTo: hintScrollView.frameLayoutGuide.widthAnchor,
                                       constant: -(Constants.hintInsets.left + Constants.hintInsets.right)),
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

  private func dismiss(completion: (() -> Void)?) {
    guard !isDismissing else {
      // A parent close invalidates a button result captured before the dismissal animation finishes.
      if completion == nil {
        dismissalCompletion = nil
      }
      return
    }
    isDismissing = true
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
    let point = FrameworkHelper.mercatorViewportCenter()
    dismiss { [doneHandler] in doneHandler?(point) }
  }

  @objc private func cancelButtonDidTap() {
    dismiss { [cancelHandler] in cancelHandler?() }
  }
}
