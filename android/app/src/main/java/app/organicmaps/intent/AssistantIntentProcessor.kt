package app.organicmaps.intent

import android.content.Intent
import android.location.Location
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
import app.organicmaps.intent.geo.navigation.TravelMode
import app.organicmaps.sdk.Framework
import app.organicmaps.sdk.Map
import app.organicmaps.sdk.Router
import app.organicmaps.sdk.bookmarks.data.MapObject
import app.organicmaps.sdk.location.LocationHelper
import app.organicmaps.sdk.location.LocationListener
import app.organicmaps.sdk.location.LocationState
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.routing.RoutingOptions
import app.organicmaps.sdk.search.SearchEngine
import app.organicmaps.sdk.sound.TtsPlayer
import app.organicmaps.sdk.util.concurrency.UiThread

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

/** Plans the route to the destination. A destination given by its name is chosen in the search. */
private class NavigationHandler(private val activity: MwmActivity) : NavigationActionHandler {
    override fun navigate(lat: Double, lon: Double, query: String?, avoid: List<Avoid>, travelMode: TravelMode?) =
        planRoute(lat, lon, query, avoid, travelMode)

    // The navigation isn't started by itself on the phone either way.
    override fun showDirections(
        lat: Double,
        lon: Double,
        query: String?,
        avoid: List<Avoid>,
        travelMode: TravelMode?,
    ) = planRoute(lat, lon, query, avoid, travelMode)

    override fun addStop(lat: Double, lon: Double, query: String?) {
        val stop = createPoint(lat, lon, query)
        if (stop == null) {
            query?.let { search(activity, it) }
            return
        }
        val routing = RoutingController.get()
        // A followed track has no route points to extend, so the stop starts a new route instead.
        if ((routing.isNavigating || routing.isPlanning) && !routing.isFollowingTrack) {
            routing.addStop(stop)
        } else {
            planRoute(stop)
        }
    }

    private fun planRoute(lat: Double, lon: Double, query: String?, avoid: List<Avoid>, travelMode: TravelMode?) {
        val router = travelMode.toRouter()
        avoid.forEach { RoutingOptions.addOption(router, it.roadType) }
        val destination = createPoint(lat, lon, query)
        val routing = RoutingController.get()
        // A router change ends a followed track, but a search only lists places:
        // the track stays until one is routed to.
        if (destination != null || !routing.isFollowingTrack) {
            routing.setRouterType(router)
        }
        if (destination != null) {
            planRoute(destination)
        } else {
            query?.let { search(activity, it) }
        }
    }

    // Plans from the current position like the place page button, keeping the router chosen before.
    private fun planRoute(destination: MapObject) {
        SearchEngine.INSTANCE.cancelInteractiveSearch()
        activity.startLocationToPoint(destination)
        val routing = RoutingController.get()
        // Assistants usually launch the app before its first location fix.
        if (routing.isPlanning && routing.startPoint == null) {
            val locationHelper = MwmApplication.from(activity).locationHelper
            locationHelper.addListener(StartAtMyPosition(locationHelper))
        }
    }

    private companion object {
        fun createPoint(lat: Double, lon: Double, query: String?): MapObject? = if (lat.isNaN() || lon.isNaN()) {
            null
        } else {
            MapObject.createMapObject(MapObject.API_POINT, query.orEmpty(), "", lat, lon)
        }

        fun TravelMode?.toRouter(): Router = when (this) {
            TravelMode.Walk -> Router.Pedestrian
            TravelMode.Bicycle -> Router.Bicycle
            TravelMode.Transit -> Router.Transit
            TravelMode.Drive, TravelMode.Taxi, TravelMode.TwoWheeler, null -> Router.Vehicle
        }
    }
}

/** Starts the planned route at the first known position, unless the start is chosen before. */
private class StartAtMyPosition(private val locationHelper: LocationHelper) : LocationListener {
    // The renderer posts the task setting the core position after changing the mode, so it runs before ours.
    override fun onLocationUpdated(location: Location) {
        if (hasCorePosition()) UiThread.runLater(::setStart)
    }

    private fun setStart() {
        locationHelper.removeListener(this)
        val routing = RoutingController.get()
        val myPosition = locationHelper.myPosition
        if (routing.isPlanning && routing.startPoint == null && myPosition != null) {
            routing.setStartPoint(myPosition)
        }
    }

    private companion object {
        fun hasCorePosition(): Boolean {
            if (!Map.isEngineCreated()) return false
            val mode = LocationState.getMode()
            return mode != LocationState.PENDING_POSITION && mode != LocationState.NOT_FOLLOW_NO_POSITION
        }
    }
}

/** Lists the found places like a search link does. */
private class SearchHandler(private val activity: MwmActivity) : SearchActionHandler by DefaultSearchActionHandler() {
    override fun search(lat: Double, lon: Double, query: String) {
        if (!lat.isNaN() && !lon.isNaN()) {
            Framework.nativeStopLocationFollow()
            Framework.nativeSetViewportCenter(lat, lon, SEARCH_IN_VIEWPORT_ZOOM)
            // The search viewport isn't updated while the search covers the map.
            Framework.nativeSetSearchViewport(lat, lon, SEARCH_IN_VIEWPORT_ZOOM)
        }
        search(activity, query)
    }
}

/** Mutes the voice guidance. */
private class VoiceHandler : VoiceActionHandler by DefaultVoiceActionHandler() {
    override fun processVoiceGuidanceAction(enable: Boolean) = TtsPlayer.setEnabled(enable)
}

private const val SEARCH_IN_VIEWPORT_ZOOM = 16

private fun search(activity: MwmActivity, query: String) {
    SearchEngine.INSTANCE.cancelInteractiveSearch()
    activity.showSearch(query, null, false)
}
