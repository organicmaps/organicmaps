package app.organicmaps.car.intent

import app.organicmaps.car.screens.search.SearchResultsScreen
import app.organicmaps.intent.geo.handlers.DefaultSearchActionHandler
import app.organicmaps.intent.geo.handlers.SearchActionHandler
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.util.log.Logger

/** Lists search results. Electric vehicle filters aren't supported. */
internal class CarSearchActionHandler(
    private val context: CarIntentContext,
    private val navigation: CarNavigationActionHandler,
) : SearchActionHandler by DefaultSearchActionHandler() {
    override fun search(lat: Double, lon: Double, query: String) {
        if (!context.requireCarDisplay()) {
            return
        }
        // There is no search along the route. A place chosen during navigation becomes the next stop.
        val listener = if (RoutingController.get().isNavigating) {
            SearchResultsScreen.OnPlaceSelectedListener { navigation.addStop(it) }
        } else {
            null
        }
        context.showSearch(query, lat, lon, listener)
    }

    override fun clearSearchResults() {
        if (!context.isCarDisplayUsed) {
            return
        }
        val screens = context.screenManager
        while (screens.stackSize > 1 && screens.top is SearchResultsScreen) {
            screens.pop()
        }
    }

    override fun selectSearchResult(index: Int) {
        if (!context.isCarDisplayUsed) {
            return
        }
        val results = context.screenManager.top as? SearchResultsScreen
        if (results == null) {
            Logger.w(TAG, "No search results are shown")
        } else if (!results.selectResult(index)) {
            Logger.w(TAG, "No search result at $index")
        }
    }

    private companion object {
        val TAG: String = CarSearchActionHandler::class.java.simpleName
    }
}
