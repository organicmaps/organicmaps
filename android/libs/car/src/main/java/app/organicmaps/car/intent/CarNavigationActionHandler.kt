package app.organicmaps.car.intent

import app.organicmaps.car.screens.search.SearchResultsScreen
import app.organicmaps.intent.geo.handlers.NavigationActionHandler
import app.organicmaps.intent.geo.navigation.Avoid
import app.organicmaps.intent.geo.navigation.TravelMode
import app.organicmaps.sdk.Framework
import app.organicmaps.sdk.Router
import app.organicmaps.sdk.bookmarks.data.MapObject
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.routing.RoutingOptions
import app.organicmaps.sdk.util.log.Logger

/** Plans driving routes. A destination given by a query is chosen from its search results. */
internal class CarNavigationActionHandler(private val context: CarIntentContext) : NavigationActionHandler {
    override fun navigate(lat: Double, lon: Double, query: String?, avoid: List<Avoid>, travelMode: TravelMode?) {
        if (context.requireCarDisplay()) {
            setRouteOptions(avoid, travelMode)
            showRoute(lat, lon, query, autoStart = true)
        }
    }

    override fun showDirections(
        lat: Double,
        lon: Double,
        query: String?,
        avoid: List<Avoid>,
        travelMode: TravelMode?,
    ) {
        if (context.requireCarDisplay()) {
            setRouteOptions(avoid, travelMode)
            showRoute(lat, lon, query, autoStart = false)
        }
    }

    override fun addStop(lat: Double, lon: Double, query: String?) {
        if (!context.requireCarDisplay()) {
            return
        }
        if (query.isNullOrBlank()) {
            addStop(createPoint(lat, lon))
        } else {
            context.showSearch(query, lat, lon, SearchResultsScreen.OnPlaceSelectedListener { addStop(it) })
        }
    }

    /** Adds the place as the next stop of the route, or starts a new route to it if there is no route to extend. */
    fun addStop(stop: MapObject) {
        val routing = RoutingController.get()
        // A followed track has no route points to extend.
        if (!(routing.isNavigating || routing.isPlanning) || routing.isFollowingTrack) {
            context.showPlace(stop, autoStart = true)
            return
        }
        if (!routing.isStopPointAllowed) {
            Logger.w(TAG, "The route can't have more stops")
            return
        }
        // The route is rebuilt in planning. Its preview continues the navigation by itself.
        routing.addStop(stop)
        context.showRoutePlan(autoStart = true)
    }

    private fun showRoute(lat: Double, lon: Double, query: String?, autoStart: Boolean) {
        if (query.isNullOrBlank()) {
            context.showPlace(createPoint(lat, lon), autoStart)
        } else {
            context.showSearch(
                query,
                lat,
                lon,
                SearchResultsScreen.OnPlaceSelectedListener { context.showPlace(it, autoStart) },
            )
        }
    }

    private companion object {
        val TAG: String = CarNavigationActionHandler::class.java.simpleName

        fun setRouteOptions(avoid: List<Avoid>, travelMode: TravelMode?) {
            if (travelMode != null && travelMode != TravelMode.Drive) {
                Logger.i(TAG, "Car routes are driven, ignoring the travel mode $travelMode")
            }
            avoid.forEach { RoutingOptions.addOption(Router.Vehicle, it.roadType) }
        }

        // Car rows need a title. The route point is named the same way.
        fun createPoint(lat: Double, lon: Double): MapObject {
            val title = Framework.nativeFormatLatLon(lat, lon, Framework.COORDINATES_FORMAT_DECIMAL)
            return MapObject.createMapObject(MapObject.API_POINT, title, "", lat, lon)
        }
    }
}
