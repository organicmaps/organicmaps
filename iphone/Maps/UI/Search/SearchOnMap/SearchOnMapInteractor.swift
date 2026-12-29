final class SearchOnMapInteractor: NSObject {
  private let presenter: SearchOnMapPresenter
  private let searchManager: SearchManager.Type
  private let routePointSelector: RoutePointSelecting?
  private weak var mapViewController: MapViewController?
  private var isUpdatesDisabled = false
  private var submitWhenReady = false
  private var isPlaceSelected = false
  private var isHiddenForPlacePage = false

  init(presenter: SearchOnMapPresenter,
       searchManager: SearchManager.Type = Search.self,
       routePointSelector: RoutePointSelecting? = nil,
       mapViewController: MapViewController? = nil) {
    self.presenter = presenter
    self.searchManager = searchManager
    self.routePointSelector = routePointSelector
    self.mapViewController = mapViewController
    super.init()
    searchManager.add(self)
    if routePointSelector != nil {
      mapViewController?.add(self)
    }
  }

  deinit {
    searchManager.remove(self)
    mapViewController?.remove(self)
  }

  func handle(_ event: SearchOnMap.Request) {
    let response = resolve(event)
    presenter.process(response)
  }

  func closeForReplacement() {
    prepareToCloseSearch()
    presenter.close(notifyObservers: false)
  }

  private func resolve(_ event: SearchOnMap.Request) -> SearchOnMap.Response {
    switch event {
    case .openSearch:
      return .showHistoryAndCategory

    case .hideSearch:
      return .setSearchScreenHidden(true)

    case .didStartDraggingSearch:
      return .setIsTyping(false)

    case .didStartTyping:
      submitWhenReady = false
      return .setIsTyping(true)

    case .didType(let searchText):
      return search(searchText, response: .startSearching)

    case .clearButtonDidTap:
      clearSearch()
      return .clearSearch

    case .currentLocationButtonDidTap:
      guard routePointSelector?.selectCurrentLocation() == true else { return .none }
      return closeSearch()

    case .chooseOnMapButtonDidTap:
      guard let routePointSelector, routePointSelector.isActive else { return .none }
      return .showMapPointPicker(routePointSelector.title)

    case .didSelectMapPoint(let point):
      guard routePointSelector?.select(mapPoint: point) == true else {
        return .setSearchScreenHidden(false)
      }
      return closeSearch()

    case .didCancelMapPoint:
      return closeSearch()

    case .refreshRoutePointActions:
      return .updateRoutePointActions(routePointActions)

    case .didSelect(let searchText):
      return processSelectedText(searchText)

    case .searchButtonDidTap(let searchText):
      return processSearchButtonDidTap(searchText)

    case .didSelectResult(let result, let query):
      return processSelectedResult(result, query: query)

    case .didSelectPlaceOnMap(let fitsBesideSearch):
      isPlaceSelected = true
      return fitsBesideSearch ? .none : hideForPlacePage()

    case .didDeselectPlaceOnMap(let restoreSearch):
      isPlaceSelected = false
      isHiddenForPlacePage = false
      return restoreSearch ? .setSearchScreenHidden(false) : .none

    case .didChangePlacePageFit(let fitsBesideSearch):
      return updateForPlacePageFit(fitsBesideSearch)

    case .didStartDraggingMap:
      return .setSearchScreenCompact

    case .didUpdatePresentationStep(let step, let usesSidePanel):
      searchManager.setSearchMode(searchModeForPresentationStep(step, usesSidePanel: usesSidePanel))
      return .updatePresentationStep(step)

    case .updateVisibleAreaInsets(let insets):
      mapViewController?.updateVisibleAreaInsets(for: self, insets: insets, updatingViewport: true)
      return .none

    case .closeSearch:
      return closeSearch()
    }
  }

  private func clearSearch() {
    submitWhenReady = false
    isUpdatesDisabled = true
    searchManager.clear()
  }

  private func processSearchButtonDidTap(_ query: SearchQuery) -> SearchOnMap.Response {
    searchManager.save(query)
    // A hidden sheet switches to viewport-only search, which cannot deliver bookmarks.
    submitWhenReady = presenter.isWaitingForResults
    return submitWhenReady ? .setSearchScreenCompact : showOnMap()
  }

  private func showOnMap() -> SearchOnMap.Response {
    // Navigation keeps following the user. Route point picking still fits the results.
    if !presenter.shouldHideForRouting {
      searchManager.updateViewportWithResults()
    }
    return .showOnTheMap
  }

  private func processSelectedText(_ query: SearchQuery) -> SearchOnMap.Response {
    if query.source != .history {
      searchManager.save(query)
    }
    return search(query, response: .selectQuery(query))
  }

  private func processSelectedResult(_ result: SearchResult, query: SearchQuery) -> SearchOnMap.Response {
    switch result.itemType {
    case .regular:
      searchManager.save(query)
      if let routePointSelector, routePointSelector.isActive {
        guard routePointSelector.select(searchResult: result) else { return .none }
        return closeSearch()
      }
      searchManager.showResult(at: result.index)
      return .none
    case .suggestion:
      let suggestionQuery = SearchQuery(result.suggestion,
                                        locale: query.locale,
                                        source: result.isPureSuggest ? .suggestion : .typedText)
      return search(suggestionQuery, response: .selectQuery(suggestionQuery))
    @unknown default:
      fatalError("Unsupported result type")
    }
  }

  private func search(_ query: SearchQuery, response: SearchOnMap.Response) -> SearchOnMap.Response {
    isUpdatesDisabled = false
    submitWhenReady = presenter.shouldHideForRouting && query.source == .history
    guard !searchManager.searchQuery(query) else { return response }
    // Debug commands start no search and have no completion callback.
    presenter.process(response)
    onSearchCompleted()
    return .none
  }

  private func hideForPlacePage() -> SearchOnMap.Response {
    guard !presenter.isSearchScreenHidden else { return .none }
    isHiddenForPlacePage = true
    return .setSearchScreenHidden(true)
  }

  /// Hides Search when the window becomes too narrow for both panels, and restores it once they fit again.
  private func updateForPlacePageFit(_ fitsBesideSearch: Bool) -> SearchOnMap.Response {
    guard isPlaceSelected else { return .none }
    guard fitsBesideSearch else { return hideForPlacePage() }
    guard isHiddenForPlacePage else { return .none }
    isHiddenForPlacePage = false
    return .setSearchScreenHidden(false)
  }

  private func closeSearch() -> SearchOnMap.Response {
    prepareToCloseSearch()
    return .close
  }

  private func prepareToCloseSearch() {
    clearSearch()
    routePointSelector?.cancel()
  }

  private var routePointActions: SearchOnMap.ViewModel.RoutePointActions? {
    guard let routePointSelector, routePointSelector.isActive else { return nil }
    return .init(title: routePointSelector.title,
                 canSelectCurrentLocation: routePointSelector.canSelectCurrentLocation)
  }

  private func searchModeForPresentationStep(_ step: SearchOnMapModalPresentationStep, usesSidePanel: Bool) -> SearchMode {
    switch step {
    case .expanded:
      // The expanded tablet-style side panel also shows results in the visible map viewport.
      return usesSidePanel ? .everywhereAndViewport : .everywhere
    case .halfScreen, .compact:
      return .everywhereAndViewport
    case .hidden:
      return .viewport
    }
  }
}

// MARK: - LocationModeListener

extension SearchOnMapInteractor: LocationModeListener {
  func processMyPositionStateModeEvent(_: MWMMyPositionMode) {
    handle(.refreshRoutePointActions)
  }
}

// MARK: - MWMSearchObserver

extension SearchOnMapInteractor: MWMSearchObserver {
  func onSearchCompleted() {
    showResults(completed: true)
  }

  func onSearchResultsUpdated() {
    showResults(completed: false)
  }

  private func showResults(completed: Bool) {
    guard !isUpdatesDisabled, searchManager.searchMode() != .viewport else { return }
    let results = searchManager.getResults()
    guard completed || !results.isEmpty else { return }
    presenter.process(.showResults(SearchOnMap.SearchResults(results), isSearchCompleted: completed))
    if submitWhenReady, completed || results.contains(where: { $0.itemType == .regular }) {
      submitWhenReady = false
      presenter.process(showOnMap())
    }
  }
}
