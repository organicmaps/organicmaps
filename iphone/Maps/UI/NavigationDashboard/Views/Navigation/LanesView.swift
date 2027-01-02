import UIKit

@objc(MWMLanesView)
final class LanesView: UIView {
  private enum Constants {
    static let laneSize: CGFloat = 32
    static let insets = UIEdgeInsets(top: 4, left: 8, bottom: 4, right: 8)
  }

  @objc var lanes: [RouteLane] = [] {
    didSet {
      guard lanes != oldValue else { return }
      isHidden = lanes.isEmpty
      invalidateIntrinsicContentSize()
      setNeedsDisplay()
    }
  }

  override init(frame: CGRect) {
    super.init(frame: frame)
    isHidden = true
    isUserInteractionEnabled = false
    contentMode = .redraw
    setStyle(.mapFirstTurnView)
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  override var intrinsicContentSize: CGSize {
    let laneSize = UIFontMetrics(forTextStyle: .title1).scaledValue(for: Constants.laneSize, compatibleWith: traitCollection)
    return CGSize(width: laneSize * CGFloat(lanes.count) + Constants.insets.left + Constants.insets.right,
                  height: laneSize + Constants.insets.top + Constants.insets.bottom)
  }

  override func traitCollectionDidChange(_ previousTraitCollection: UITraitCollection?) {
    super.traitCollectionDidChange(previousTraitCollection)
    if traitCollection.hasDifferentColorAppearance(comparedTo: previousTraitCollection) {
      setNeedsDisplay()
    }
    guard traitCollection.preferredContentSizeCategory != previousTraitCollection?.preferredContentSizeCategory else { return }
    invalidateIntrinsicContentSize()
  }

  override func draw(_: CGRect) {
    guard let context = UIGraphicsGetCurrentContext() else { return }
    LanesRenderer.draw(lanes, in: bounds.inset(by: Constants.insets), color: .whitePrimary, context: context)
  }
}
