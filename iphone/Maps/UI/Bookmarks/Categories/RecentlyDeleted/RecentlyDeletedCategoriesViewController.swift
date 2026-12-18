final class RecentlyDeletedCategoriesViewController: MWMViewController {
  private enum LocalizedStrings {
    static let clear = L("clear")
    static let delete = L("delete")
    static let deleteAll = L("delete_all")
    static let recover = L("recover")
    static let recoverAll = L("recover_all")
    static let recentlyDeleted = L("bookmarks_recently_deleted")
    static let searchInTheList = L("search_in_the_list")
  }

  private enum Constants {
    static let fixedSpaceWidth: CGFloat = 8
  }

  private let tableView = UITableView(frame: .zero, style: .plain)
  let toolBar = UIToolbar()
  private var isEditingSearch = false

  private lazy var clearButton = UIBarButtonItem(title: LocalizedStrings.clear, style: .done, target: self, action: #selector(clearButtonDidTap))
  private lazy var recoverButton = UIBarButtonItem(title: LocalizedStrings.recover, style: .plain, target: self, action: #selector(recoverButtonDidTap))
  private lazy var deleteButton = UIBarButtonItem(title: LocalizedStrings.delete, style: .plain, target: self, action: #selector(deleteButtonDidTap))
  private let searchController = UISearchController(searchResultsController: nil)
  private let viewModel: RecentlyDeletedCategoriesViewModel

  init(viewModel: RecentlyDeletedCategoriesViewModel = RecentlyDeletedCategoriesViewModel(bookmarksManager: BookmarksManager.shared())) {
    self.viewModel = viewModel
    super.init(nibName: nil, bundle: nil)

    viewModel.stateDidChange = { [weak self] state in
      self?.updateState(state)
    }
    viewModel.filteredDataSourceDidChange = { [weak self] in
      guard let self else { return }
      self.tableView.update { self.tableView.reloadSections(IndexSet(integer: 0), with: .automatic) }
      for indexPath in self.viewModel.selectedIndexPaths {
        self.tableView.selectRow(at: indexPath, animated: false, scrollPosition: .none)
      }
      self.updateToolbarVisibility()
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
    setupView()
  }

  override func viewDidLayoutSubviews() {
    super.viewDidLayoutSubviews()
    tableView.contentInset.bottom = toolBar.height
  }

  private func setupView() {
    extendedLayoutIncludesOpaqueBars = true
    setupNavigationBar()
    setupToolBar()
    setupSearchBar()
    setupTableView()
    layout()
    updateState(viewModel.state)
  }

  private func setupNavigationBar() {
    title = LocalizedStrings.recentlyDeleted
  }

  private func setupToolBar() {
    let toolbarItemAttributes = [NSAttributedString.Key.font: UIFont.medium16.dynamic,
                                 NSAttributedString.Key.foregroundColor: UIColor.linkBlue]
    recoverButton.setTitleTextAttributes(toolbarItemAttributes, for: .normal)
    deleteButton.setTitleTextAttributes([NSAttributedString.Key.font: UIFont.medium16.dynamic], for: .normal)
    deleteButton.tintColor = .redPrimary

    let fixedSpace = UIBarButtonItem(barButtonSystemItem: .fixedSpace, target: nil, action: nil)
    fixedSpace.width = Constants.fixedSpaceWidth
    let flexibleSpace = UIBarButtonItem(barButtonSystemItem: .flexibleSpace, target: nil, action: nil)
    toolBar.items = [fixedSpace, recoverButton, flexibleSpace, deleteButton, fixedSpace]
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

  private func updateState(_ state: RecentlyDeletedCategoriesViewModel.State) {
    let hasSelection = state == .someSelected
    recoverButton.title = hasSelection ? LocalizedStrings.recover : LocalizedStrings.recoverAll
    deleteButton.title = hasSelection ? LocalizedStrings.delete : LocalizedStrings.deleteAll
    searchController.searchBar.isUserInteractionEnabled = !hasSelection
    navigationItem.rightBarButtonItem = hasSelection ? clearButton : nil
    if !hasSelection {
      tableView.indexPathsForSelectedRows?.forEach { tableView.deselectRow(at: $0, animated: true) }
    }
    updateToolbarVisibility()
  }

  private func updateToolbarVisibility() {
    let hasActions = viewModel.state == .someSelected || (!viewModel.filteredDataSource.isEmpty && viewModel.showsAllCategories)
    toolBar.isHidden = isEditingSearch || !hasActions
  }

  // MARK: - Actions

  @objc private func clearButtonDidTap() {
    viewModel.cancelSelecting()
  }

  @objc private func recoverButtonDidTap() {
    viewModel.recoverSelectedCategories()
  }

  @objc private func deleteButtonDidTap() {
    viewModel.deleteSelectedCategories()
  }
}

// MARK: - UITableViewDataSource

extension RecentlyDeletedCategoriesViewController: UITableViewDataSource {
  func tableView(_: UITableView, numberOfRowsInSection _: Int) -> Int {
    viewModel.filteredDataSource.count
  }

  func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
    let cell = tableView.dequeueReusableCell(cell: RecentlyDeletedTableViewCell.self, indexPath: indexPath)
    let category = viewModel.filteredDataSource[indexPath.row]
    cell.configureWith(RecentlyDeletedTableViewCell.ViewModel(category))
    return cell
  }
}

// MARK: - UITableViewDelegate

extension RecentlyDeletedCategoriesViewController: UITableViewDelegate {
  func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
    guard tableView.isEditing else {
      tableView.deselectRow(at: indexPath, animated: true)
      return
    }
    viewModel.selectCategory(at: indexPath)
    searchController.searchBar.resignFirstResponder()
  }

  func tableView(_ tableView: UITableView, didDeselectRowAt indexPath: IndexPath) {
    guard tableView.isEditing else { return }
    guard let selectedIndexPaths = tableView.indexPathsForSelectedRows, !selectedIndexPaths.isEmpty else {
      viewModel.deselectAllCategories()
      return
    }
    viewModel.deselectCategory(at: indexPath)
  }

  func tableView(_: UITableView, trailingSwipeActionsConfigurationForRowAt indexPath: IndexPath) -> UISwipeActionsConfiguration? {
    let deleteAction = UIContextualAction(style: .destructive, title: LocalizedStrings.delete) { [weak self] _, _, completion in
      self?.viewModel.deleteCategory(at: indexPath)
      completion(true)
    }
    let recoverAction = UIContextualAction(style: .normal, title: LocalizedStrings.recover) { [weak self] _, _, completion in
      self?.viewModel.recoverCategory(at: indexPath)
      completion(true)
    }
    return UISwipeActionsConfiguration(actions: [deleteAction, recoverAction])
  }
}

// MARK: - UISearchBarDelegate

extension RecentlyDeletedCategoriesViewController: UISearchBarDelegate {
  func searchBarTextDidBeginEditing(_ searchBar: UISearchBar) {
    isEditingSearch = true
    searchBar.setShowsCancelButton(true, animated: true)
    viewModel.startSearching()
    updateToolbarVisibility()
  }

  func searchBarTextDidEndEditing(_ searchBar: UISearchBar) {
    isEditingSearch = false
    searchBar.setShowsCancelButton(false, animated: true)
    updateToolbarVisibility()
  }

  func searchBarCancelButtonClicked(_ searchBar: UISearchBar) {
    searchBar.text = nil
    searchBar.resignFirstResponder()
    viewModel.cancelSearching()
  }

  func searchBar(_: UISearchBar, textDidChange searchText: String) {
    viewModel.search(searchText)
  }
}
