package app.organicmaps.intent

import android.content.Intent
import app.organicmaps.MwmActivity
import app.organicmaps.MwmApplication
import app.organicmaps.intent.geo.GeoIntentProcessor
import app.organicmaps.intent.geo.GeoViewIntent
import app.organicmaps.intent.geo.handlers.DefaultAvoidActionHandler
import app.organicmaps.intent.geo.handlers.DefaultControlActionHandler
import app.organicmaps.intent.geo.handlers.DefaultReportActionHandler
import app.organicmaps.intent.geo.handlers.DefaultSearchActionHandler
import app.organicmaps.intent.geo.handlers.DefaultVoiceActionHandler
import app.organicmaps.intent.geo.handlers.NavigationActionHandler
import app.organicmaps.intent.geo.handlers.SearchActionHandler
import app.organicmaps.intent.geo.handlers.VoiceActionHandler
import app.organicmaps.intent.geo.navigation.Avoid
import app.organicmaps.intent.geo.navigation.Destination
import app.organicmaps.intent.geo.navigation.TravelMode
import app.organicmaps.sdk.Framework
import app.organicmaps.sdk.Router
import app.organicmaps.sdk.bookmarks.data.MapObject
import app.organicmaps.sdk.routing.MyPositionStart
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.routing.RoutingOptions
import app.organicmaps.sdk.search.SearchEngine
import app.organicmaps.sdk.sound.TtsPlayer

/** Plans routes, searches and controls the map for the navigation, search and custom action intents of assistants. */
class AssistantIntentProcessor : IntentProcessor {
    override fun process(intent: Intent, activity: MwmActivity): Boolean {
        // Other apps open places with geo links, which are processed like the links of Organic Maps.
        val search = GeoViewIntent.fromIntent(intent)
        if (search != null && search.entry != GeoViewIntent.ASSISTANT_ENTRY) {
            return false
        }
        val processor = GeoIntentProcessor(
            DefaultAvoidActionHandler(),
            DefaultControlActionHandler(activity, MwmApplication.from(activity).locationHelper),
            NavigationHandler(activity),
            DefaultReportActionHandler(),
            SearchHandler(activity),
            VoiceHandler(),
        )
        return processor.processIntent(intent)
    }
}

/** Plans the route to the destination. A destination given by a query is chosen in the search. */
private class NavigationHandler(private val activity: MwmActivity) : NavigationActionHandler {
    // The navigation isn't started by itself on the phone either way.
    override fun navigate(destination: Destination, avoid: List<Avoid>, travelMode: TravelMode?) =
        planRoute(destination, avoid, travelMode)

    override fun showDirections(destination: Destination, avoid: List<Avoid>, travelMode: TravelMode?) =
        planRoute(destination, avoid, travelMode)

    override fun addStop(stop: Destination) {
        val query = stop.query
        if (!query.isNullOrBlank()) {
            search(activity, stop.lat, stop.lon, query)
            return
        }
        val point = createPoint(stop)
        val routing = RoutingController.get()
        // A followed track has no route points to extend, so the stop starts a new route instead.
        if ((routing.isNavigating || routing.isPlanning) && !routing.isFollowingTrack) {
            routing.addStop(point)
        } else {
            planRoute(point)
        }
    }

    private fun planRoute(destination: Destination, avoid: List<Avoid>, travelMode: TravelMode?) {
        val router = travelMode.toRouter()
        avoid.forEach { RoutingOptions.addOption(router, it.roadType) }
        val routing = RoutingController.get()
        val query = destination.query
        if (query.isNullOrBlank()) {
            routing.setRouterType(router)
            planRoute(createPoint(destination))
            return
        }
        // A router change ends a followed track and the guidance, but a search only lists places:
        // both stay until one is routed to.
        if (!(routing.isNavigating || routing.isFollowingTrack)) {
            routing.setRouterType(router)
        }
        search(activity, destination.lat, destination.lon, query)
    }

    // Plans from the current position like the place page button, keeping the router chosen before.
    private fun planRoute(destination: MapObject) {
        SearchEngine.INSTANCE.cancelInteractiveSearch()
        activity.startLocationToPoint(destination)
        // Assistants usually launch the app before its first location fix.
        MyPositionStart(MwmApplication.from(activity).locationHelper).waitForStart()
    }

    private companion object {
        fun createPoint(destination: Destination): MapObject = MapObject.createMapObject(
            MapObject.API_POINT,
            destination.label.orEmpty(),
            "",
            destination.lat,
            destination.lon,
        )

        fun TravelMode?.toRouter(): Router = when (this) {
            TravelMode.Walk -> Router.Pedestrian
            TravelMode.Bicycle -> Router.Bicycle
            TravelMode.Transit -> Router.Transit
            TravelMode.Drive, TravelMode.Taxi, TravelMode.TwoWheeler, null -> Router.Vehicle
        }
    }
}

/** Lists the found places like a search link does. */
private class SearchHandler(private val activity: MwmActivity) : SearchActionHandler by DefaultSearchActionHandler() {
    override fun search(lat: Double, lon: Double, query: String) = search(activity, lat, lon, query)
}

/** Mutes the voice guidance. */
private class VoiceHandler : VoiceActionHandler by DefaultVoiceActionHandler() {
    override fun processVoiceGuidanceAction(enable: Boolean) = TtsPlayer.setEnabled(enable)
}

private const val SEARCH_IN_VIEWPORT_ZOOM = 16

// The search is biased to the coordinates, e.g. where the user is.
private fun search(activity: MwmActivity, lat: Double, lon: Double, query: String) {
    // Moving the map would stop following the guidance.
    if (!lat.isNaN() && !lon.isNaN() && !RoutingController.get().isNavigating) {
        Framework.nativeStopLocationFollow()
        Framework.nativeSetViewportCenter(lat, lon, SEARCH_IN_VIEWPORT_ZOOM)
        // The search viewport isn't updated while the search covers the map.
        Framework.nativeSetSearchViewport(lat, lon, SEARCH_IN_VIEWPORT_ZOOM)
    }
    SearchEngine.INSTANCE.cancelInteractiveSearch()
    activity.showSearch(query, null, false)
}
