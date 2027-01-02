package app.organicmaps.intent.geo.handlers

import android.annotation.SuppressLint
import android.content.Context
import app.organicmaps.sdk.Framework
import app.organicmaps.sdk.Map
import app.organicmaps.sdk.location.LocationHelper
import app.organicmaps.sdk.location.LocationState
import app.organicmaps.sdk.location.LocationUtils
import app.organicmaps.sdk.maplayer.Mode
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.util.log.Logger

/**
 * Controls the route and the map the same way on the phone and in the car. Going back and returning to the map depend
 * on the screens of each. Traffic and alternative routes aren't supported.
 */
class DefaultControlActionHandler(private val context: Context, private val locationHelper: LocationHelper) :
    ControlActionHandler {
    override fun exitNavigation() {
        RoutingController.get().cancel()
    }

    override fun resumeNavigation() {
        RoutingController.get().start()
    }

    override fun changeMapViewToFollowMode() = followMyPosition()

    override fun goBack() {
        Logger.d(TAG, "Not implemented: go back")
    }

    override fun processShowSatelliteAction(show: Boolean) {
        // Like the map layers, the imagery needs a tile server, which is set in the settings of the phone.
        if (Framework.nativeGetBackgroundTilesUrl().isEmpty()) {
            Logger.w(TAG, "No satellite imagery source is configured")
            return
        }
        Mode.SATELLITE.setEnabled(context, show)
    }

    override fun processShowTrafficAction(show: Boolean) {
        Logger.d(TAG, "Not implemented: process show traffic action show=$show")
    }

    // The guidance returns to the preview of its route.
    override fun showRouteOverview() {
        RoutingController.get().resetToPlanningStateIfNavigating()
    }

    override fun showAlternativeRoutes() {
        Logger.d(TAG, "Not implemented: show alternative routes")
    }

    // There is no list of maneuvers, the route preview shows the whole route.
    override fun showDirectionsList() = showRouteOverview()

    override fun showMyLocation() = followMyPosition()

    override fun showMap() {
        Logger.d(TAG, "Not implemented: show map")
    }

    // Location starts only with the permission, which the apps declare.
    @SuppressLint("MissingPermission")
    private fun followMyPosition() {
        if (!Map.isEngineCreated()) {
            return
        }
        // A pending position is followed once it is found.
        val mode = LocationState.getMode()
        if (mode == LocationState.NOT_FOLLOW || mode == LocationState.NOT_FOLLOW_NO_POSITION) {
            LocationState.nativeSwitchToNextMode()
        }
        if (!locationHelper.isActive && LocationUtils.checkFineLocationPermission(context)) {
            locationHelper.start()
        }
    }

    companion object {
        private val TAG: String = DefaultControlActionHandler::class.java.simpleName
    }
}
