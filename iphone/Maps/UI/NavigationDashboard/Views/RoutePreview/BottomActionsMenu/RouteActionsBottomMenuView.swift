final class RouteActionsBottomMenuView: UIView {
  private enum Constants {
    static let height: CGFloat = 44
    static let topInset: CGFloat = 16
    static let horizontalInset: CGFloat = 16
    static let bottomInsetWithoutSafeArea: CGFloat = 8
    fileprivate static let animationDuration: TimeInterval = AppConstants.defaultAnimationDuration / 2
    static let spacing: CGFloat = 12
  }

  private let stackView = UIStackView()
  private var bottomConstraint: NSLayoutConstraint?

  init() {
    super.init(frame: .zero)
    setupView()
    layout()
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  /// Prevent touches from being passed to the touch transparent view
  override func touchesBegan(_: Set<UITouch>, with _: UIEvent?) {}

  override func safeAreaInsetsDidChange() {
    super.safeAreaInsetsDidChange()
    bottomConstraint?.constant = -Self.bottomInset(for: safeAreaInsets)
  }

  override func layoutSubviews() {
    // Keep each action at least as wide as it is tall, including in the smallest iPad window.
    let count = CGFloat(stackView.arrangedSubviews.count)
    if count > 1 {
      let width = safeAreaLayoutGuide.layoutFrame.width - 2 * Constants.horizontalInset
      let spacing = (width - count * Constants.height) / (count - 1)
      stackView.spacing = min(Constants.spacing, max(0, spacing))
    }
    super.layoutSubviews()
  }

  private func setupView() {
    setStyle(.background)
    stackView.axis = .horizontal
    stackView.translatesAutoresizingMaskIntoConstraints = false
    setHidden(true, animated: false)
  }

  private func layout() {
    addSubview(stackView)
    let bottomConstraint = stackView.bottomAnchor.constraint(equalTo: safeAreaLayoutGuide.bottomAnchor,
                                                             constant: -Self.bottomInset(for: safeAreaInsets))
    self.bottomConstraint = bottomConstraint
    NSLayoutConstraint.activate([
      stackView.leadingAnchor.constraint(equalTo: safeAreaLayoutGuide.leadingAnchor, constant: Constants.horizontalInset),
      stackView.trailingAnchor.constraint(equalTo: safeAreaLayoutGuide.trailingAnchor, constant: -Constants.horizontalInset),
      stackView.topAnchor.constraint(equalTo: safeAreaLayoutGuide.topAnchor, constant: Constants.topInset),
      bottomConstraint,
      stackView.heightAnchor.constraint(equalToConstant: Constants.height),
    ])
  }

  func addActionView(_ view: UIView) {
    stackView.addArrangedSubview(view)
  }

  func setShadowVisible(_ visible: Bool) {
    let opacity: Float = visible ? 0.1 : 0
    guard !isHidden, layer.shadowOpacity != opacity else { return }
    UIView.animate(withDuration: Constants.animationDuration) {
      self.layer.shadowOpacity = opacity
    }
  }

  private static func bottomInset(for safeAreaInsets: UIEdgeInsets) -> CGFloat {
    safeAreaInsets.bottom.isZero ? Constants.bottomInsetWithoutSafeArea : .zero
  }
}
