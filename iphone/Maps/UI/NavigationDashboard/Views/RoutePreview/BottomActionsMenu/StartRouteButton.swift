final class StartRouteButton: UIView {
  enum State: Equatable {
    case enabled
    case loading(progress: CGFloat)
    case disabled
  }

  private enum Constants {
    static let buttonTitle = L("p2p_start")
    static let animationDuration: TimeInterval = AppConstants.defaultAnimationDuration / 2
  }

  private let button = UIButton(type: .system)
  private let backgroundView = UIView()
  private let progressView = UIView()
  private var progressWidthConstraint: NSLayoutConstraint?
  private var loadingProgress: CGFloat = 0
  private var state: State = .enabled
  private var driving = false
  private var activeColor: UIColor { driving ? TrailStyle.orange : .linkBlue }
  private var pressedColor: UIColor { driving ? TrailStyle.orange.withAlphaComponent(0.78) : .linkBlueHighlighted }

  override init(frame: CGRect) {
    super.init(frame: frame)
    setupView()
    layout()
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  override func layoutSubviews() {
    super.layoutSubviews()
    setLoadingProgress(loadingProgress, animated: false)
  }

  private func setupView() {
    backgroundView.backgroundColor = .linkBlue
    backgroundView.layer.cornerRadius = CornerRadius.buttonDefaultBig.value
    backgroundView.layer.cornerCurve = .continuous
    backgroundView.clipsToBounds = true
    backgroundView.translatesAutoresizingMaskIntoConstraints = false

    progressView.isHidden = true
    progressView.translatesAutoresizingMaskIntoConstraints = false

    button.setTitle(Constants.buttonTitle, for: .normal)
    button.titleLabel?.font = UIFont.semibold16.dynamic
    button.titleLabel?.adjustsFontForContentSizeCategory = true
    button.setTitleColor(.whitePrimaryText, for: .normal)
    button.setTitleColor(.whitePrimaryText, for: .highlighted)
    button.setTitleColor(.whitePrimaryText, for: .disabled)
    button.titleLabel?.configureSingleLineAutoScaling()
    button.backgroundColor = .clear
    button.translatesAutoresizingMaskIntoConstraints = false
    button.addTarget(self, action: #selector(highlightButton), for: [.touchDown, .touchDragEnter])
    button.addTarget(self,
                     action: #selector(unhighlightButton),
                     for: [.touchUpInside, .touchUpOutside, .touchDragExit, .touchCancel])
  }

  private func layout() {
    addSubview(backgroundView)
    backgroundView.addSubview(progressView)
    addSubview(button)

    button.setContentHuggingPriority(.defaultHigh, for: .horizontal)
    let progressWidthConstraint = progressView.widthAnchor.constraint(equalToConstant: 0)
    self.progressWidthConstraint = progressWidthConstraint

    NSLayoutConstraint.activate([
      backgroundView.leadingAnchor.constraint(equalTo: safeAreaLayoutGuide.leadingAnchor),
      backgroundView.trailingAnchor.constraint(equalTo: safeAreaLayoutGuide.trailingAnchor),
      backgroundView.topAnchor.constraint(equalTo: safeAreaLayoutGuide.topAnchor),
      backgroundView.bottomAnchor.constraint(equalTo: safeAreaLayoutGuide.bottomAnchor),

      progressView.leadingAnchor.constraint(equalTo: backgroundView.leadingAnchor),
      progressView.topAnchor.constraint(equalTo: backgroundView.topAnchor),
      progressView.bottomAnchor.constraint(equalTo: backgroundView.bottomAnchor),
      progressWidthConstraint,

      button.leadingAnchor.constraint(equalTo: safeAreaLayoutGuide.leadingAnchor),
      button.trailingAnchor.constraint(equalTo: safeAreaLayoutGuide.trailingAnchor),
      button.topAnchor.constraint(equalTo: safeAreaLayoutGuide.topAnchor),
      button.bottomAnchor.constraint(equalTo: safeAreaLayoutGuide.bottomAnchor),
    ])
  }

  func addTarget(_ target: Any?, action: Selector, for controlEvents: UIControl.Event) {
    button.addTarget(target, action: action, for: controlEvents)
  }

  func setState(_ newState: State, driving: Bool = false) {
    let changesStyle = self.driving != driving
    guard state != newState || changesStyle else { return }
    if changesStyle {
      self.driving = driving
      backgroundView.layer.cornerRadius = driving ? 15 : CornerRadius.buttonDefaultBig.value
      let color: UIColor = driving ? TrailStyle.pine : .whitePrimaryText
      button.setTitleColor(color, for: .normal)
      button.setTitleColor(color, for: .highlighted)
      button.setTitleColor(driving ? TrailStyle.ink : .whitePrimaryText, for: .disabled)
    }
    let oldState = changesStyle ? State.disabled : state
    let title = driving ? NSLocalizedString("dirtroam_start_route", value: "Iniciar ruta", comment: "")
      : Constants.buttonTitle
    switch (oldState, newState) {
    case (.loading, .loading(let progress)): // progress update
      setLoadingProgress(progress, animated: true)
    default: // state change
      UIView.transition(with: self,
                        duration: Constants.animationDuration,
                        options: [.transitionCrossDissolve],
                        animations: { [weak self] in
                          guard let self = self else { return }
                          switch newState {
                          case .enabled:
                            self.button.setTitle(title, for: .normal)
                            self.backgroundView.backgroundColor = self.activeColor
                            self.progressView.isHidden = true
                            self.setLoadingProgress(0, animated: false)
                            self.button.isEnabled = true
                          case .loading(let progress):
                            let loading = NSLocalizedString("dirtroam_build_route", value: "Calculando ruta…", comment: "")
                            self.button.setTitle(driving ? loading : title, for: .normal)
                            self.backgroundView.backgroundColor = driving ? TrailStyle.bg : .pressBackground
                            self.progressView.backgroundColor = driving ? TrailStyle.orange.withAlphaComponent(0.4)
                              : .linkBlueHighlighted
                            self.progressView.isHidden = false
                            self.setLoadingProgress(progress, animated: false)
                            self.button.isEnabled = false
                          case .disabled:
                            self.button.setTitle(title, for: .normal)
                            self.backgroundView.backgroundColor = driving ? TrailStyle.ink.withAlphaComponent(0.12)
                              : .linkBlueHighlighted
                            self.progressView.isHidden = true
                            self.setLoadingProgress(0, animated: false)
                            self.button.isEnabled = false
                          }
                        })
    }
    state = newState
  }

  private func setLoadingProgress(_ progress: CGFloat, animated: Bool) {
    loadingProgress = min(max(progress, 0), 1)
    progressWidthConstraint?.constant = backgroundView.bounds.width * loadingProgress
    let animations = { self.backgroundView.layoutIfNeeded() }
    if animated {
      UIView.animate(withDuration: Constants.animationDuration,
                     delay: 0,
                     options: [.beginFromCurrentState, .curveEaseInOut],
                     animations: animations)
    } else {
      animations()
    }
  }

  @objc private func highlightButton() {
    guard state == .enabled else { return }
    backgroundView.backgroundColor = pressedColor
  }

  @objc private func unhighlightButton() {
    guard state == .enabled else { return }
    backgroundView.backgroundColor = activeColor
  }
}
