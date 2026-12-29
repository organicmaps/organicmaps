import UIKit

/// The map owns the navigation stack. Switching sections replaces its current page.
@MainActor
final class DirtRoamTabs: BottomTabBarPresenterProtocol {
  enum Section {
    case routes, points, settings

    var action: BottomTabBarAction {
      switch self {
      case .routes: return .library
      case .points: return .points
      case .settings: return .settings
      }
    }
  }

  private weak var page: UIViewController?
  private let selection: BottomTabBarAction

  private init(page: UIViewController, selected: Section) {
    self.page = page
    selection = selected.action
  }

  static func attach(to page: UIViewController, selected: Section) {
    guard !page.children.contains(where: { $0 is BottomTabBarViewController }) else { return }
    let bar = BottomTabBarViewController(nibName: nil, bundle: nil)
    bar.selectedAction = selected.action
    bar.presenter = DirtRoamTabs(page: page, selected: selected)
    page.addChild(bar)
    let height: CGFloat = 64
    let gap: CGFloat = 8
    page.additionalSafeAreaInsets.bottom += height + gap * 2

    let host = page.view!
    let dock = bar.view!
    dock.translatesAutoresizingMaskIntoConstraints = false
    host.addSubview(dock)
    let safe = host.safeAreaLayoutGuide
    NSLayoutConstraint.activate([
      dock.leadingAnchor.constraint(equalTo: safe.leadingAnchor),
      dock.trailingAnchor.constraint(equalTo: safe.trailingAnchor),
      dock.topAnchor.constraint(equalTo: safe.bottomAnchor, constant: gap),
      dock.heightAnchor.constraint(equalToConstant: height)
    ])
    bar.didMove(toParent: page)
  }

  func didTap(_ action: BottomTabBarAction) {
    guard let page, let navigation = page.navigationController, navigation.topViewController === page,
          page.presentedViewController == nil, navigation.transitionCoordinator == nil,
          let mapIndex = navigation.viewControllers.lastIndex(where: { $0 is MapViewController }) else { return }
    if selection == action {
      let list = page.view as? UITableView ?? page.view.subviews.compactMap { $0 as? UITableView }.first
      if let list {
        list.setContentOffset(CGPoint(x: 0, y: -list.adjustedContentInset.top), animated: !UIAccessibility.isReduceMotionEnabled)
      }
      return
    }

    let next: UIViewController
    switch action {
    case .map:
      page.returnToDirtRoamMap()
      return
    case .record:
      page.returnToDirtRoamMap { DirtRoamMap.showRecordingCard() }
      return
    case .library: next = DirtRoamRoutes()
    case .points: next = DirtRoamPoints()
    case .settings: next = DirtRoamSettings()
    }
    let base = Array(navigation.viewControllers[...mapIndex])
    navigation.setViewControllers(base + [next], animated: false)
  }
}

/// The scrolling content and bar are siblings so the bar never inherits a table's content offset.
final class DirtRoamSettings: DirtRoamPage {
  override func viewDidLoad() {
    super.viewDidLoad()
    view.styleName = TrailStyle.native
    view.backgroundColor = TrailStyle.bg
    navigationItem.configureDirtRoamRoot(title: DRL("dirtroam_w_settings"))
    let settings = DirtRoamPanels(.settings)
    addChild(settings)
    let list = settings.view!
    list.translatesAutoresizingMaskIntoConstraints = false
    view.addSubview(list)
    NSLayoutConstraint.activate([
      list.leadingAnchor.constraint(equalTo: view.leadingAnchor),
      list.trailingAnchor.constraint(equalTo: view.trailingAnchor),
      list.topAnchor.constraint(equalTo: view.safeAreaLayoutGuide.topAnchor),
      list.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor)
    ])
    settings.didMove(toParent: self)
    DirtRoamTabs.attach(to: self, selected: .settings)
  }
}
