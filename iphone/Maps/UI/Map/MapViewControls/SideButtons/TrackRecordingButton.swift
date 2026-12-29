@objc final class TrackRecordingButton: BottomTabBarButton {
  private enum Constants {
    static let blinkingDuration = 1.0
    static let color: (lighter: UIColor, darker: UIColor) = (.red, .red.darker(percent: 0.3))
  }

  private var blinkingTimer: Timer?

  override init(frame: CGRect) {
    super.init(frame: frame)
    setStyleAndApply(.trackRecordingWidgetButton)
    setImage(UIImage(resource: .icMenuTrackRecording), for: .normal)
    addTarget(self, action: #selector(didTap), for: .touchUpInside)
    isHidden = true
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  deinit {
    blinkingTimer?.invalidate()
  }

  override func point(inside point: CGPoint, with _: UIEvent?) -> Bool {
    // Let map touches just outside the recording button pass through.
    bounds.contains(point)
  }

  @objc func setRecordingVisible(_ visible: Bool) {
    let hidden = !visible
    guard isHidden != hidden else { return }
    superview?.setNeedsLayout()

    if visible {
      startTimer()
      setHidden(false)
      MWMMapWidgetsHelper.updateLayoutForAvailableArea()
    } else {
      blinkingTimer?.invalidate()
      blinkingTimer = nil
      setHidden(true) { MWMMapWidgetsHelper.updateLayoutForAvailableArea() }
    }
  }

  private func startTimer() {
    guard blinkingTimer == nil else { return }
    tintColor = Constants.color.darker
    var lighter = true
    let timer = Timer.scheduledTimer(withTimeInterval: Constants.blinkingDuration, repeats: true) { [weak self] _ in
      guard let self else { return }
      UIView.animate(withDuration: Constants.blinkingDuration) {
        self.tintColor = lighter ? Constants.color.lighter : Constants.color.darker
        lighter.toggle()
      }
    }
    blinkingTimer = timer
    RunLoop.current.add(timer, forMode: .common)
  }

  @objc private func didTap() {
    if UIDevice.current.userInterfaceIdiom == .phone {
      DirtRoamMap.showRecordingCard()
    } else {
      MapViewController.shared()?.showTrackRecordingPlacePage()
    }
  }
}
