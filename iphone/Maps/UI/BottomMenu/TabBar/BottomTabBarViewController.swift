import UIKit

final class BottomTabBarViewController: UIViewController {
  var presenter: BottomTabBarPresenterProtocol!
  var selectedAction: BottomTabBarAction = .map

  private let material = UIVisualEffectView()
  private static let cornerRadius: CGFloat = 24
  private let recordButton = UIButton(type: .system)
  private let downloadBadge = UIView()
  private var recording: Bool?
  private var availableArea = CGRect.zero
  private static let trail = UIColor(red: 1, green: 119 / 255, blue: 45 / 255, alpha: 1)
  private static let surface = UIColor { $0.userInterfaceStyle == .dark ?
    UIColor(red: 0.14, green: 0.15, blue: 0.17, alpha: 1) : UIColor(red: 1, green: 0.99, blue: 0.96, alpha: 1) }
  private static let ink = UIColor { $0.userInterfaceStyle == .dark ?
    TrailStyle.paper : UIColor(red: 0.06, green: 0.23, blue: 0.22, alpha: 1) }
  private static let selection = UIColor { $0.userInterfaceStyle == .dark ?
    UIColor(white: 1, alpha: 0.13) : UIColor(red: 0.85, green: 0.92, blue: 0.87, alpha: 0.95) }

  @objc var isHidden = false {
    didSet { updateFrame(animated: true) }
  }

  @objc var isApplicationBadgeHidden = true {
    didSet { downloadBadge.isHidden = isApplicationBadgeHidden }
  }

  @objc static var controller: BottomTabBarViewController? { MWMMapViewControlsManager.manager()?.tabBarController }

  override func viewDidLoad() {
    super.viewDidLoad()
    view.alpha = selectedAction == .map ? 0 : 1
    let dock = (view as! BottomTabBarView).mainButtonsView!
    dock.backgroundColor = .clear
    dock.layer.cornerCurve = .continuous
    dock.layer.cornerRadius = Self.cornerRadius
    dock.layer.shadowColor = UIColor.black.cgColor
    dock.layer.shadowOpacity = 0.23
    dock.layer.shadowOffset = CGSize(width: 0, height: 4)
    dock.layer.shadowRadius = 9

    material.frame = dock.bounds
    material.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    material.isUserInteractionEnabled = false
    material.clipsToBounds = true
    material.layer.cornerCurve = .continuous
    material.layer.cornerRadius = Self.cornerRadius
    material.layer.borderColor = UIColor.white.withAlphaComponent(0.23).cgColor
    material.layer.borderWidth = 0.5
    dock.addSubview(material)
    updateMaterial()
    NotificationCenter.default.addObserver(self, selector: #selector(updateMaterial),
                                           name: UIAccessibility.reduceTransparencyStatusDidChangeNotification, object: nil)

    let routes = button(.library, id: "bookmarksButton", title: DRL("dirtroam_m_tab_routes"),
                        image: UIImage(systemName: "point.topleft.down.curvedto.point.bottomright.up") ?? UIImage(systemName: "map"))
    let map = button(.map, id: "mapButton", title: DRL("dirtroam_p_map"), image: UIImage(systemName: "map"))
    let points = button(.points, id: "pointsButton", title: DRL("dirtroam_m_tab_points"), image: UIImage(systemName: "mappin.and.ellipse"))
    let settings = button(.settings, id: "settingsButton", title: DRL("dirtroam_w_settings"), image: UIImage(systemName: "slider.horizontal.3"))
    recordButton.accessibilityIdentifier = "recordTrackButton"
    bind(recordButton, to: .record)
    let stack = UIStackView(arrangedSubviews: [routes, map, recordButton, points, settings])
    stack.axis = .horizontal
    stack.distribution = .fillEqually
    stack.translatesAutoresizingMaskIntoConstraints = false
    dock.addSubview(stack)
    stack.addInteraction(UILargeContentViewerInteraction())

    downloadBadge.backgroundColor = Self.trail
    downloadBadge.layer.cornerRadius = 4
    downloadBadge.isHidden = isApplicationBadgeHidden
    downloadBadge.isUserInteractionEnabled = false
    downloadBadge.translatesAutoresizingMaskIntoConstraints = false
    dock.addSubview(downloadBadge)
    NSLayoutConstraint.activate([
      stack.leadingAnchor.constraint(equalTo: dock.leadingAnchor, constant: 4),
      stack.trailingAnchor.constraint(equalTo: dock.trailingAnchor, constant: -4),
      stack.topAnchor.constraint(equalTo: dock.topAnchor, constant: 4),
      stack.bottomAnchor.constraint(equalTo: dock.bottomAnchor, constant: -4),
      downloadBadge.centerXAnchor.constraint(equalTo: settings.centerXAnchor, constant: 13),
      downloadBadge.topAnchor.constraint(equalTo: settings.topAnchor, constant: 3),
      downloadBadge.heightAnchor.constraint(equalToConstant: 8),
      downloadBadge.widthAnchor.constraint(equalToConstant: 8),
    ])
    TrackRecordingManager.shared.addObserver(self) { [weak self] state, _, _ in
      self?.updateRecording(state == .active)
    }
  }

  deinit {
    TrackRecordingManager.shared.removeObserver(self)
  }

  @objc private func updateMaterial() {
    material.contentView.backgroundColor = .clear
    if UIAccessibility.isReduceTransparencyEnabled {
      material.effect = nil
      material.contentView.backgroundColor = Self.surface
    } else if #available(iOS 26.0, *) {
      let glass = UIGlassEffect(style: .regular)
      glass.tintColor = Self.surface.withAlphaComponent(0.5)
      material.cornerConfiguration = .uniformCorners(radius: .fixed(Self.cornerRadius))
      material.effect = glass
    } else {
      material.effect = UIBlurEffect(style: .systemChromeMaterial)
      material.contentView.backgroundColor = Self.surface.withAlphaComponent(0.66)
    }
  }

  private func bind(_ button: UIButton, to action: BottomTabBarAction) {
    button.addAction(UIAction { [weak self] _ in
      guard let self, !self.isHidden else { return }
      self.presenter.didTap(action)
    }, for: .touchUpInside)
  }

  private func button(_ action: BottomTabBarAction, id: String, title: String, image: UIImage?) -> UIButton {
    let item = UIButton(type: .system)
    item.accessibilityIdentifier = id
    bind(item, to: action)
    configure(item, title: title, image: image, selected: action == selectedAction)
    return item
  }

  private func configure(_ item: UIButton, title: String, image: UIImage?, selected: Bool = false, accent: Bool = false) {
    var config = UIButton.Configuration.plain()
    config.title = title
    config.image = accent ? image?.withTintColor(Self.trail, renderingMode: .alwaysOriginal) : image
    config.imagePlacement = .top
    config.imagePadding = 5
    config.preferredSymbolConfigurationForImage = .init(pointSize: accent ? 21 : 19, weight: selected || accent ? .semibold : .medium)
    config.baseForegroundColor = Self.ink.withAlphaComponent(selected ? 1 : 0.84)
    config.titleTextAttributesTransformer = UIConfigurationTextAttributesTransformer { attributes in
      var styled = attributes
      let font = UIFont.systemFont(ofSize: 11, weight: .semibold)
      styled.font = UIFontMetrics(forTextStyle: .caption2).scaledFont(for: font, maximumPointSize: 13)
      return styled
    }
    config.contentInsets = .init(top: 0, leading: 1, bottom: 0, trailing: 1)
    if selected || (accent && recording == true) {
      config.background.backgroundColor = selected ? Self.selection : Self.trail.withAlphaComponent(0.18)
      config.background.cornerRadius = 19
      config.cornerStyle = .fixed
    }
    item.configuration = config
    item.titleLabel?.numberOfLines = 1
    item.titleLabel?.adjustsFontSizeToFitWidth = true
    item.titleLabel?.minimumScaleFactor = 0.75
    if selected { item.accessibilityTraits.insert(.selected) }
    item.accessibilityLabel = title
    item.showsLargeContentViewer = true
    item.largeContentTitle = title
    item.largeContentImage = image
  }

  private func updateRecording(_ active: Bool) {
    guard recording != active else { return }
    recording = active
    configure(recordButton, title: active ? DRL("dirtroam_recording") : DRL("dirtroam_record"),
              image: UIImage(systemName: active ? "stop.circle.fill" : "record.circle"), accent: true)
    recordButton.accessibilityTraits = active ? [.button, .selected] : .button
  }

  static func updateAvailableArea(_ frame: CGRect) {
    let controller = BottomTabBarViewController.controller
    controller?.availableArea = frame
    controller?.updateFrame(animated: false)
  }

  private func updateFrame(animated: Bool) {
    guard !availableArea.isEmpty else { return }
    let changes = {
      self.view.alpha = self.isHidden ? 0 : 1
      var frame = self.availableArea
      if self.isHidden { frame.origin.y = frame.maxY }
      self.view.frame = frame
    }
    if animated && !UIAccessibility.isReduceMotionEnabled {
      UIView.animate(withDuration: AppConstants.defaultAnimationDuration, delay: 0,
                     options: [.beginFromCurrentState], animations: changes)
    } else {
      changes()
    }
  }
}
