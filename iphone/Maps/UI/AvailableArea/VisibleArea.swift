final class VisibleArea: AvailableArea {
  @objc static let minimumViewportFraction: CGFloat = 0.25

  var usableFrame: CGRect? {
    guard let bounds = superview?.bounds, !bounds.isEmpty else { return nil }
    let frame = areaFrame
    guard frame.width >= bounds.width * Self.minimumViewportFraction,
          frame.height >= bounds.height * Self.minimumViewportFraction else { return nil }
    return frame
  }

  override func isAreaAffectingView(_ other: UIView) -> Bool {
    !other.visibleAreaAffectDirections.isEmpty
  }

  override func addAffectingView(_ other: UIView) {
    let ov = other.visibleAreaAffectView
    let directions = ov.visibleAreaAffectDirections
    addConstraints(otherView: ov, directions: directions)
  }

  override func notifyObserver() {
    if CarPlayService.shared.isCarplayActivated {
      return
    }
    guard let frame = usableFrame else { return }
    FrameworkHelper.setVisibleViewport(frame, scaleFactor: MapViewController.shared()?.mapView.contentScaleFactor ?? 1.0)
  }
}

extension UIView {
  @objc var visibleAreaAffectDirections: MWMAvailableAreaAffectDirections { [] }

  var visibleAreaAffectView: UIView { self }
}
