final class RecentlyDeletedCategoriesViewController: MWMViewController {
  private enum LocalizedStrings {
    static let cancel = L("cancel")
    static let clear = L("clear")
    static let delete = L("delete")
    static let deleteAll = L("delete_all")
    static let deleteAllConfirmation = L("bookmarks_delete_all_confirmation")
    static let recover = L("recover")
    static let recoverAll = L("recover_all")
    static let recentlyDeleted = L("bookmarks_recently_deleted")
    static let searchInTheList = L("search_in_the_list")
  }

  private enum Constants {
    static let fixedSpaceWidth: CGFloat = 8
  }

  private let tableView = UITableView(frame: .zero, style: .plain)
  private let toolBar = UIToolbar()
  private var isEditingSearch = false

  private lazy var clearButton = UIBarButtonItem(title: LocalizedStrings.clear, style: .done, target: self, action: #selector(clearButtonDidTap))
  private lazy var selectionItems = makeToolbarItems(hasSelection: true)
  private lazy var bulkItems = makeToolbarItems(hasSelection: false)
  private let searchController = UISearchController(searchResultsController: nil)
  private let viewModel: RecentlyDeletedCategoriesViewModel

  init(viewModel: RecentlyDeletedCategoriesViewModel = RecentlyDeletedCategoriesViewModel(bookmarksManager: BookmarksManager.shared())) {
    self.viewModel = viewModel
    super.init(nibName: nil, bundle: nil)

    viewModel.onCategoriesChanged = { [weak self] resetSearch in
      guard let self, self.isViewLoaded else { return }
      if resetSearch {
        self.resetList()
      }
      self.reloadData()
    }
    viewModel.onCategoriesIsEmpty = { [weak self] in
      self?.goBack()
    }
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  override func viewDidLoad() {
    super.viewDidLoad()
    extendedLayoutIncludesOpaqueBars = true
    title = LocalizedStrings.recentlyDeleted
    setupSearchBar()
    setupTableView()
    layout()
    updateToolbar()
  }

  private func updateToolbar() {
    let hasSelection = tableView.indexPathsForSelectedRows != nil
    searchController.searchBar.isUserInteractionEnabled = !hasSelection
    navigationItem.rightBarButtonItem = hasSelection ? clearButton : nil
    toolBar.isHidden = isEditingSearch || (!hasSelection && !viewModel.canPerformBulkActions)
    toolBar.items = hasSelection ? selectionItems : bulkItems
  }

  private func makeToolbarItems(hasSelection: Bool) -> [UIBarButtonItem] {
    let recoverButton = UIBarButtonItem(title: hasSelection ? LocalizedStrings.recover : LocalizedStrings.recoverAll,
                                        style: .plain, target: self,
                                        action: hasSelection ? #selector(recoverSelected) : #selector(recoverAll))
    let deleteButton = UIBarButtonItem(title: hasSelection ? LocalizedStrings.delete : LocalizedStrings.deleteAll,
                                       style: .plain, target: self,
                                       action: hasSelection ? #selector(deleteSelected) : #selector(deleteAll))
    let fixedSpace = UIBarButtonItem(barButtonSystemItem: .fixedSpace, target: nil, action: nil)
    fixedSpace.width = Constants.fixedSpaceWidth
    let flexibleSpace = UIBarButtonItem(barButtonSystemItem: .flexibleSpace, target: nil, action: nil)
    let toolbarItemAttributes = [NSAttributedString.Key.font: UIFont.medium16.dynamic,
                                 NSAttributedString.Key.foregroundColor: UIColor.linkBlue]
    recoverButton.setTitleTextAttributes(toolbarItemAttributes, for: .normal)
    deleteButton.setTitleTextAttributes([NSAttributedString.Key.font: UIFont.medium16.dynamic], for: .normal)
    deleteButton.tintColor = .redPrimary
    return [fixedSpace, recoverButton, flexibleSpace, deleteButton, fixedSpace]
  }

  private func setupSearchBar() {
    searchController.searchBar.placeholder = LocalizedStrings.searchInTheList
    searchController.obscuresBackgroundDuringPresentation = false
    searchController.hidesNavigationBarDuringPresentation = false
    searchController.searchBar.delegate = self
    searchController.searchBar.applyTheme()
    navigationItem.searchController = searchController
    navigationItem.hidesSearchBarWhenScrolling = false
  }

  private func setupTableView() {
    tableView.setStyles([.tableView, .pressBackground])
    tableView.allowsMultipleSelectionDuringEditing = true
    tableView.register(cell: RecentlyDeletedTableViewCell.self)
    tableView.setEditing(true, animated: false)
    tableView.dataSource = self
    tableView.delegate = self
  }

  private func layout() {
    view.addSubview(tableView)
    view.addSubview(toolBar)

    tableView.translatesAutoresizingMaskIntoConstraints = false
    toolBar.translatesAutoresizingMaskIntoConstraints = false

    NSLayoutConstraint.activate([
      tableView.topAnchor.constraint(equalTo: view.topAnchor),
      tableView.leadingAnchor.constraint(equalTo: view.leadingAnchor),
      tableView.trailingAnchor.constraint(equalTo: view.trailingAnchor),
      tableView.bottomAnchor.constraint(equalTo: view.bottomAnchor),

      toolBar.bottomAnchor.constraint(equalTo: view.safeAreaLayoutGuide.bottomAnchor),
      toolBar.leadingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.leadingAnchor),
      toolBar.trailingAnchor.constraint(equalTo: view.safeAreaLayoutGuide.trailingAnchor),
    ])
  }

  private func resetList() {
    searchController.searchBar.text = nil
    searchController.isActive = false
    isEditingSearch = false
    // Cancel in-flight taps before the rows and bulk actions change their targets.
    tableView.removeFromSuperview()
    toolBar.removeFromSuperview()
    layout()
    tableView.contentOffset = CGPoint(x: 0, y: -tableView.adjustedContentInset.top)
  }

  private func reloadData() {
    tableView.reloadData()
    updateToolbar()
  }

  // MARK: - Actions

  @objc private func clearButtonDidTap() {
    tableView.indexPathsForSelectedRows?.forEach { tableView.deselectRow(at: $0, animated: true) }
    updateToolbar()
  }

  @objc private func recoverSelected() {
    guard let rows = tableView.indexPathsForSelectedRows else { return }
    viewModel.recoverCategories(at: rows.map(\.row))
  }

  @objc private func deleteSelected() {
    guard let rows = tableView.indexPathsForSelectedRows else { return }
    viewModel.deleteCategories(at: rows.map(\.row))
  }

  @objc private func recoverAll() {
    // Both bulk actions can arrive after search gains focus or a row is selected during the press.
    guard !toolBar.isHidden, tableView.indexPathsForSelectedRows == nil else { return }
    viewModel.recoverAll()
  }

  @objc private func deleteAll() {
    guard !toolBar.isHidden, tableView.indexPathsForSelectedRows == nil else { return }
    let presenter: UIViewController = searchController.isActive ? searchController : self
    guard presenter.presentedViewController == nil, let confirm = viewModel.prepareDeleteAll() else { return }
    let alert = UIAlertController(title: LocalizedStrings.deleteAllConfirmation, message: nil, preferredStyle: .alert)
    alert.addAction(UIAlertAction(title: LocalizedStrings.cancel, style: .cancel))
    alert.addAction(UIAlertAction(title: LocalizedStrings.deleteAll, style: .destructive) { _ in confirm() })
    presenter.present(alert, animated: true)
  }
}

// MARK: - UITableViewDataSource

extension RecentlyDeletedCategoriesViewController: UITableViewDataSource {
  func tableView(_: UITableView, numberOfRowsInSection _: Int) -> Int {
    viewModel.visibleCategories.count
  }

  func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
    let cell = tableView.dequeueReusableCell(cell: RecentlyDeletedTableViewCell.self, indexPath: indexPath)
    let category = viewModel.visibleCategories[indexPath.row]
    cell.configureWith(RecentlyDeletedTableViewCell.ViewModel(category))
    return cell
  }
}

// MARK: - UITableViewDelegate

extension RecentlyDeletedCategoriesViewController: UITableViewDelegate {
  func tableView(_: UITableView, didSelectRowAt _: IndexPath) {
    searchController.searchBar.resignFirstResponder()
    updateToolbar()
  }

  func tableView(_: UITableView, didDeselectRowAt _: IndexPath) {
    updateToolbar()
  }
}

// MARK: - UISearchBarDelegate

extension RecentlyDeletedCategoriesViewController: UISearchBarDelegate {
  func searchBarTextDidBeginEditing(_: UISearchBar) {
    isEditingSearch = true
    updateToolbar()
  }

  func searchBarTextDidEndEditing(_: UISearchBar) {
    isEditingSearch = false
    updateToolbar()
  }

  func searchBarCancelButtonClicked(_ searchBar: UISearchBar) {
    searchBar.text = nil
    searchBar.resignFirstResponder()
    viewModel.search("")
    reloadData()
  }

  func searchBar(_: UISearchBar, textDidChange searchText: String) {
    viewModel.search(searchText)
    reloadData()
  }
}
