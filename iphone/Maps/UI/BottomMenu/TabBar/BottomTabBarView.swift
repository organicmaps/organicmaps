let kExtendedTabBarTappableMargin: CGFloat = -15

final class BottomTabBarView: SolidTouchView {
  @IBOutlet var mainButtonsView: ExtendedBottomTabBarContainerView!

  override var placePageAreaAffectDirections: MWMAvailableAreaAffectDirections {
    alternative(iPhone: [], iPad: [.bottom])
  }

  override var widgetsAreaAffectDirections: MWMAvailableAreaAffectDirections {
    [.bottom]
  }

  override var sideButtonsAreaAffectDirections: MWMAvailableAreaAffectDirections {
    [.bottom]
  }

  // The controls now have 56-point targets. Leave the transparent margins available to the map.
  override func point(inside point: CGPoint, with _: UIEvent?) -> Bool {
    mainButtonsView.frame.contains(point)
  }
}

final class ExtendedBottomTabBarContainerView: UIView {}
