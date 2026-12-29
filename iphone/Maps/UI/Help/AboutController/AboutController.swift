import UIKit

final class AboutController: MWMViewController {
  private enum Palette {
    static let pine = UIColor(red: 16 / 255, green: 46 / 255, blue: 41 / 255, alpha: 1)
    static let limestone = UIColor(red: 245 / 255, green: 243 / 255, blue: 233 / 255, alpha: 1)
    static let orange = UIColor(red: 1, green: 119 / 255, blue: 45 / 255, alpha: 1)
    static let background = UIColor { $0.userInterfaceStyle == .dark ? pine : limestone }
    static let foreground = UIColor { $0.userInterfaceStyle == .dark ? limestone : pine }
  }

  private var onDidAppearCompletionHandler: (() -> Void)?

  init(onDidAppearCompletionHandler: (() -> Void)? = nil) {
    self.onDidAppearCompletionHandler = onDidAppearCompletionHandler
    super.init(nibName: nil, bundle: nil)
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  override func viewDidAppear(_ animated: Bool) {
    super.viewDidAppear(animated)
    onDidAppearCompletionHandler?()
    onDidAppearCompletionHandler = nil
  }

  override func viewDidLoad() {
    super.viewDidLoad()
    title = L("help")
    view.backgroundColor = Palette.background

    let scroll = UIScrollView()
    scroll.translatesAutoresizingMaskIntoConstraints = false
    scroll.delaysContentTouches = false
    view.addSubview(scroll)

    let stack = UIStackView()
    stack.translatesAutoresizingMaskIntoConstraints = false
    stack.axis = .vertical
    stack.spacing = 16
    scroll.addSubview(stack)
    let content = scroll.contentLayoutGuide
    let frame = scroll.frameLayoutGuide
    let width = stack.widthAnchor.constraint(equalTo: frame.widthAnchor, constant: -40)
    width.priority = UILayoutPriority(999)
    NSLayoutConstraint.activate([
      scroll.leadingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.leadingAnchor),
      scroll.trailingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.trailingAnchor),
      scroll.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor),
      scroll.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor),
      content.widthAnchor.constraint(equalTo: frame.widthAnchor),
      stack.topAnchor.constraint(equalTo: content.topAnchor, constant: 24),
      stack.bottomAnchor.constraint(equalTo: content.bottomAnchor, constant: -28),
      stack.centerXAnchor.constraint(equalTo: content.centerXAnchor),
      stack.widthAnchor.constraint(lessThanOrEqualToConstant: 520),
      width,
    ])

    let logo = UIImageView(image: UIImage(named: "imgLogo"))
    logo.contentMode = .scaleAspectFill
    logo.clipsToBounds = true
    logo.layer.cornerRadius = 20
    logo.layer.cornerCurve = .continuous
    logo.heightAnchor.constraint(equalToConstant: 84).isActive = true
    logo.widthAnchor.constraint(equalTo: logo.heightAnchor).isActive = true

    let name = label("DirtRoam", style: .largeTitle)
    name.font = UIFontMetrics(forTextStyle: .largeTitle).scaledFont(for: .systemFont(ofSize: 36, weight: .bold))
    name.accessibilityTraits = .header
    let header = UIStackView(arrangedSubviews: [logo, name, label(L("dirtroam_about_headline"), style: .headline)])
    header.axis = .vertical
    header.alignment = .center
    header.spacing = 4
    header.setCustomSpacing(12, after: logo)
    stack.addArrangedSubview(header)
    stack.setCustomSpacing(28, after: header)

    stack.addArrangedSubview(tip("point.topleft.down.curvedto.point.bottomright.up", L("dirtroam_about_tracks")))
    stack.addArrangedSubview(tip("map", L("dirtroam_about_terrain")))
    stack.addArrangedSubview(tip("car.fill", L("dirtroam_about_carplay")))
    let maps = button(L("dirtroam_offline_maps"), symbol: "arrow.down.circle.fill", prominent: true) { [weak self] in
      let controller = UIStoryboard.instance(.main).instantiateViewController(ofType: DownloadMapsViewController.self)
      controller.mode = .downloaded
      self?.navigationController?.pushViewController(controller, animated: true)
    }
    stack.addArrangedSubview(maps)
    stack.setCustomSpacing(24, after: maps)

    let divider = UIView()
    divider.backgroundColor = .separator
    divider.heightAnchor.constraint(equalToConstant: 1).isActive = true
    stack.addArrangedSubview(divider)
    stack.addArrangedSubview(label(L("dirtroam_about_attribution"), style: .headline))
    stack.addArrangedSubview(label(mapCredit(), style: .footnote))

    let links = UIStackView()
    links.axis = .vertical
    links.addArrangedSubview(button("© OpenStreetMap", symbol: "arrow.up.right") { [weak self] in
      self?.openUrl("https://www.openstreetmap.org/copyright")
    })
    links.addArrangedSubview(button("Organic Maps · " + L("privacy_policy"), symbol: "arrow.up.right") { [weak self] in
      self?.openUrl(L("translated_om_site_url") + "privacy/")
    })
    links.addArrangedSubview(button("Organic Maps · " + L("terms_of_use"), symbol: "arrow.up.right") { [weak self] in
      self?.openUrl(L("translated_om_site_url") + "terms/")
    })
    links.addArrangedSubview(button("Organic Maps · " + L("copyright"), symbol: "doc.text") { [weak self] in
      self?.showCopyright()
    })
    stack.addArrangedSubview(links)

    let app = AppInfo.shared()
    let version = String(format: L("version"), "\u{2066}\(app.bundleVersion)-\(app.buildNumber)\u{2069}")
    stack.addArrangedSubview(button(version, symbol: "doc.on.doc") {
      UIPasteboard.general.string = version
      Toast.show(withText: String(format: L("copied_to_clipboard"), version), alignment: .bottom, pinToSafeArea: false)
    })
  }

  private func label(_ text: String, style: UIFont.TextStyle) -> UILabel {
    let label = UILabel()
    label.font = .preferredFont(forTextStyle: style)
    label.adjustsFontForContentSizeCategory = true
    label.text = text
    label.textColor = Palette.foreground
    label.numberOfLines = 0
    label.textAlignment = .center
    return label
  }

  private func tip(_ symbol: String, _ text: String) -> UIStackView {
    let icon = UIImageView(image: UIImage(systemName: symbol) ?? UIImage(systemName: "map"))
    icon.contentMode = .scaleAspectFit
    icon.tintColor = Palette.foreground
    icon.widthAnchor.constraint(equalToConstant: 26).isActive = true
    icon.heightAnchor.constraint(equalToConstant: 26).isActive = true
    let body = label(text, style: .body)
    body.textAlignment = .natural
    let row = UIStackView(arrangedSubviews: [icon, body])
    row.alignment = .top
    row.spacing = 14
    return row
  }

  private func button(_ text: String, symbol: String, prominent: Bool = false, action: @escaping () -> Void) -> UIButton {
    var config = prominent ? UIButton.Configuration.filled() : UIButton.Configuration.plain()
    config.baseForegroundColor = prominent ? Palette.pine : Palette.foreground
    if prominent {
      config.baseBackgroundColor = Palette.orange
      config.cornerStyle = .large
      config.contentInsets = NSDirectionalEdgeInsets(top: 14, leading: 16, bottom: 14, trailing: 16)
    }
    config.title = text
    config.titleLineBreakMode = .byWordWrapping
    config.titleAlignment = .center
    config.image = UIImage(systemName: symbol)
    config.imagePadding = 8
    let button = UIButton(configuration: config, primaryAction: nil)
    button.addAction(UIAction { _ in action() }, for: .touchUpInside)
    button.heightAnchor.constraint(greaterThanOrEqualToConstant: 44).isActive = true
    return button
  }

  private func mapCredit() -> String {
    let formatter = DateFormatter()
    formatter.locale = Locale(identifier: "en_US_POSIX")
    formatter.dateFormat = "yyMMdd"
    guard let date = formatter.date(from: String(FrameworkHelper.dataVersion())) else { return "OpenStreetMap" }
    return String(format: L("osm_presentation"), DateFormatter.localizedString(from: date, dateStyle: .long, timeStyle: .none))
  }

  private func showCopyright() {
    guard let url = Bundle.main.url(forResource: "copyright", withExtension: "html"),
          let html = try? String(contentsOf: url, encoding: .utf8),
          let controller = WebViewController(html: html, baseUrl: nil, title: L("copyright")) else { return }
    controller.openInSafari = true
    navigationController?.pushViewController(controller, animated: true)
  }
}
