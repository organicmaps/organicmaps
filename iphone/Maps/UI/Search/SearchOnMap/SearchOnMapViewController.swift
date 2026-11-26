protocol SearchOnMapView: AnyObject {
  func render(_ viewModel: SearchOnMap.ViewModel)
  func announceSearchResults(count: Int)
  func show()
  func close()
  func showMapPointPicker(title: String)
}

@objc
protocol ModallyPresentedViewController: AnyObject {
  @objc func presentationFrameDidChange(_ frame: CGRect)
}

final class SearchOnMapViewController: UIViewController {
  typealias ViewModel = SearchOnMap.ViewModel
  typealias Content = SearchOnMap.ViewModel.Content
  typealias StepsController = ModalPresentationStepsController<SearchOnMapModalPresentationStep>

  fileprivate enum Constants {
    static let estimatedRowHeight: CGFloat = 80
    static let panGestureThreshold: CGFloat = 5
    static let dimAlpha: CGFloat = 0.3
    static let dimViewThreshold: CGFloat = 50
  }

  var interactor: SearchOnMapInteractor?

  @objc let availableAreaView = SearchOnMapAreaView()
  private let contentView = UIView()
  private let headerView = SearchOnMapHeaderView()
  private let searchResultsView = UIView()
  private let resultsTableView = UITableView()
  private let historyAndCategoryTabViewController = SearchTabViewController()
  private var searchingActivityView = PlaceholderView(hasActivityIndicator: true)
  private var searchNoResultsView = PlaceholderView(title: L("search_not_found"),
                                                    subtitle: L("search_not_found_query"))
  private let dimView = UIView()

  private var internalScrollViewContentOffset: CGFloat = .zero
  private var presentationStepsController: StepsController!
  private var searchResults = SearchOnMap.SearchResults([])
  private var isSearchExpanded = false
  private weak var mapPointPickerViewController: MapPointPickerViewController?

  // MARK: - Init

  init() {
    super.init(nibName: nil, bundle: nil)
    configureModalPresentation()
  }

  private func configureModalPresentation() {
    guard let mapViewController = MapViewController.shared() else {
      fatalError("MapViewController is not available")
    }
    let stepsController = StepsController(presentedView: availableAreaView,
                                          containerViewController: self,
                                          stepStrategy: SearchOnMapModalPresentationStepStrategy(),
                                          currentStep: .hidden,
                                          didUpdateHandler: presentationUpdateHandler)
    presentationStepsController = stepsController
    mapViewController.addChild(self)
    view.frame = mapViewController.searchContainer.bounds
    view.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    mapViewController.searchContainer.addSubview(view)
    didMove(toParent: mapViewController)
    // Attachment lets UIKit supply the safe area used to position the landscape sheet.
    updateFrameOfPresentedViewInContainerView()
  }

  @available(*, unavailable)
  required init?(coder _: NSCoder) {
    fatalError("init(coder:) has not been implemented")
  }

  // MARK: - Lifecycle

  override func loadView() {
    view = TouchTransparentView()
  }

  override func viewDidLoad() {
    super.viewDidLoad()
    setupViews()
    layoutViews()
    presentationStepsController.setInitialState()
  }

  override func viewWillDisappear(_ animated: Bool) {
    super.viewWillDisappear(animated)
    headerView.setIsSearching(false)
  }

  override func viewSafeAreaInsetsDidChange() {
    super.viewSafeAreaInsetsDidChange()
    guard availableAreaView.superview != nil else { return }
    updateFrameOfPresentedViewInContainerView()
  }

  override func traitCollectionDidChange(_ previousTraitCollection: UITraitCollection?) {
    super.traitCollectionDidChange(previousTraitCollection)
    updateFrameOfPresentedViewInContainerView()
    updateAccessibilityModalState()
  }

  override func viewWillTransition(to size: CGSize, with coordinator: any UIViewControllerTransitionCoordinator) {
    super.viewWillTransition(to: size, with: coordinator)
    coordinator.animate(alongsideTransition: { _ in
      self.updateFrameOfPresentedViewInContainerView()
    })
  }

  // MARK: - Private methods

  private func setupViews() {
    updatePresentationStyle(force: true)

    setupGestureRecognizers()
    setupDimView()
    setupHeaderView()
    setupSearchResultsView()
    setupResultsTableView()
    setupHistoryAndCategoryTabView()
    searchingActivityView.isAccessibilityElement = true
    searchingActivityView.accessibilityLabel = L("search_accessibility_searching")
  }

  private func updatePresentationStyle(force: Bool = false) {
    let usesSidePanel = view.usesTabletLayout
    guard force || headerView.showsGrabber == usesSidePanel else { return }
    headerView.showsGrabber = !usesSidePanel
    if usesSidePanel {
      availableAreaView.setStyleAndApply(.sideMenuBackground)
      contentView.setStyleAndApply(.sideMenuContent)
    } else {
      availableAreaView.setStyleAndApply(.modalSheetBackground)
      contentView.setStyleAndApply(.modalSheetContent)
    }
  }

  private func setupDimView() {
    dimView.backgroundColor = .black
    dimView.frame = view.bounds
  }

  private func setupGestureRecognizers() {
    let tapGesture = UITapGestureRecognizer(target: self, action: #selector(handleTapOutside))
    tapGesture.cancelsTouchesInView = false
    contentView.addGestureRecognizer(tapGesture)

    // iPad also uses the draggable sheet in a compact-width window.
    let panGestureRecognizer = UIPanGestureRecognizer(target: self, action: #selector(handlePan(_:)))
    panGestureRecognizer.delegate = self
    contentView.addGestureRecognizer(panGestureRecognizer)
  }

  private func setupHeaderView() {
    headerView.delegate = self
  }

  private func setupSearchResultsView() {
    searchResultsView.setStyle(.background)
  }

  private func setupResultsTableView() {
    resultsTableView.setStyle(.background)
    resultsTableView.estimatedRowHeight = Constants.estimatedRowHeight
    resultsTableView.rowHeight = UITableView.automaticDimension
    resultsTableView.registerNib(cellClass: SearchSuggestionCell.self)
    resultsTableView.registerNib(cellClass: SearchCommonCell.self)
    resultsTableView.dataSource = self
    resultsTableView.delegate = self
    resultsTableView.keyboardDismissMode = .onDrag
  }

  private func setupHistoryAndCategoryTabView() {
    historyAndCategoryTabViewController.delegate = self
  }

  private func layoutViews() {
    view.addSubview(dimView)
    dimView.autoresizingMask = [.flexibleWidth, .flexibleHeight]
    view.addSubview(availableAreaView)
    availableAreaView.addSubview(contentView)
    contentView.addSubview(searchResultsView)
    contentView.addSubview(headerView)

    contentView.translatesAutoresizingMaskIntoConstraints = false
    headerView.translatesAutoresizingMaskIntoConstraints = false
    searchResultsView.translatesAutoresizingMaskIntoConstraints = false

    NSLayoutConstraint.activate([
      contentView.topAnchor.constraint(equalTo: availableAreaView.topAnchor),
      contentView.leadingAnchor.constraint(equalTo: availableAreaView.leadingAnchor),
      contentView.trailingAnchor.constraint(equalTo: availableAreaView.trailingAnchor),
      contentView.bottomAnchor.constraint(equalTo: availableAreaView.bottomAnchor),

      headerView.topAnchor.constraint(equalTo: contentView.topAnchor),
      headerView.leadingAnchor.constraint(equalTo: contentView.leadingAnchor),
      headerView.trailingAnchor.constraint(equalTo: contentView.trailingAnchor),

      searchResultsView.topAnchor.constraint(equalTo: headerView.bottomAnchor),
      searchResultsView.leadingAnchor.constraint(equalTo: contentView.leadingAnchor),
      searchResultsView.trailingAnchor.constraint(equalTo: contentView.trailingAnchor),
      searchResultsView.bottomAnchor.constraint(equalTo: contentView.bottomAnchor),
    ])

    layoutResultsView()
    layoutHistoryAndCategoryTabView()
    layoutSearchNoResultsView()
    layoutSearchingView()
    updateFrameOfPresentedViewInContainerView()
  }

  private func layoutResultsView() {
    searchResultsView.addSubview(resultsTableView)
    resultsTableView.translatesAutoresizingMaskIntoConstraints = false

    NSLayoutConstraint.activate([
      resultsTableView.topAnchor.constraint(equalTo: searchResultsView.topAnchor),
      resultsTableView.leadingAnchor.constraint(equalTo: searchResultsView.leadingAnchor),
      resultsTableView.trailingAnchor.constraint(equalTo: searchResultsView.trailingAnchor),
      resultsTableView.bottomAnchor.constraint(equalTo: searchResultsView.bottomAnchor),
    ])
  }

  private func layoutHistoryAndCategoryTabView() {
    addChild(historyAndCategoryTabViewController)
    searchResultsView.addSubview(historyAndCategoryTabViewController.view)
    historyAndCategoryTabViewController.view.translatesAutoresizingMaskIntoConstraints = false

    NSLayoutConstraint.activate([
      historyAndCategoryTabViewController.view.topAnchor.constraint(equalTo: searchResultsView.topAnchor),
      historyAndCategoryTabViewController.view.leadingAnchor.constraint(equalTo: searchResultsView.leadingAnchor),
      historyAndCategoryTabViewController.view.trailingAnchor.constraint(equalTo: searchResultsView.trailingAnchor),
      historyAndCategoryTabViewController.view.bottomAnchor.constraint(equalTo: searchResultsView.bottomAnchor),
    ])
    historyAndCategoryTabViewController.didMove(toParent: self)
  }

  private func layoutSearchNoResultsView() {
    searchNoResultsView.translatesAutoresizingMaskIntoConstraints = false
    searchResultsView.addSubview(searchNoResultsView)
    NSLayoutConstraint.activate([
      searchNoResultsView.topAnchor.constraint(equalTo: searchResultsView.topAnchor),
      searchNoResultsView.leadingAnchor.constraint(equalTo: searchResultsView.leadingAnchor),
      searchNoResultsView.trailingAnchor.constraint(equalTo: searchResultsView.trailingAnchor),
      searchNoResultsView.bottomAnchor.constraint(equalTo: searchResultsView.bottomAnchor),
    ])
  }

  private func layoutSearchingView() {
    searchResultsView.insertSubview(searchingActivityView, at: 0)
    searchingActivityView.translatesAutoresizingMaskIntoConstraints = false
    NSLayoutConstraint.activate([
      searchingActivityView.leadingAnchor.constraint(equalTo: searchResultsView.leadingAnchor),
      searchingActivityView.trailingAnchor.constraint(equalTo: searchResultsView.trailingAnchor),
      searchingActivityView.topAnchor.constraint(equalTo: searchResultsView.topAnchor),
      searchingActivityView.bottomAnchor.constraint(equalTo: searchResultsView.bottomAnchor),
    ])
  }

  // MARK: - Handle Presentation Steps

  private func updateFrameOfPresentedViewInContainerView() {
    updatePresentationStyle()
    presentationStepsController.updateFrame()
    view.layoutIfNeeded()
  }

  private func updateAccessibilityModalState() {
    (parent as? MapViewController)?.searchContainer.accessibilityViewIsModal =
      isSearchExpanded && !view.usesTabletLayout && traitCollection.verticalSizeClass == .regular
  }

  @objc
  private func handleTapOutside(_ gesture: UITapGestureRecognizer) {
    let location = gesture.location(in: view)
    if resultsTableView.frame.contains(location), searchResults.isEmpty {
      headerView.setIsSearching(false)
    }
  }

  @objc
  private func handlePan(_ gesture: UIPanGestureRecognizer) {
    guard !view.usesTabletLayout else { return }
    interactor?.handle(.didStartDraggingSearch)
    presentationStepsController.handlePan(gesture)
  }

  private var presentationUpdateHandler: (ModalPresentationStepsController<SearchOnMapModalPresentationStep>.StepUpdate) -> Void {
    { [weak self] update in
      guard let self else { return }
      switch update {
      case .didClose:
        self.interactor?.handle(.closeSearch)
      case .didUpdateFrame(let frame):
        self.presentationFrameDidChange(frame)
        self.interactor?.handle(.updateVisibleAreaInsets(visibleAreaInsets(for: frame)))
        self.updateDimView(for: frame)
      case .didUpdateStep(let step):
        self.interactor?.handle(.didUpdatePresentationStep(step, usesSidePanel: self.view.usesTabletLayout))
      }
    }
  }

  private func visibleAreaInsets(for frame: CGRect) -> UIEdgeInsets {
    let isCompact = traitCollection.verticalSizeClass == .compact
    let bottom = (isCompact || view.usesTabletLayout) ? 0 : frame.height - frame.origin.y
    let left = view.usesTabletLayout ? frame.origin.x + frame.width : 0
    return UIEdgeInsets(top: 0, left: left, bottom: bottom, right: 0)
  }

  private func updateDimView(for frame: CGRect) {
    let currentTop = frame.origin.y
    let maxTop = presentationStepsController.maxAvailableFrame.origin.y
    let alpha = (1 - (currentTop - maxTop) / Constants.dimViewThreshold) * Constants.dimAlpha
    let isCloseToTop = currentTop - maxTop < Constants.dimViewThreshold
    // A narrow iPad window in a landscape scene has a regular height and shows the full-height sheet.
    let isRegularHeight = traitCollection.verticalSizeClass != .compact
    let shouldDim = isCloseToTop && isRegularHeight && !view.usesTabletLayout
    UIView.animate(withDuration: AppConstants.fastAnimationDuration) {
      self.dimView.alpha = shouldDim ? alpha : 0
      self.dimView.isHidden = !shouldDim
    }
  }

  // MARK: - Handle Content Updates

  private func setContent(_ content: Content) {
    switch content {
    case .historyAndCategory:
      historyAndCategoryTabViewController.reloadSearchHistory()
    case .results(let results):
      if searchResults != results {
        searchResults = results
        resultsTableView.reloadData()
      }
    case .noResults:
      searchResults = .empty
      resultsTableView.reloadData()
    case .searching:
      break
    }
    headerView.setSeparatorHidden(content == .historyAndCategory)
    showView(viewToShow(for: content))
  }

  private func viewToShow(for content: Content) -> UIView {
    switch content {
    case .historyAndCategory:
      return historyAndCategoryTabViewController.view
    case .results:
      return resultsTableView
    case .noResults:
      return searchNoResultsView
    case .searching:
      return searchingActivityView
    }
  }

  private func showView(_ view: UIView) {
    let viewsToHide: [UIView] = [resultsTableView,
                                 historyAndCategoryTabViewController.view,
                                 searchNoResultsView,
                                 searchingActivityView].filter { $0 != view }
    UIView.animate(withDuration: AppConstants.fastAnimationDuration,
                   delay: 0,
                   options: .curveEaseInOut,
                   animations: {
                     viewsToHide.forEach { $0.alpha = 0 }
                     view.alpha = 1
                   }) { _ in
      viewsToHide.forEach { $0.isHidden = true }
      view.isHidden = false
    }
  }

  private func setIsSearching(_ isSearching: Bool) {
    headerView.setIsSearching(isSearching)
  }

  private func setSearchText(_ text: String?) {
    if let text {
      headerView.setSearchText(text)
    }
  }
}

// MARK: - Public methods

extension SearchOnMapViewController: SearchOnMapView {
  func render(_ viewModel: ViewModel) {
    isSearchExpanded = viewModel.presentationStep == .expanded
    updateAccessibilityModalState()
    headerView.setRoutePointActions(viewModel.routePointActions)
    setContent(viewModel.contentState)
    setIsSearching(viewModel.isTyping)
    setSearchText(viewModel.searchingText)
    presentationStepsController.setStep(viewModel.presentationStep)
  }

  func show() {
    interactor?.handle(.openSearch)
    UIAccessibility.post(notification: .screenChanged, argument: headerView.accessibilitySearchField)
  }

  func announceSearchResults(count: Int) {
    let announcement = count == 0 ? L("search_not_found") : String(format: L("search_accessibility_results_count"), count)
    UIAccessibility.post(notification: .announcement, argument: announcement)
  }

  func close() {
    mapPointPickerViewController?.close()
    mapPointPickerViewController = nil
    isSearchExpanded = false
    updateAccessibilityModalState()
    headerView.setIsSearching(false)
    willMove(toParent: nil)
    presentationStepsController.close { [weak self] in
      self?.view.removeFromSuperview()
      self?.removeFromParent()
    }
  }

  func showMapPointPicker(title: String) {
    guard mapPointPickerViewController == nil else { return }
    guard let mapViewController = parent else {
      fatalError("SearchOnMapViewController is detached from its map controller")
    }

    let picker = MapPointPickerViewController(title: title,
                                              hint: L("choose_point_on_map_hint"),
                                              enableBounds: false,
                                              initialMercatorPosition: nil,
                                              shouldChangeViewport: false)
    picker.doneHandler = { [weak self] point in
      self?.mapPointPickerViewController = nil
      self?.interactor?.handle(.didSelectMapPoint(point))
    }
    picker.cancelHandler = { [weak self] in
      self?.mapPointPickerViewController = nil
      self?.interactor?.handle(.didCancelMapPoint)
    }
    mapPointPickerViewController = picker
    picker.present(in: mapViewController)
  }
}

// MARK: - ModallyPresentedViewController

extension SearchOnMapViewController: ModallyPresentedViewController {
  func presentationFrameDidChange(_ frame: CGRect) {
    let translationY = frame.origin.y
    resultsTableView.contentInset.bottom = translationY
    historyAndCategoryTabViewController.presentationFrameDidChange(frame)
    searchNoResultsView.presentationFrameDidChange(frame)
    searchingActivityView.presentationFrameDidChange(frame)
  }
}

// MARK: - UITableViewDataSource

extension SearchOnMapViewController: UITableViewDataSource {
  func tableView(_: UITableView, numberOfRowsInSection _: Int) -> Int {
    searchResults.count
  }

  func tableView(_ tableView: UITableView, cellForRowAt indexPath: IndexPath) -> UITableViewCell {
    let result = searchResults[indexPath.row]
    switch result.itemType {
    case .regular:
      let cell = tableView.dequeueReusableCell(cell: SearchCommonCell.self, indexPath: indexPath)
      cell.configure(with: result, isPartialMatching: searchResults.hasPartialMatch)
      return cell
    case .suggestion:
      let cell = tableView.dequeueReusableCell(cell: SearchSuggestionCell.self, indexPath: indexPath)
      cell.configure(with: result, isPartialMatching: true)
      let nextRow = indexPath.row + 1
      cell.isLastCell = nextRow == searchResults.count || searchResults[nextRow].itemType != .suggestion
      return cell
    @unknown default:
      fatalError("Unknown item type")
    }
  }
}

// MARK: - UITableViewDelegate

extension SearchOnMapViewController: UITableViewDelegate {
  func tableView(_ tableView: UITableView, didSelectRowAt indexPath: IndexPath) {
    let result = searchResults[indexPath.row]
    interactor?.handle(.didSelectResult(result, withQuery: headerView.searchQuery))
    tableView.deselectRow(at: indexPath, animated: true)
  }

  func scrollViewWillBeginDragging(_: UIScrollView) {
    interactor?.handle(.didStartDraggingSearch)
  }
}

// MARK: - SearchOnMapHeaderViewDelegate

extension SearchOnMapViewController: SearchOnMapHeaderViewDelegate {
  func searchBarTextDidBeginEditing(_: UISearchBar) {
    interactor?.handle(.didStartTyping)
  }

  func searchBar(_ searchBar: UISearchBar, textDidChange searchText: String) {
    guard !searchText.isEmpty else {
      interactor?.handle(.clearButtonDidTap)
      return
    }
    interactor?.handle(.didType(SearchQuery(searchText, locale: searchBar.textInputMode?.primaryLanguage, source: .typedText)))
  }

  func searchBarSearchButtonClicked(_ searchBar: UISearchBar) {
    guard let searchText = searchBar.text, !searchText.isEmpty else { return }
    interactor?.handle(.searchButtonDidTap(SearchQuery(searchText, locale: searchBar.textInputMode?.primaryLanguage, source: .typedText)))
  }

  func cancelButtonDidTap() {
    interactor?.handle(.closeSearch)
  }

  func grabberDidTap() {
    interactor?.handle(.didUpdatePresentationStep(.expanded, usesSidePanel: view.usesTabletLayout))
  }

  func currentLocationButtonDidTap() {
    interactor?.handle(.currentLocationButtonDidTap)
  }

  func chooseOnMapButtonDidTap() {
    interactor?.handle(.chooseOnMapButtonDidTap)
  }
}

// MARK: - SearchTabViewControllerDelegate

extension SearchOnMapViewController: SearchTabViewControllerDelegate {
  func searchTabController(_: SearchTabViewController, didSearch query: SearchQuery) {
    interactor?.handle(.didSelect(query))
  }
}

// MARK: - UIGestureRecognizerDelegate

extension SearchOnMapViewController: UIGestureRecognizerDelegate {
  func gestureRecognizerShouldBegin(_: UIGestureRecognizer) -> Bool {
    !view.usesTabletLayout
  }

  func gestureRecognizer(_ gestureRecognizer: UIGestureRecognizer, shouldRecognizeSimultaneouslyWith otherGestureRecognizer: UIGestureRecognizer) -> Bool {
    if gestureRecognizer is UIPanGestureRecognizer, otherGestureRecognizer is UIPanGestureRecognizer {
      // threshold is used to soften transition from the internal scroll zero content offset
      return internalScrollViewContentOffset < Constants.panGestureThreshold
    }
    return false
  }
}

// MARK: - ScrollViewDelegate

extension SearchOnMapViewController: UIScrollViewDelegate {
  func scrollViewDidScroll(_ scrollView: UIScrollView) {
    let hasContainerReachedTheTop = Int(availableAreaView.frame.origin.y) > Int(presentationStepsController.maxAvailableFrame.origin.y)
    let scrollViewHasZeroContentOffset = internalScrollViewContentOffset == 0
    let shouldLockScrollView = hasContainerReachedTheTop && scrollViewHasZeroContentOffset
    if shouldLockScrollView {
      scrollView.contentOffset.y = 0
    }
    internalScrollViewContentOffset = scrollView.contentOffset.y
  }

  func scrollViewWillEndDragging(_: UIScrollView, withVelocity _: CGPoint, targetContentOffset: UnsafeMutablePointer<CGPoint>) {
    // lock internal scroll view when the user fast scrolls screen to the top
    if internalScrollViewContentOffset == 0 {
      targetContentOffset.pointee = .zero
    }
  }
}
