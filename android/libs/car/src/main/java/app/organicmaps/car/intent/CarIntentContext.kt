package app.organicmaps.car.intent

import androidx.annotation.StringRes
import androidx.car.app.CarContext
import androidx.car.app.CarToast
import androidx.car.app.Screen
import androidx.car.app.ScreenManager
import app.organicmaps.car.screens.NavigationScreen
import app.organicmaps.car.screens.PlaceScreen
import app.organicmaps.car.screens.search.SearchResultsScreen
import app.organicmaps.car.screens.search.SearchScreen
import app.organicmaps.sdk.Framework
import app.organicmaps.sdk.OrganicMaps
import app.organicmaps.sdk.bookmarks.data.MapObject
import app.organicmaps.sdk.car.renderer.Renderer
import app.organicmaps.sdk.display.DisplayManager
import app.organicmaps.sdk.display.DisplayType
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.util.log.Logger

/** The car session state that the geo intent handlers present their results with. */
class CarIntentContext(
    internal val carContext: CarContext,
    internal val organicMaps: OrganicMaps,
    private val surfaceRenderer: Renderer,
    private val displayManager: DisplayManager,
    private val isDebug: Boolean,
) {
    /** Whether the intent has to be processed again once the phone hands the display over to the car. */
    var isWaitingForCarDisplay = false
        private set

    internal val screenManager: ScreenManager
        get() = carContext.getCarService(ScreenManager::class.java)

    internal val isCarDisplayUsed: Boolean
        get() = displayManager.isCarDisplayUsed

    /**
     * Car screens can't be shown while the phone displays the map, so the phone hands the display over to the car.
     *
     * @return `false` if the intent has to wait for the car display.
     */
    internal fun requireCarDisplay(): Boolean {
        if (displayManager.isCarDisplayUsed) {
            return true
        }
        Logger.i(TAG, "Switching to the car display")
        isWaitingForCarDisplay = true
        displayManager.changeDisplay(DisplayType.Car)
        return false
    }

    internal inline fun <reified T : Screen> findScreen(): T? =
        screenManager.screenStack.firstNotNullOfOrNull { it as? T }

    /** Ends the car guidance, a planned route or a followed track. */
    internal fun endRoute() {
        // Unlike a cancelled route, the Stop action doesn't report the trip as finished.
        findScreen<NavigationScreen>()?.exitNavigation()
        RoutingController.get().cancel()
    }

    /** Closes the route preview, e.g. after its route was cancelled. */
    internal fun finishRoutePreview() {
        screenManager.screenStack.filterIsInstance<PlaceScreen>().forEach { it.finish() }
    }

    /**
     * Previews a car route to the place instead of the current route.
     *
     * @param autoStart whether the host starts the navigation by itself after a timeout.
     */
    internal fun showPlace(place: MapObject, autoStart: Boolean) {
        // PlaceScreen plans a new route. It can't replace the guidance or a followed track.
        endRoute()
        screenManager.popToRoot()
        screenManager.push(placeScreenBuilder(place, autoStart).build())
    }

    /**
     * Shows the preview of the planned route, unless it is shown already.
     *
     * @param resumesNavigation whether the preview interrupts the navigation, e.g. for the route overview.
     */
    internal fun showRoutePlan(autoStart: Boolean, resumesNavigation: Boolean) {
        val destination = RoutingController.get().endPoint
        if (destination == null || screenManager.top is PlaceScreen) {
            return
        }
        screenManager.popToRoot()
        screenManager.push(placeScreenBuilder(destination, autoStart).setResumesNavigation(resumesNavigation).build())
    }

    /**
     * Lists the search results above the route preview or guidance, so that Back returns to it.
     *
     * @param lat latitude to search around outside navigation, or NaN.
     * @param lon longitude to search around outside navigation, or NaN.
     * @param listener replaces opening the place of a chosen result.
     */
    internal fun showSearch(
        query: String,
        lat: Double,
        lon: Double,
        listener: SearchResultsScreen.OnPlaceSelectedListener?,
    ) {
        // Moving the map would stop following the trip.
        if (!lat.isNaN() && !lon.isNaN() && !RoutingController.get().isNavigating) {
            Framework.nativeStopLocationFollow()
            Framework.nativeSetViewportCenter(lat, lon, SEARCH_IN_VIEWPORT_ZOOM)
            // The search viewport isn't updated while the search list covers the map.
            Framework.nativeSetSearchViewport(lat, lon, SEARCH_IN_VIEWPORT_ZOOM)
        }

        when {
            findScreen<NavigationScreen>() != null -> screenManager.popTo(NavigationScreen.MARKER)
            findScreen<PlaceScreen>() != null -> screenManager.popTo(PlaceScreen.MARKER)
            else -> screenManager.popToRoot()
        }
        screenManager.push(
            SearchScreen.Builder(carContext, organicMaps, surfaceRenderer)
                .setQuery(query)
                .setOnPlaceSelected(listener)
                .build(),
        )
    }

    internal fun showToast(@StringRes textId: Int) {
        CarToast.makeText(carContext, textId, CarToast.LENGTH_LONG).show()
    }

    private fun placeScreenBuilder(place: MapObject, autoStart: Boolean): PlaceScreen.Builder =
        PlaceScreen.Builder(carContext, organicMaps, surfaceRenderer)
            .setMapObject(place)
            .setAutoStart(autoStart)
            .setDebugMode(isDebug)

    private companion object {
        val TAG: String = CarIntentContext::class.java.simpleName
        const val SEARCH_IN_VIEWPORT_ZOOM = 16
    }
}
