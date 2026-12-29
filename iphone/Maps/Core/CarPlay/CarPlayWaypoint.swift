import CarPlay
import CoreLocation

enum CarPlayWaypoint {
  // Keep the four original targets in place. Every type is one tap away on the same grid.
  static let quickKinds: [PointKind] = [.obstacle, .ford, .gate, .free, .mud, .rocks, .blocked, .crossing]

  /// One snapshot shared by every grid button. Never sample again after the driver has moved.
  final class Capture {
    private var fix: CLLocation?

    init?(_ location: CLLocation?, now: Date = Date()) {
      guard let location = CarPlayLocation.reliableFix(location, now: now) else { return nil }
      fix = location
    }

    func take() -> CLLocation? {
      defer { fix = nil }
      return fix
    }
  }

  static func present(on controller: CPInterfaceController) {
    guard let map = controller.topTemplate as? CPMapTemplate,
          controller.presentedTemplate == nil, map.currentNavigationAlert == nil else { return }
    guard let capture = Capture(LocationManager.lastLocation()) else {
      notify(map, title: L("dirtroam_gps_unavailable"))
      return
    }

    let buttons = quickKinds.prefix(Int(CPGridTemplateMaximumItems)).map { kind in
      let title = localizedTitle(for: kind)
      let variants = kind == .blocked ? [title, L("closed")] : [title]
      let image = badge(for: kind, scale: controller.carTraitCollection.displayScale)
      return CPGridButton(titleVariants: variants, image: image) {
        [weak controller, weak map] button in
        guard let controller, let map, controller.rootTemplate === map,
              let grid = controller.topTemplate as? CPGridTemplate,
              grid.gridButtons.contains(where: { $0 === button }),
              let fix = capture.take() else { return }
        let manager = BookmarksManager.shared()
        let markId = manager.saveWaypoint(at: fix, title: title, categoryName: L("dirtroam_waypoints"),
                                          kind: kind.rawValue, note: "")?.uint64Value
        controller.popTemplate(animated: true) { [weak controller, weak map] success, _ in
          guard success, let map, controller?.topTemplate === map else { return }
          guard let markId else {
            notify(map, title: L("dirtroam_waypoint_failed"))
            return
          }
          let undo = CPAlertAction(title: L("dirtroam_undo"), style: .default) { _ in
            guard manager.hasBookmark(markId) else { return }
            manager.deleteBookmark(markId)
          }
          notify(map, title: L("dirtroam_waypoint_saved"), subtitle: title, image: image, undo: undo)
        }
      }
    }
    let grid = CPGridTemplate(title: L("dirtroam_mark"), gridButtons: buttons)
    controller.pushTemplate(grid, animated: true) { [weak map] success, _ in
      guard !success, let map else { return }
      notify(map, title: L("dirtroam_waypoint_failed"))
    }
  }

  private static func localizedTitle(for kind: PointKind) -> String {
    let spanish = Bundle.main.preferredLocalizations.first?.hasPrefix("es") == true
    switch kind {
    case .obstacle: return L("dirtroam_obstacle")
    case .ford: return L("dirtroam_ford")
    case .gate: return L("dirtroam_gate")
    case .free: return L("dirtroam_waypoint")
    case .mud: return spanish ? kind.title : "Mud"
    case .rocks: return spanish ? kind.title : "Rocks"
    case .blocked: return spanish ? kind.title : "Road closed"
    case .crossing: return spanish ? kind.title : "Junction"
    default: return kind.title
    }
  }

  private static func badge(for kind: PointKind, scale: CGFloat) -> UIImage {
    guard let badge = PointKind.badges[kind] else { return kind.glyph }
    var side = badge.size.width
    if #available(iOS 26.0, *) {
      let limit = CPGridTemplate.maximumGridButtonImageSize
      if limit.width > 0, limit.height > 0 { side = min(side, limit.width, limit.height) }
    }
    if side == badge.size.width, scale == badge.scale { return badge }
    let rect = CGRect(x: 0, y: 0, width: side, height: side)
    let format = UIGraphicsImageRendererFormat()
    format.scale = max(1, scale)
    return UIGraphicsImageRenderer(size: rect.size, format: format).image { _ in
      badge.draw(in: rect)
    }.withRenderingMode(.alwaysOriginal)
  }

  private static func notify(_ map: CPMapTemplate, title: String, subtitle: String? = nil,
                             image: UIImage? = nil, undo: CPAlertAction? = nil) {
    guard map.currentNavigationAlert == nil else { return }
    let dismiss = CPAlertAction(title: L("ok"), style: .cancel) { _ in }
    let alert = CPNavigationAlert(titleVariants: [title],
                                  subtitleVariants: subtitle.map { [$0] },
                                  image: image,
                                  primaryAction: dismiss,
                                  secondaryAction: undo,
                                  duration: 7)
    map.present(navigationAlert: alert, animated: true)
  }
}
