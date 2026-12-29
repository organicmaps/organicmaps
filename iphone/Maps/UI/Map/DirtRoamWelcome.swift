import UIKit

@objc(DirtRoamWelcome)
final class DirtRoamWelcome: UIViewController {
  private static let didFinishKey = "DirtRoam.welcomeCompleted"
  private static let pine = TrailStyle.pine
  private static let orange = UIColor(red: 1, green: 119 / 255, blue: 45 / 255, alpha: 1)
  private static let paper = TrailStyle.paper

  @objc(presentIfNeededOn:)
  @discardableResult
  static func presentIfNeeded(on presenter: UIViewController) -> Bool {
    guard !UserDefaults.standard.bool(forKey: didFinishKey),
          presenter.viewIfLoaded?.window != nil, presenter.presentedViewController == nil,
          !presenter.isBeingDismissed, !TrackRecordingManager.shared.isActive() else { return false }
    let welcome = DirtRoamWelcome()
    welcome.modalPresentationStyle = .fullScreen
    welcome.modalTransitionStyle = .crossDissolve
    presenter.present(welcome, animated: false)
    return true
  }

  override var preferredStatusBarStyle: UIStatusBarStyle { .lightContent }

  override func viewDidLoad() {
    super.viewDidLoad()
    view.backgroundColor = Self.pine
    let terrain = UIImageView(image: UIImage(named: "DirtRoamLaunchTerrain"))
    terrain.contentMode = .scaleToFill
    terrain.frame = view.bounds
    terrain.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    view.addSubview(terrain)

    let mark = UIImageView(image: UIImage(named: "DirtRoamLaunchMark"))
    mark.contentMode = .scaleAspectFit
    mark.heightAnchor.constraint(equalToConstant: 74).isActive = true
    let brand = label("DirtRoam", style: .largeTitle, weight: .heavy)
    brand.accessibilityTraits.insert(.header)
    let title = label("Tu ruta, también en CarPlay.", style: .title2, weight: .bold)
    let text = label("Abre un GPX, revisa el relieve y guarda puntos en el camino. Descarga los mapas antes de salir de cobertura.",
                     style: .body, weight: .regular)
    let library = button("Mis rutas", icon: "point.topleft.down.curvedto.point.bottomright.up", action: .library)
    let map = button("Explorar el mapa", icon: "map", action: .map)

    let scroll = UIScrollView()
    scroll.translatesAutoresizingMaskIntoConstraints = false
    scroll.contentInsetAdjustmentBehavior = .never
    view.addSubview(scroll)
    let stack = UIStackView(arrangedSubviews: [mark, brand, title, text, library, map])
    stack.axis = .vertical
    stack.spacing = 12
    stack.setCustomSpacing(5, after: mark)
    stack.setCustomSpacing(28, after: brand)
    stack.setCustomSpacing(28, after: text)
    stack.translatesAutoresizingMaskIntoConstraints = false
    scroll.addSubview(stack)
    let safe = view.safeAreaLayoutGuide
    let width = scroll.widthAnchor.constraint(equalTo: safe.widthAnchor)
    width.priority = .defaultHigh
    let guide = scroll.contentLayoutGuide
    let center = stack.centerYAnchor.constraint(equalTo: guide.centerYAnchor)
    let fullHeight = guide.heightAnchor.constraint(equalTo: scroll.frameLayoutGuide.heightAnchor)
    fullHeight.priority = .defaultLow
    NSLayoutConstraint.activate([
      scroll.topAnchor.constraint(equalTo: safe.topAnchor),
      scroll.bottomAnchor.constraint(equalTo: safe.bottomAnchor),
      scroll.centerXAnchor.constraint(equalTo: safe.centerXAnchor),
      scroll.widthAnchor.constraint(lessThanOrEqualTo: safe.widthAnchor),
      scroll.widthAnchor.constraint(lessThanOrEqualToConstant: 448), width,
      guide.widthAnchor.constraint(equalTo: scroll.frameLayoutGuide.widthAnchor),
      guide.heightAnchor.constraint(greaterThanOrEqualTo: scroll.frameLayoutGuide.heightAnchor), fullHeight,
      stack.leadingAnchor.constraint(equalTo: guide.leadingAnchor, constant: 28),
      stack.trailingAnchor.constraint(equalTo: guide.trailingAnchor, constant: -28),
      stack.topAnchor.constraint(greaterThanOrEqualTo: guide.topAnchor, constant: 24), center,
      stack.bottomAnchor.constraint(lessThanOrEqualTo: guide.bottomAnchor, constant: -24),
    ])
  }

  private func label(_ title: String, style: UIFont.TextStyle, weight: UIFont.Weight) -> UILabel {
    let label = UILabel()
    label.text = title
    label.textAlignment = .center
    label.textColor = Self.paper
    label.numberOfLines = 0
    let size = UIFont.preferredFont(forTextStyle: style, compatibleWith: UITraitCollection(preferredContentSizeCategory: .large)).pointSize
    label.font = UIFontMetrics(forTextStyle: style).scaledFont(for: .systemFont(ofSize: size, weight: weight))
    label.adjustsFontForContentSizeCategory = true
    return label
  }

  private func button(_ title: String, icon: String, action: BottomTabBarAction) -> UIButton {
    var config = UIButton.Configuration.filled()
    config.title = title
    config.image = UIImage(systemName: icon)
    config.imagePadding = 9
    config.titleAlignment = .center
    config.cornerStyle = .fixed
    config.background.cornerRadius = 17
    config.baseBackgroundColor = action == .library ? Self.orange : Self.paper
    config.baseForegroundColor = Self.pine
    let button = UIButton(configuration: config)
    button.addAction(UIAction { [weak self] _ in
      UserDefaults.standard.set(true, forKey: Self.didFinishKey)
      self?.dismiss(animated: !UIAccessibility.isReduceMotionEnabled) {
        NotificationCenter.default.post(name: Notification.Name("DirtRoam.action"), object: action.rawValue)
      }
    }, for: .touchUpInside)
    button.heightAnchor.constraint(greaterThanOrEqualToConstant: 54).isActive = true
    return button
  }
}
