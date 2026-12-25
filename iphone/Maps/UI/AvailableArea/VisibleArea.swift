final class VisibleArea: AvailableArea {
  private static let minimumViewportFraction: CGFloat = 0.25

  static func isUsable(_ area: CGSize, in map: CGSize) -> Bool {
    map.width > 0 && map.height > 0 &&
      area.width >= map.width * minimumViewportFraction &&
      area.height >= map.height * minimumViewportFraction
  }

  @objc static func sidePanelWidth(in mapWidth: CGFloat, after inset: CGFloat, preferred: CGFloat) -> CGFloat {
    let available = floor(mapWidth * (1 - minimumViewportFraction) - inset)
    return min(preferred, max(0, available))
  }

  @objc static func canFitPlacePage(_ panelSpan: CGFloat, besideSearch searchWidth: CGFloat, in mapWidth: CGFloat,
                                    safeInsets: UIEdgeInsets, isRTL: Bool) -> Bool {
    guard searchWidth > 0 else { return false }
    // Search always occupies the physical left. In RTL Place Page starts at the right safe edge.
    let occupied = isRTL ? searchWidth + safeInsets.right : max(searchWidth, safeInsets.left)
    return mapWidth - occupied - panelSpan >= mapWidth * minimumViewportFraction
  }

  @objc static func panelInsets(for frame: CGRect, in bounds: CGRect, onRight: Bool) -> UIEdgeInsets {
    guard !frame.isEmpty else { return .zero }
    return UIEdgeInsets(top: 0, left: onRight ? 0 : frame.maxX - bounds.minX,
                        bottom: 0, right: onRight ? bounds.maxX - frame.minX : 0)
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
    let frame = areaFrame
    guard let map = superview, Self.isUsable(frame.size, in: map.bounds.size) else { return }
    FrameworkHelper.setVisibleViewport(frame, scaleFactor: MapViewController.shared()?.mapView.contentScaleFactor ?? 1.0)
  }
}

extension UIView {
  @objc var visibleAreaAffectDirections: MWMAvailableAreaAffectDirections { [] }

  var visibleAreaAffectView: UIView { self }
}
