final class BookmarksListCellStrategy {
  /// The cell is passed instead of an index path because the row can be moved or deleted while the
  /// configured cell is alive.
  typealias EditHandlerClosure = (UITableViewCell) -> Void
  var cellEditHandler: EditHandlerClosure?

  func registerCells(_ tableView: UITableView) {
    tableView.register(cell: BookmarksListCell.self)
    tableView.registerNibForHeaderFooterView(BookmarksListSectionHeader.self)
  }

  func tableCell(_ tableView: UITableView,
                 for viewModel: IBookmarksListSectionViewModel,
                 at indexPath: IndexPath) -> UITableViewCell {
    let cell = tableView.dequeueReusableCell(cell: BookmarksListCell.self, indexPath: indexPath)
    let infoAction: (UIView) -> Void = { [weak self, weak cell] _ in
      guard let cell else { return }
      self?.cellEditHandler?(cell)
    }

    switch viewModel {
    case let bookmarksSection as IBookmarksSectionViewModel:
      cell.configure(.bookmark(bookmarksSection.bookmarks[indexPath.row], infoAction: infoAction))
    case let tracksSection as ITracksSectionViewModel:
      let track = tracksSection.tracks[indexPath.row]
      cell.configure(.hideable(track,
                               visibilityLabel: L(track.isVisible ? "hide_track" : "show_track"),
                               infoAction: infoAction))
    case let areasSection as IAreasSectionViewModel:
      let area = areasSection.areas[indexPath.row]
      cell.configure(.hideable(area,
                               visibilityLabel: L(area.isVisible ? "hide_area" : "show_area"),
                               infoAction: infoAction))
    default:
      fatalError("Unexpected item")
    }

    return cell
  }

  func headerView(_ tableView: UITableView,
                  for viewModel: IBookmarksListSectionViewModel) -> UITableViewHeaderFooterView {
    let headerView = tableView.dequeueReusableHeaderFooterView(BookmarksListSectionHeader.self)
    headerView.config(viewModel)
    return headerView
  }
}
