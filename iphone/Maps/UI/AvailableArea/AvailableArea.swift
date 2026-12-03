class AvailableArea: UIView {
  private enum Const {
    static let observeKeyPath = "sublayers"
  }

  var deferNotification: Bool { true }

  private(set) var orientation = UIDeviceOrientation.unknown {
    didSet {
      scheduleNotification()
    }
  }

  var shouldUpdateAreaFrame: Bool {
    if let insets = UIApplication.shared.delegate?.window??.safeAreaInsets {
      return insets.left > 0 || insets.right > 0
    } else {
      return false
    }
  }

  var areaFrame: CGRect {
    alternative(iPhone: {
      var frame = self.frame
      if self.shouldUpdateAreaFrame {
        switch self.orientation {
        case .landscapeLeft:
          frame.origin.x -= 16
          frame.size.width += 60
        case .landscapeRight:
          frame.origin.x -= 44
          frame.size.width += 60
        default: break
        }
      }
      return frame
    }, iPad: { self.frame })()
  }

  private var affectingViews = Set<UIView>()
  private weak var observedLayer: CALayer?
  private var orientationObserver: NSObjectProtocol?

  override func didMoveToSuperview() {
    super.didMoveToSuperview()
    subscribeOnOrientationNotifications()
    update()
  }

  deinit {
    unsubscribeFromOrientationNotifications()
  }

  private func subscribeOnOrientationNotifications() {
    unsubscribeFromOrientationNotifications()
    guard let layer = superview?.layer else { return }
    observedLayer = layer
    layer.addObserver(self, forKeyPath: Const.observeKeyPath, options: .new, context: nil)
    UIDevice.current.beginGeneratingDeviceOrientationNotifications()

    orientationObserver = NotificationCenter.default.addObserver(forName: UIDevice.orientationDidChangeNotification, object: nil, queue: .main) { [weak self] _ in
      guard let self else { return }
      let orientation = UIDevice.current.orientation
      guard !orientation.isFlat, orientation != .portraitUpsideDown else { return }
      self.orientation = orientation
    }
  }

  private func unsubscribeFromOrientationNotifications() {
    if let layer = observedLayer {
      layer.removeObserver(self, forKeyPath: Const.observeKeyPath)
      observedLayer = nil
    }
    if let observer = orientationObserver {
      UIDevice.current.endGeneratingDeviceOrientationNotifications()
      NotificationCenter.default.removeObserver(observer)
      orientationObserver = nil
    }
  }

  override func observeValue(forKeyPath keyPath: String?, of _: Any?, change _: [NSKeyValueChangeKey: Any]?, context _: UnsafeMutableRawPointer?) {
    if keyPath == Const.observeKeyPath {
      DispatchQueue.main.async {
        self.update()
      }
    }
  }

  override func layoutSubviews() {
    super.layoutSubviews()
    scheduleNotification()
  }

  private func newAffectingViews(view: UIView) -> Set<UIView> {
    var views = Set<UIView>()
    if isAreaAffectingView(view) {
      views.insert(view)
    }
    for subview in view.subviews {
      views.formUnion(newAffectingViews(view: subview))
    }
    return views
  }

  private func update() {
    guard let sv = superview else { return }
    let newAVs = newAffectingViews(view: sv)
    newAVs.subtracting(affectingViews).forEach(addAffectingView)
    affectingViews = newAVs
    scheduleNotification()
  }

  func addConstraints(otherView: UIView, directions: MWMAvailableAreaAffectDirections) {
    guard !directions.isEmpty else {
      LOG(.warning, "Attempt to add empty affecting directions from \(otherView) to \(self)")
      return
    }
    let add = { (sa: NSLayoutConstraint.Attribute, oa: NSLayoutConstraint.Attribute, rel: NSLayoutConstraint.Relation) in
      let c = NSLayoutConstraint(item: self, attribute: sa, relatedBy: rel, toItem: otherView, attribute: oa, multiplier: 1, constant: 0)
      c.priority = UILayoutPriority.defaultHigh
      c.isActive = true
    }
    [
      .top: (.top, .bottom, .greaterThanOrEqual),
      .bottom: (.bottom, .top, .lessThanOrEqual),
      .left: (.left, .right, .greaterThanOrEqual),
      .right: (.right, .left, .lessThanOrEqual),
    ]
    .filter { directions.contains($0.key) }
    .map(\.value)
    .forEach(add)
  }

  @objc
  private func scheduleNotification() {
    if deferNotification {
      let selector = #selector(notifyObserver)
      NSObject.cancelPreviousPerformRequests(withTarget: self, selector: selector, object: nil)
      perform(selector, with: nil, afterDelay: 0)
    } else {
      notifyObserver()
    }
  }

  func isAreaAffectingView(_: UIView) -> Bool { false }
  func addAffectingView(_: UIView) {}
  @objc func notifyObserver() {}
}

extension UIView {
  func topInset(forPanel frame: CGRect, minimumOcclusionInset: CGFloat = 0) -> CGFloat {
    let safeTop = max(0, bounds.minY + safeAreaInsets.top - frame.minY)
    guard safeTop > minimumOcclusionInset, #available(iOS 27.1, *), let window else { return safeTop }

    let panelFrame = convert(frame, to: window)
    guard panelFrame.intersects(window.bounds) else { return safeTop }

    // The top safe area can include an obstruction outside the panel's column.
    let topRegions = window.reservedRegions(kind: .occlusion)
      .map(\.frame)
      .filter { $0.minY < panelFrame.minY + safeTop && $0.maxY > panelFrame.minY }
    guard !topRegions.isEmpty else { return safeTop }

    let obstructionBottom = topRegions
      .filter { $0.minX < panelFrame.maxX && $0.maxX > panelFrame.minX }
      .map(\.maxY)
      .max() ?? panelFrame.minY
    return max(minimumOcclusionInset, obstructionBottom - panelFrame.minY)
  }

  @objc var usesTabletLayout: Bool {
    if isiPad {
      return true
    }
    guard #available(iOS 27.1, *) else { return false }
    let traits = window?.traitCollection ?? traitCollection
    // The preferred bar edge identifies the wide landscape layout even with horizontal bars.
    return traits.horizontalSizeClass == .regular && traits.verticalBarEdge != .unspecified
  }
}

extension MWMAvailableAreaAffectDirections: Hashable {
  public var hashValue: Int {
    rawValue
  }
}
