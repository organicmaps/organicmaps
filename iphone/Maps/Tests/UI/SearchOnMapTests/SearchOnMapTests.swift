@testable import Organic_Maps__Debug_
import XCTest

final class SearchOnMapTests: XCTestCase {
  private var presenter: SearchOnMapPresenter!
  private var interactor: SearchOnMapInteractor!
  private var view: SearchOnMapViewMock!
  private var searchManager: SearchManagerMock.Type!
  private var routePointSelector: RoutePointSelectorMock!
  private var currentState: SearchOnMapState = .searching

  override func setUp() {
    super.setUp()
    searchManager = SearchManagerMock.self
    presenter = SearchOnMapPresenter(shouldHideForRouting: false,
                                     didChangeState: { [weak self] in self?.currentState = $0 })
    interactor = SearchOnMapInteractor(presenter: presenter, searchManager: searchManager)
    view = SearchOnMapViewMock()
    presenter.view = view
  }

  override func tearDown() {
    presenter = nil
    interactor = nil
    view = nil
    searchManager.results = .empty
    searchManager.setSearchMode(.everywhere)
    searchManager.updateViewportCallsCount = 0
    searchManager.showResultCallCount = 0
    searchManager.clearCallCount = 0
    routePointSelector = nil
    searchManager = nil
    super.tearDown()
  }

  func test_GivenViewIsLoading_WhenViewLoads_ThenShowsHistoryAndCategory() {
    interactor.handle(.openSearch)

    XCTAssertEqual(currentState, .searching)
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    XCTAssertEqual(view.viewModel.contentState, .historyAndCategory)
    XCTAssertEqual(view.viewModel.searchingText, nil)
    XCTAssertEqual(view.viewModel.isTyping, true)
  }

  func test_GivenInitialState_WhenSelectCategory_ThenUpdateSearchResultsAndShowMap() {
    interactor.handle(.openSearch)

    let query = SearchQuery("category", source: .category)
    interactor.handle(.didSelect(query))

    XCTAssertEqual(view.viewModel.presentationStep, .halfScreen)
    XCTAssertEqual(view.viewModel.contentState, .searching)
    XCTAssertEqual(view.viewModel.searchingText, query.text)
    XCTAssertEqual(view.viewModel.isTyping, false)

    let results = SearchResult.stubResults()
    searchManager.results = results

    XCTAssertEqual(currentState, .searching)
    XCTAssertEqual(view.viewModel.presentationStep, .halfScreen)
    XCTAssertEqual(view.viewModel.contentState, .results(results))
    XCTAssertEqual(view.viewModel.searchingText, nil)
    XCTAssertEqual(view.viewModel.isTyping, false)
  }

  func test_GivenInitialState_WhenTypeText_ThenUpdateSearchResults() {
    interactor.handle(.openSearch)

    let query = SearchQuery("text", source: .typedText)
    interactor.handle(.didType(query))

    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    XCTAssertEqual(view.viewModel.contentState, .searching)
    XCTAssertEqual(view.viewModel.searchingText, nil)
    XCTAssertEqual(view.viewModel.isTyping, true)

    let results = SearchResult.stubResults()
    searchManager.results = results

    XCTAssertEqual(currentState, .searching)
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    XCTAssertEqual(view.viewModel.contentState, .results(results))
    XCTAssertEqual(view.viewModel.searchingText, nil)
    XCTAssertEqual(view.viewModel.isTyping, true)
  }

  func test_GivenInitialState_WhenTypeDebugCommand_ThenShowNoResults() {
    interactor.handle(.openSearch)

    interactor.handle(.didType(SearchQuery("?dark", source: .typedText)))

    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    XCTAssertEqual(view.viewModel.contentState, .noResults)
    XCTAssertEqual(view.viewModel.isTyping, true)
  }

  func test_GivenInitialState_WhenSelectDebugCommandFromHistory_ThenShowNoResults() {
    interactor.handle(.openSearch)

    interactor.handle(.didSelect(SearchQuery("?dark", source: .history)))

    XCTAssertEqual(view.viewModel.presentationStep, .halfScreen)
    XCTAssertEqual(view.viewModel.contentState, .noResults)
    XCTAssertEqual(view.viewModel.isTyping, false)
  }

  func test_GivenInitialState_WhenTapSearch_ThenUpdateSearchResultsAndShowMap() {
    interactor.handle(.openSearch)

    let query = SearchQuery("text", source: .typedText)
    interactor.handle(.didType(query))

    let results = SearchResult.stubResults()
    searchManager.results = results

    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    XCTAssertEqual(view.viewModel.contentState, .results(results))
    XCTAssertEqual(view.viewModel.searchingText, nil)
    XCTAssertEqual(view.viewModel.isTyping, true)

    interactor.handle(.searchButtonDidTap(query))

    XCTAssertEqual(currentState, .searching)
    XCTAssertEqual(view.viewModel.presentationStep, .compact)
    XCTAssertEqual(view.viewModel.contentState, .results(results))
    XCTAssertEqual(view.viewModel.searchingText, nil)
    XCTAssertEqual(view.viewModel.isTyping, false)
  }

  func test_GivenHalfScreenSearch_WhenTapSearch_ThenShowMapInCompact() {
    interactor.handle(.openSearch)
    interactor.handle(.didUpdatePresentationStep(.halfScreen, usesSidePanel: false))
    XCTAssertEqual(view.viewModel.presentationStep, .halfScreen)

    let query = SearchQuery("text", source: .typedText)
    interactor.handle(.searchButtonDidTap(query))
    interactor.handle(.didUpdatePresentationStep(view.viewModel.presentationStep, usesSidePanel: false))

    XCTAssertEqual(view.viewModel.presentationStep, .compact)
    XCTAssertEqual(view.viewModel.isTyping, false)
    XCTAssertEqual(searchManager.searchMode(), .everywhereAndViewport)
  }

  func test_GivenResults_WhenTapSearch_ThenUpdateViewport() {
    interactor.handle(.openSearch)
    let query = SearchQuery("text", source: .typedText)
    interactor.handle(.didType(query))
    searchManager.results = SearchResult.stubResults()

    interactor.handle(.searchButtonDidTap(query))
    XCTAssertEqual(searchManager.updateViewportCallsCount, 1)
  }

  func test_GivenRouting_WhenTapSearch_ThenHideSearchAndKeepViewport() {
    presenter = SearchOnMapPresenter(shouldHideForRouting: true,
                                     didChangeState: { [weak self] in self?.currentState = $0 })
    interactor = SearchOnMapInteractor(presenter: presenter, searchManager: searchManager)
    presenter.view = view
    interactor.handle(.openSearch)

    let query = SearchQuery("text", source: .typedText)
    interactor.handle(.didType(query))
    interactor.handle(.searchButtonDidTap(query))

    XCTAssertEqual(view.viewModel.presentationStep, .hidden)
    XCTAssertEqual(searchManager.updateViewportCallsCount, 0)
  }

  func test_GivenSearchIsOpened_WhenMapIsDragged_ThenCollapseSearchScreen() {
    interactor.handle(.openSearch)
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)

    interactor.handle(.didStartDraggingMap)
    XCTAssertEqual(view.viewModel.presentationStep, .compact)
  }

  func test_GivenSearchIsOpened_WhenModalPresentationScreenIsDragged_ThenDisableTyping() {
    interactor.handle(.openSearch)
    XCTAssertEqual(view.viewModel.isTyping, true)

    interactor.handle(.didStartDraggingSearch)
    XCTAssertEqual(view.viewModel.isTyping, false)
  }

  func test_GivenResultsOnScreen_WhenSelectResult_ThenHideSearch() {
    interactor.handle(.openSearch)
    XCTAssertEqual(view.viewModel.isTyping, true)

    let query = SearchQuery("text", source: .typedText)
    interactor.handle(.didSelect(query))

    let results = SearchResult.stubResults()
    searchManager.results = results

    interactor.handle(.didSelectResult(results[0], withQuery: query))
    if isiPad {
      XCTAssertEqual(currentState, .searching)
      XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    } else {
      XCTAssertEqual(currentState, .hidden)
      XCTAssertEqual(view.viewModel.presentationStep, .hidden)
    }
  }

  func test_GivenSearchIsActive_WhenSelectPlaceOnMap_ThenHideSearch() {
    interactor.handle(.openSearch)
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)

    interactor.handle(.didSelectPlaceOnMap)

    if isiPad {
      XCTAssertNotEqual(view.viewModel.presentationStep, .hidden)
    } else {
      XCTAssertEqual(view.viewModel.presentationStep, .hidden)
    }
  }

  func test_GivenSearchIsHidden_WhenPPDeselected_ThenShowSearch() {
    interactor.handle(.openSearch)
    XCTAssertEqual(view.viewModel.isTyping, true)

    let query = SearchQuery("text", source: .typedText)
    interactor.handle(.didSelect(query))

    let results = SearchResult.stubResults()
    searchManager.results = results

    interactor.handle(.didSelectResult(results[0], withQuery: query))
    if isiPad {
      XCTAssertEqual(currentState, .searching)
      XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    } else {
      XCTAssertEqual(currentState, .hidden)
      XCTAssertEqual(view.viewModel.presentationStep, .hidden)
    }

    interactor.handle(.didDeselectPlaceOnMap)
    XCTAssertEqual(currentState, .searching)
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
  }

  func test_GivenSearchIsOpen_WhenCloseSearch_ThenHideSearch() {
    interactor.handle(.openSearch)
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)

    interactor.handle(.closeSearch)
    XCTAssertEqual(currentState, .closed)
  }

  func test_GivenSearchIsBeingReplaced_WhenClosed_ThenDoesNotNotifyObservers() {
    interactor.handle(.openSearch)

    interactor.closeForReplacement()

    XCTAssertEqual(view.closeCallCount, 1)
    XCTAssertEqual(currentState, .searching)
  }

  func test_GivenSearchHasText_WhenClearSearch_ThenShowHistoryAndCategory() {
    interactor.handle(.openSearch)

    let query = SearchQuery("text", source: .typedText)
    interactor.handle(.didSelect(query))

    interactor.handle(.clearButtonDidTap)
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    XCTAssertEqual(view.viewModel.contentState, .historyAndCategory)
    XCTAssertEqual(view.viewModel.searchingText, "")
    XCTAssertEqual(view.viewModel.isTyping, true)
  }

  func test_GivenSearchExecuted_WhenNoResults_ThenShowNoResults() {
    interactor.handle(.openSearch)

    let query = SearchQuery("text", source: .typedText)
    interactor.handle(.didSelect(query))

    searchManager.results = SearchOnMap.SearchResults([])
    interactor.onSearchCompleted()

    XCTAssertEqual(view.viewModel.contentState, .noResults)
  }

  func test_GivenSearchIsActive_WhenSelectSuggestion_ThenReplaceWithSuggestion() {
    interactor.handle(.openSearch)

    let query = SearchQuery("ca", source: .typedText)
    interactor.handle(.didType(query))

    let result = SearchResult(titleText: "", type: .suggestion, suggestion: "cafe")
    interactor.handle(.didSelectResult(result, withQuery: query))

    XCTAssertEqual(view.viewModel.searchingText, "cafe")
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    XCTAssertEqual(view.viewModel.contentState, .searching)
    XCTAssertEqual(view.viewModel.isTyping, true)
  }

  func test_GivenSearchIsActive_WhenPasteDeeplink_ThenShowResult() {
    interactor.handle(.openSearch)

    let query = SearchQuery("om://search?cll=42.0,44.0&query=Toilet", source: .deeplink)
    interactor.handle(.didSelect(query))

    let result = SearchResult(titleText: "some result", type: .regular, suggestion: "")
    let results = SearchOnMap.SearchResults([result])
    searchManager.results = results
    interactor.onSearchCompleted()

    XCTAssertEqual(view.viewModel.contentState, .results(results))
    XCTAssertEqual(view.viewModel.presentationStep, .halfScreen)
    XCTAssertEqual(view.viewModel.isTyping, false) // No typing when deeplink is used
  }

  func test_GivenSearchIsActive_WhenPresentationStepUpdate_ThenUpdateSearchMode() {
    interactor.handle(.openSearch)
    interactor.handle(.didUpdatePresentationStep(view.viewModel.presentationStep, usesSidePanel: false))
    XCTAssertEqual(searchManager.searchMode(), .everywhere)

    interactor.handle(.didUpdatePresentationStep(.halfScreen, usesSidePanel: false))
    XCTAssertEqual(searchManager.searchMode(), .everywhereAndViewport)

    interactor.handle(.didUpdatePresentationStep(.compact, usesSidePanel: false))
    XCTAssertEqual(searchManager.searchMode(), .everywhereAndViewport)

    interactor.handle(.didUpdatePresentationStep(.hidden, usesSidePanel: false))
    XCTAssertEqual(searchManager.searchMode(), .viewport)

    interactor.handle(.didUpdatePresentationStep(.expanded, usesSidePanel: false))
    XCTAssertEqual(searchManager.searchMode(), .everywhere)
  }

  func test_GivenSidePanel_WhenSearchIsExpanded_ThenSearchesViewport() {
    interactor.handle(.openSearch)
    interactor.handle(.didUpdatePresentationStep(view.viewModel.presentationStep, usesSidePanel: true))
    XCTAssertEqual(searchManager.searchMode(), .everywhereAndViewport)
  }

  func test_GivenExpandedTypedSearch_WhenSwitchingBetweenSheetAndSidePanel_ThenUpdatesSearchMode() {
    let container = SidePanelContainerViewController()
    container.view.frame = CGRect(x: 0, y: 0, width: 800, height: 600)
    let presentedView = UIView()
    container.view.addSubview(presentedView)
    // Forwards step updates as SearchOnMapViewController does.
    let stepsController = ModalPresentationStepsController(presentedView: presentedView,
                                                           containerViewController: container,
                                                           stepStrategy: SearchOnMapModalPresentationStepStrategy(),
                                                           currentStep: .hidden) { [interactor] update in
      if case .didUpdateStep(let step) = update {
        interactor?.handle(.didUpdatePresentationStep(step, usesSidePanel: container.view.usesTabletLayout))
      }
    }
    stepsController.setInitialState()
    interactor.handle(.openSearch)
    interactor.handle(.didType(SearchQuery("text", source: .typedText)))
    stepsController.setStep(view.viewModel.presentationStep)
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    XCTAssertEqual(searchManager.searchMode(), .everywhere)

    container.containerView.usesSidePanel = true
    stepsController.updateFrame()
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    XCTAssertEqual(searchManager.searchMode(), .everywhereAndViewport)

    container.containerView.usesSidePanel = false
    stepsController.updateFrame()
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
    XCTAssertEqual(searchManager.searchMode(), .everywhere)
  }

  func test_GivenNarrowWindow_WhenPlaceIsSelected_ThenHidesSearchUntilBothPanelsFit() {
    var fits = false
    makeInteractor(placePageFitsBesideSearch: { fits })
    interactor.handle(.openSearch)
    let query = SearchQuery("category", source: .category)
    interactor.handle(.didSelect(query))
    let results = SearchResult.stubResults()
    searchManager.results = results

    interactor.handle(.didSelectResult(results[0], withQuery: query))
    interactor.handle(.didSelectPlaceOnMap)
    XCTAssertEqual(view.viewModel.presentationStep, .hidden)

    fits = true
    interactor.handle(.didChangePlacePageFit)
    XCTAssertEqual(view.viewModel.presentationStep, .halfScreen)

    fits = false
    interactor.handle(.didChangePlacePageFit)
    XCTAssertEqual(view.viewModel.presentationStep, .hidden)

    interactor.handle(.didDeselectPlaceOnMap)
    XCTAssertEqual(view.viewModel.presentationStep, .halfScreen)
  }

  func test_GivenWideWindow_WhenPlaceIsSelected_ThenKeepsSearchUntilWindowNarrows() {
    var fits = true
    makeInteractor(placePageFitsBesideSearch: { fits })
    interactor.handle(.openSearch)

    interactor.handle(.didSelectPlaceOnMap)
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)

    fits = false
    interactor.handle(.didChangePlacePageFit)
    XCTAssertEqual(view.viewModel.presentationStep, .hidden)

    fits = true
    interactor.handle(.didChangePlacePageFit)
    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
  }

  func test_GivenNoSelectedPlace_WhenWindowNarrows_ThenKeepsSearch() {
    var fits = true
    makeInteractor(placePageFitsBesideSearch: { fits })
    interactor.handle(.openSearch)

    fits = false
    interactor.handle(.didChangePlacePageFit)

    XCTAssertEqual(view.viewModel.presentationStep, .expanded)
  }

  func test_GivenRoutePointSearch_WhenSearchOpens_ThenShowsRoutePointActions() {
    configureRoutePointSearch()

    interactor.handle(.openSearch)

    XCTAssertEqual(view.viewModel.routePointActions,
                   .init(title: routePointSelector.title, canSelectCurrentLocation: true))
  }

  func test_GivenRoutePointSearch_WhenRegularResultIsSelected_ThenSelectsRoutePointAndCloses() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)
    let result = SearchResult()

    interactor.handle(.didSelectResult(result, withQuery: SearchQuery("cafe", source: .typedText)))

    XCTAssertTrue(routePointSelector.selectedSearchResult === result)
    XCTAssertEqual(searchManager.showResultCallCount, 0)
    XCTAssertEqual(view.closeCallCount, 1)
    XCTAssertEqual(currentState, .closed)
    assertRoutePointSearchClosed()
  }

  func test_GivenRoutePointSearch_WhenCategoryIsSelected_ThenShowsSelectableResults() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)
    let query = SearchQuery("cafe", source: .category)

    interactor.handle(.didSelect(query))

    XCTAssertEqual(view.viewModel.presentationStep, .halfScreen)
    let results = SearchResult.stubResults()
    searchManager.results = results
    XCTAssertEqual(view.viewModel.contentState, .results(results))

    interactor.handle(.didSelectResult(results[0], withQuery: query))

    XCTAssertTrue(routePointSelector.selectedSearchResult === results[0])
    XCTAssertEqual(view.closeCallCount, 1)
  }

  func test_GivenRoutePointSearch_WhenResultsAreShown_ThenRetainsRoutePointActionsConfiguration() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)
    let query = SearchQuery("cafe", source: .typedText)

    interactor.handle(.didSelect(query))
    searchManager.results = SearchResult.stubResults()

    XCTAssertNotNil(view.viewModel.routePointActions)
  }

  func test_GivenRoutePointSearch_WhenCurrentLocationIsSelected_ThenSelectsAndCloses() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)

    interactor.handle(.currentLocationButtonDidTap)

    XCTAssertEqual(routePointSelector.selectCurrentLocationCallCount, 1)
    XCTAssertEqual(view.closeCallCount, 1)
    assertRoutePointSearchClosed()
  }

  func test_GivenRoutePointSearch_WhenChoosingOnMap_ThenPresentsPickerAndCommitsPoint() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)

    interactor.handle(.chooseOnMapButtonDidTap)

    XCTAssertEqual(view.mapPointPickerTitle, routePointSelector.title)
    XCTAssertEqual(view.viewModel.presentationStep, .hidden)
    XCTAssertFalse(view.viewModel.isTyping)
    XCTAssertEqual(currentState, .mapPointPicker)

    let point = CGPoint(x: 12, y: 34)
    interactor.handle(.didSelectMapPoint(point))

    XCTAssertEqual(routePointSelector.selectedMapPoint, point)
    XCTAssertEqual(view.closeCallCount, 1)
    assertRoutePointSearchClosed()
  }

  func test_GivenHiddenRoutePointSearch_WhenLocationAvailabilityChanges_ThenReopensWithCurrentActions() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)

    for canSelectCurrentLocation in [false, true] {
      interactor.handle(.hideSearch)
      let renderCount = view.renderCallCount
      routePointSelector.canSelectCurrentLocation = canSelectCurrentLocation

      interactor.processMyPositionStateModeEvent(.notFollowNoPosition)

      XCTAssertEqual(currentState, .hidden)
      XCTAssertEqual(view.renderCallCount, renderCount)
      interactor.handle(.didDeselectPlaceOnMap)
      XCTAssertEqual(view.viewModel.routePointActions?.canSelectCurrentLocation, canSelectCurrentLocation)
      XCTAssertEqual(currentState, .searching)
    }
  }

  func test_GivenMapPointPicker_WhenLocationAvailabilityChanges_ThenKeepsPickerUntilSelectionFinishes() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)
    interactor.handle(.chooseOnMapButtonDidTap)
    let renderCount = view.renderCallCount
    routePointSelector.canSelectCurrentLocation = false

    interactor.processMyPositionStateModeEvent(.notFollowNoPosition)

    XCTAssertEqual(currentState, .mapPointPicker)
    XCTAssertEqual(view.viewModel.presentationStep, .hidden)
    XCTAssertEqual(view.renderCallCount, renderCount)

    routePointSelector.shouldSelect = false
    interactor.handle(.didSelectMapPoint(CGPoint(x: 12, y: 34)))

    XCTAssertEqual(currentState, .searching)
    XCTAssertEqual(view.viewModel.routePointActions?.canSelectCurrentLocation, false)
    XCTAssertTrue(routePointSelector.isActive)
  }

  func test_GivenRoutePointSearch_WhenSearchIsSubmitted_ThenShowsResultsOnMapAndKeepsSelectionActive() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)
    let query = SearchQuery("cafe", source: .typedText)
    interactor.handle(.didType(query))
    searchManager.results = SearchResult.stubResults()

    interactor.handle(.searchButtonDidTap(query))

    XCTAssertEqual(view.viewModel.presentationStep, .compact)
    XCTAssertEqual(searchManager.updateViewportCallsCount, 1)
    XCTAssertTrue(routePointSelector.isActive)
    XCTAssertEqual(view.closeCallCount, 0)
  }

  func test_GivenRoutePointSearch_WhenReplaced_ThenCancelsSelectionWithoutNotifyingClosure() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)

    interactor.closeForReplacement()

    XCTAssertFalse(routePointSelector.isActive)
    XCTAssertEqual(routePointSelector.cancelCallCount, 1)
    XCTAssertEqual(view.closeCallCount, 1)
    XCTAssertEqual(currentState, .searching)
  }

  func test_GivenMapPointPicker_WhenCancelled_ThenCancelsRoutePointSearch() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)
    interactor.handle(.chooseOnMapButtonDidTap)

    interactor.handle(.didCancelMapPoint)

    XCTAssertEqual(routePointSelector.cancelCallCount, 1)
    XCTAssertEqual(view.closeCallCount, 1)
    XCTAssertEqual(currentState, .closed)
  }

  func test_GivenRoutePointSearch_WhenResultIsRejected_ThenKeepsSearchOpen() {
    configureRoutePointSearch()
    routePointSelector.shouldSelect = false
    interactor.handle(.openSearch)
    let query = SearchQuery("cafe", source: .typedText)
    interactor.handle(.didSelect(query))
    let results = SearchResult.stubResults()
    searchManager.results = results

    interactor.handle(.didSelectResult(results[0], withQuery: query))

    XCTAssertTrue(routePointSelector.selectedSearchResult === results[0])
    XCTAssertEqual(view.closeCallCount, 0)
    XCTAssertEqual(searchManager.showResultCallCount, 0)
  }

  func test_GivenRoutePointSearch_WhenCurrentLocationIsRejected_ThenKeepsSearchOpen() {
    configureRoutePointSearch()
    routePointSelector.shouldSelect = false
    interactor.handle(.openSearch)

    interactor.handle(.currentLocationButtonDidTap)

    XCTAssertEqual(routePointSelector.selectCurrentLocationCallCount, 1)
    XCTAssertEqual(view.closeCallCount, 0)
  }

  func test_GivenMapPointPicker_WhenPointIsRejected_ThenReopensSearch() {
    configureRoutePointSearch()
    routePointSelector.shouldSelect = false
    interactor.handle(.openSearch)
    interactor.handle(.chooseOnMapButtonDidTap)
    XCTAssertEqual(view.viewModel.presentationStep, .hidden)

    let point = CGPoint(x: 12, y: 34)
    interactor.handle(.didSelectMapPoint(point))

    XCTAssertEqual(routePointSelector.selectedMapPoint, point)
    XCTAssertEqual(view.closeCallCount, 0)
    XCTAssertNotEqual(view.viewModel.presentationStep, .hidden)
  }

  func test_GivenRoutePointSearch_WhenClosed_ThenCancelsPendingSelection() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)

    interactor.handle(.closeSearch)

    XCTAssertEqual(routePointSelector.cancelCallCount, 1)
  }

  func test_GivenClosedRoutePointSearch_WhenLateSearchCallbacksArrive_ThenIgnoresResults() {
    configureRoutePointSearch()
    interactor.handle(.openSearch)
    interactor.handle(.currentLocationButtonDidTap)
    let renderCount = view.renderCallCount

    // Assigning results emits onSearchCompleted through SearchManagerMock.
    searchManager.results = SearchResult.stubResults()
    XCTAssertEqual(view.renderCallCount, renderCount)
    XCTAssertEqual(currentState, .closed)

    interactor.onSearchResultsUpdated()
    XCTAssertEqual(view.renderCallCount, renderCount)
    XCTAssertEqual(currentState, .closed)
  }

  private func makeInteractor(placePageFitsBesideSearch: @escaping () -> Bool) {
    interactor = SearchOnMapInteractor(presenter: presenter,
                                       searchManager: searchManager,
                                       placePageFitsBesideSearch: placePageFitsBesideSearch)
  }

  private func configureRoutePointSearch() {
    routePointSelector = RoutePointSelectorMock()
    presenter = SearchOnMapPresenter(shouldHideForRouting: false,
                                     routePointActions: .init(title: routePointSelector.title,
                                                              canSelectCurrentLocation: true),
                                     didChangeState: { [weak self] in self?.currentState = $0 })
    interactor = SearchOnMapInteractor(presenter: presenter,
                                       searchManager: searchManager,
                                       routePointSelector: routePointSelector)
    view = SearchOnMapViewMock()
    presenter.view = view
  }

  private func assertRoutePointSearchClosed(file: StaticString = #filePath, line: UInt = #line) {
    XCTAssertFalse(routePointSelector.isActive, file: file, line: line)
    XCTAssertEqual(searchManager.clearCallCount, 1, file: file, line: line)
    XCTAssertEqual(currentState, .closed, file: file, line: line)
  }
}

// MARK: - Mocks

private final class SidePanelContainerView: UIView {
  var usesSidePanel = false
  override var usesTabletLayout: Bool { usesSidePanel }
}

private final class SidePanelContainerViewController: UIViewController {
  let containerView = SidePanelContainerView()

  override func loadView() {
    view = containerView
  }
}

private class SearchOnMapViewMock: SearchOnMapView {
  var viewModel: SearchOnMap.ViewModel = .initial
  var scrollViewDelegate: (any UIScrollViewDelegate)?
  var closeCallCount = 0
  var renderCallCount = 0
  var mapPointPickerTitle: String?

  func render(_ viewModel: SearchOnMap.ViewModel) {
    renderCallCount += 1
    self.viewModel = viewModel
  }

  func close() {
    closeCallCount += 1
  }

  func show() {}

  func showMapPointPicker(title: String) {
    mapPointPickerTitle = title
  }
}

private class SearchManagerMock: SearchManager {
  static var observers = ListenerContainer<MWMSearchObserver>()
  static var results = SearchOnMap.SearchResults.empty {
    didSet {
      observers.forEach { $0.onSearchCompleted?() }
    }
  }

  private static var _searchMode: SearchMode = .everywhere
  static var updateViewportCallsCount = 0
  static var showResultCallCount = 0
  static var clearCallCount = 0

  static func add(_ observer: any MWMSearchObserver) {
    observers.addListener(observer)
  }

  static func remove(_ observer: any MWMSearchObserver) {
    observers.removeListener(observer)
  }

  static func save(_: SearchQuery) {}
  // Debug commands start no search.
  static func searchQuery(_ query: SearchQuery) -> Bool { !query.text.hasPrefix("?") }
  static func showResult(at _: UInt) {
    showResultCallCount += 1
  }

  static func updateViewportWithResults() { updateViewportCallsCount += 1 }
  static func clear() { clearCallCount += 1 }
  static func getResults() -> [SearchResult] { results.results }
  static func searchMode() -> SearchMode { _searchMode }
  static func setSearchMode(_ mode: SearchMode) { _searchMode = mode }
}

private final class RoutePointSelectorMock: RoutePointSelecting {
  var isActive = true
  var title = "Choose destination"
  var canSelectCurrentLocation = true
  var shouldSelect = true
  var selectCurrentLocationCallCount = 0
  var selectedSearchResult: SearchResult?
  var selectedMapPoint: CGPoint?
  var cancelCallCount = 0

  func selectCurrentLocation() -> Bool {
    selectCurrentLocationCallCount += 1
    return completeSelection()
  }

  func select(searchResult: SearchResult) -> Bool {
    selectedSearchResult = searchResult
    return completeSelection()
  }

  func select(mapPoint: CGPoint) -> Bool {
    selectedMapPoint = mapPoint
    return completeSelection()
  }

  func cancel() {
    cancelCallCount += 1
    isActive = false
  }

  private func completeSelection() -> Bool {
    if shouldSelect {
      isActive = false
    }
    return shouldSelect
  }
}

private extension SearchResult {
  static func stubResults() -> SearchOnMap.SearchResults {
    SearchOnMap.SearchResults([
      SearchResult(),
      SearchResult(),
      SearchResult(),
    ])
  }
}
