import UIKit

/// Keep the reviewed IDs immutable. Never infer ownership from distance, a name or a folder alone.
private struct RoutePointPlan: Equatable {
  let category: UInt64
  let owned: Set<UInt64>
  let unbound: Set<UInt64>
  let trackCount: Int
  let areaCount: Int
  let bookmarkCount: Int

  // Hiding a collection affects every item. Only offer this if the count covers
  // every bookmark and there are no independent tracks, areas or protected points.
  var canHideCollection: Bool {
    trackCount == 1 && areaCount == 0 && bookmarkCount > 0 && bookmarkCount == owned.union(unbound).count
  }

  func allows(_ selection: Set<UInt64>, current: RoutePointPlan) -> Bool {
    self == current && selection.isSubset(of: owned.union(unbound))
  }
}

@MainActor
enum DirtRoamRouteActions {
  static func present(for track: Track, from presenter: UIViewController, source: UIView,
                      completion: @escaping () -> Void = {}) {
    guard let plan = plan(for: track, from: presenter, editing: false) else { return }
    let following = MWMRouter.followedTrackInfo()?.trackId == track.trackId
    let offerChoice = plan.canHideCollection && !plan.unbound.isEmpty
    let message: String?
    if following {
      message = DRL("dirtroam_r_finish_before_hiding")
    } else if offerChoice {
      message = DRL("dirtroam_r_unlinked")
    } else if plan.trackCount > 1 && plan.bookmarkCount > 0 {
      message = DRL("dirtroam_r_gpx_scope")
    } else {
      message = nil
    }
    let sheet = UIAlertController(title: track.trackName, message: message, preferredStyle: .actionSheet)
    let shareTitle = plan.unbound.isEmpty ? DRL("dirtroam_r_share_gpx") : DRL("dirtroam_r_share_gpx_options")
    sheet.addAction(UIAlertAction(title: shareTitle, style: .default) { [weak presenter, weak source] _ in
      guard let presenter else { return }
      if !plan.unbound.isEmpty && !validate(track, plan, selection: [], from: presenter, editing: false) { return }
      reviewPoints(for: track, plan: plan, from: presenter, sharing: true) { [weak presenter] selection in
        guard let presenter else { return }
        share(track, plan, selection: selection, from: presenter, source: source)
      }
    })
    func addHideAction(_ title: String, includingPoints: Bool) {
      sheet.addAction(UIAlertAction(title: title, style: .default) { _ in
        guard validate(track, plan, selection: [], from: presenter) else { return }
        let manager = BookmarksManager.shared()
        manager.setTrack(track.trackId, isVisible: false)
        if includingPoints { manager.setCategory(plan.category, isVisible: false) }
        finish(track, completion)
      })
    }
    if !following {
      if offerChoice {
        let amount = plan.bookmarkCount == 1 ? DRL("dirtroam_r_point_one") : DRL("dirtroam_r_point_count", String(plan.bookmarkCount))
        addHideAction(DRL("dirtroam_r_hide_with_points", amount), includingPoints: true)
        addHideAction(DRL("dirtroam_r_hide_only_route"), includingPoints: false)
      } else {
        addHideAction(DRL("dirtroam_r_remove_from_map"), includingPoints: plan.canHideCollection)
      }
      let title = plan.owned.isEmpty && plan.unbound.isEmpty ? DRL("dirtroam_r_delete_route_prompt") : DRL("dirtroam_r_delete_points_prompt")
      sheet.addAction(UIAlertAction(title: title, style: .destructive) { _ in
        confirmDeletion(for: track, from: presenter, completion: completion)
      })
    }
    sheet.addAction(UIAlertAction(title: DRL("dirtroam_r_cancel"), style: .cancel))
    sheet.popoverPresentationController?.sourceView = source
    sheet.popoverPresentationController?.sourceRect = source.bounds
    presenter.present(sheet, animated: true)
  }

  static func confirmDeletion(for track: Track, from presenter: UIViewController,
                              completion: @escaping () -> Void = {}) {
    guard let plan = plan(for: track, from: presenter) else { return }
    reviewPoints(for: track, plan: plan, from: presenter, sharing: false) { [weak presenter] selected in
      guard let presenter else { return }
      confirm(track, plan, selection: selected, from: presenter, completion: completion)
    }
  }

  private static func reviewPoints(for track: Track, plan: RoutePointPlan, from presenter: UIViewController,
                                   sharing: Bool, completion: @escaping (Set<UInt64>) -> Void) {
    guard !plan.unbound.isEmpty else {
      completion(plan.owned)
      return
    }
    let bookmarks = BookmarksManager.shared().category(forTrackId: track.trackId).bookmarks
    let review = RoutePointReview(style: .insetGrouped)
    review.points = bookmarks.filter { plan.unbound.contains($0.bookmarkId) }
    review.routeName = track.trackName
    review.sharing = sharing
    review.onContinue = { completion($0.union(plan.owned)) }
    presenter.navigationController?.pushViewController(review, animated: true)
  }

  private static func share(_ track: Track, _ plan: RoutePointPlan, selection: Set<UInt64>,
                            from presenter: UIViewController, source: UIView?) {
    guard validate(track, plan, selection: selection, from: presenter, editing: false) else { return }
    let ids = selection.sorted().map { NSNumber(value: $0) }
    BookmarksManager.shared().exportGPX(for: track.trackId, pointIDs: ids) { [weak presenter, weak source] file in
      guard let file else {
        if let presenter, presenter.viewIfLoaded?.window != nil {
          warn(DRL("dirtroam_r_export_failed"), from: presenter)
        }
        return
      }
      let folder = file.deletingLastPathComponent()
      guard let presenter, let view = presenter.viewIfLoaded, view.window != nil,
            presenter.presentedViewController == nil else {
        try? FileManager.default.removeItem(at: folder)
        return
      }
      let activity = UIActivityViewController(activityItems: [file], applicationActivities: nil)
      let anchor = source?.window == view.window ? source : nil
      activity.popoverPresentationController?.sourceView = anchor ?? view
      activity.popoverPresentationController?.sourceRect =
        anchor?.bounds ?? CGRect(x: view.bounds.midX, y: view.bounds.midY, width: 1, height: 1)
      activity.completionWithItemsHandler = { _, _, _, _ in try? FileManager.default.removeItem(at: folder) }
      presenter.present(activity, animated: true)
    }
  }

  private static func plan(for track: Track, from presenter: UIViewController, editing: Bool = true) -> RoutePointPlan? {
    let manager = BookmarksManager.shared()
    guard manager.areBookmarksLoaded(), manager.hasTrack(track.trackId) else {
      warn(DRL("dirtroam_r_unavailable"), from: presenter)
      return nil
    }
    guard !editing || MWMRouter.followedTrackInfo()?.trackId != track.trackId else {
      warn(DRL("dirtroam_r_finish_before_edit"), from: presenter)
      return nil
    }
    let ids = manager.routePointIds(for: track.trackId)
    let group = manager.category(forTrackId: track.trackId)
    return RoutePointPlan(category: group.categoryId,
                          owned: Set((ids["owned"] ?? []).map(\.uint64Value)),
                          unbound: Set((ids["unbound"] ?? []).map(\.uint64Value)),
                          trackCount: group.trackCount, areaCount: group.areaCount, bookmarkCount: group.bookmarksCount)
  }

  private static func validate(_ track: Track, _ reviewed: RoutePointPlan, selection: Set<UInt64>,
                               from presenter: UIViewController, editing: Bool = true) -> Bool {
    guard let current = plan(for: track, from: presenter, editing: editing) else { return false }
    guard reviewed.allows(selection, current: current) else {
      warn(DRL("dirtroam_r_collection_changed"), from: presenter)
      return false
    }
    return true
  }

  private static func confirm(_ track: Track, _ plan: RoutePointPlan, selection: Set<UInt64>,
                              from presenter: UIViewController, completion: @escaping () -> Void) {
    let amount = selection.count == 1 ? DRL("dirtroam_r_point_one") : DRL("dirtroam_r_point_count", String(selection.count))
    let summary = selection.isEmpty ? DRL("dirtroam_r_keep_points") : DRL("dirtroam_r_delete_with_summary", amount)
    let alert = UIAlertController(title: DRL("dirtroam_r_confirm_delete", track.trackName),
                                  message: DRL("dirtroam_r_cannot_undo", summary), preferredStyle: .alert)
    func addAction(_ title: String, deleting ids: Set<UInt64>) {
      alert.addAction(UIAlertAction(title: title, style: .destructive) { _ in
        guard validate(track, plan, selection: ids, from: presenter) else { return }
        BookmarksManager.shared().delete(bookmarks: ids.map { NSNumber(value: $0) },
                                         tracks: [NSNumber(value: track.trackId)], areas: [])
        finish(track, completion)
      })
    }
    if !selection.isEmpty { addAction(DRL("dirtroam_r_delete_with_points", amount), deleting: selection) }
    addAction(DRL("dirtroam_r_delete_only_route"), deleting: [])
    alert.addAction(UIAlertAction(title: DRL("dirtroam_r_cancel"), style: .cancel))
    presenter.present(alert, animated: true)
  }

  private static func warn(_ message: String, from presenter: UIViewController) {
    let alert = UIAlertController(title: DRL("dirtroam_r_library"), message: message, preferredStyle: .alert)
    alert.addAction(UIAlertAction(title: DRL("dirtroam_r_ok"), style: .default))
    presenter.present(alert, animated: true)
  }

  private static func finish(_ track: Track, _ completion: () -> Void) {
    NotificationCenter.default.post(name: Notification.Name("DirtRoam.hideTrack"), object: NSNumber(value: track.trackId))
    completion()
  }
}

private final class RoutePointReview: DirtRoamTablePage {
  var points = [Bookmark]()
  var routeName = ""
  var sharing = false
  var onContinue: ((Set<UInt64>) -> Void)?
  private var selected = Set<UInt64>()

  override func viewDidLoad() {
    super.viewDidLoad()
    tableView.styleName = TrailStyle.native
    tableView.backgroundColor = TrailStyle.bg
    tableView.tintColor = TrailStyle.accent
    title = sharing ? DRL("dirtroam_r_gpx_points") : DRL("dirtroam_r_review_points")
    navigationItem.rightBarButtonItem = UIBarButtonItem(title: sharing ? DRL("dirtroam_r_share") : DRL("dirtroam_r_continue"), style: .done,
                                                       target: self, action: #selector(proceed))
  }

  @objc private func proceed() {
    let selection = selected
    let callback = onContinue
    guard let navigation = navigationController, navigation.topViewController === self,
          let previous = navigation.viewControllers.dropLast().last else { return }
    navigation.popViewController(animated: true)
    navigation.afterTrailTransition(to: previous) { callback?(selection) }
  }

  override func tableView(_ tableView: UITableView, titleForHeaderInSection section: Int) -> String? {
    if sharing {
      return DRL("dirtroam_r_share_unlinked", routeName)
    }
    return DRL("dirtroam_r_delete_unlinked", routeName)
  }

  override func tableView(_ tableView: UITableView, numberOfRowsInSection section: Int) -> Int { points.count + 1 }

  override func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
    let cell = tableView.dequeueReusableCell(withIdentifier: "point") ?? UITableViewCell(style: .subtitle, reuseIdentifier: "point")
    cell.styleName = TrailStyle.native
    cell.backgroundColor = TrailStyle.surface
    cell.textLabel?.textColor = TrailStyle.ink
    cell.textLabel?.numberOfLines = 0
    cell.accessoryType = .none
    cell.accessibilityTraits = .button
    if indexPath.row == 0 {
      cell.textLabel?.text = selected.count == points.count ? DRL("dirtroam_r_deselect_all") : DRL("dirtroam_r_select_all")
      cell.detailTextLabel?.text = DRL("dirtroam_r_selection_count", String(selected.count), String(points.count))
    } else {
      let point = points[indexPath.row - 1]
      cell.textLabel?.text = point.bookmarkName.isEmpty ? DRL("dirtroam_r_point_number", String(indexPath.row)) : point.bookmarkName
      let coord = point.locationCoordinate
      cell.detailTextLabel?.text = String(format: "%.5f, %.5f", coord.latitude, coord.longitude)
      if selected.contains(point.bookmarkId) {
        cell.accessoryType = .checkmark
        cell.accessibilityTraits.insert(.selected)
      }
    }
    return cell
  }

  override func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
    tableView.deselectRow(at: indexPath, animated: false)
    if indexPath.row == 0 {
      selected = selected.count == points.count ? [] : Set(points.map(\.bookmarkId))
      tableView.reloadData()
    } else {
      let id = points[indexPath.row - 1].bookmarkId
      if !selected.insert(id).inserted { selected.remove(id) }
      tableView.reloadRows(at: [indexPath, IndexPath(row: 0, section: 0)], with: .none)
    }
  }
}
