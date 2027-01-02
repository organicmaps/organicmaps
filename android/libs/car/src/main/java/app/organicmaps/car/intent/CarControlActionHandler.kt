package app.organicmaps.car.intent

import app.organicmaps.car.screens.NavigationScreen
import app.organicmaps.car.screens.PlaceScreen
import app.organicmaps.intent.geo.handlers.ControlActionHandler
import app.organicmaps.intent.geo.handlers.DefaultControlActionHandler
import app.organicmaps.sdk.routing.RoutingController

/** Controls the car screens. The route and the map are controlled like on the phone. */
internal class CarControlActionHandler(private val context: CarIntentContext) :
    ControlActionHandler by DefaultControlActionHandler(context.carContext, context.organicMaps.locationHelper) {
    override fun exitNavigation() {
        val routing = RoutingController.get()
        if (routing.isNavigating || routing.isPlanning) {
            context.endRoute()
            context.finishRoutePreview()
        }
    }

    override fun goBack() {
        // Back would only hide the guidance, there is no screen to return to during navigation.
        if (context.isCarDisplayUsed && context.screenManager.top !is NavigationScreen) {
            // Screens like the route preview handle Back themselves.
            context.carContext.onBackPressedDispatcher.onBackPressed()
        }
    }

    override fun showRouteOverview() {
        val routing = RoutingController.get()
        if (!routing.isVehicleNavigation || !routing.resetToPlanningStateIfNavigating()) {
            return
        }
        // The session leaves a track preview to the phone. The route preview continues the navigation by itself.
        if (context.isCarDisplayUsed && !routing.isFollowingTrack) {
            context.showRoutePlan(autoStart = true, resumesNavigation = true)
        }
    }

    // There is no list of maneuvers, the route preview shows the whole route.
    override fun showDirectionsList() = showRouteOverview()

    override fun showMap() {
        if (!context.isCarDisplayUsed) {
            return
        }
        val screens = context.screenManager
        if (context.findScreen<NavigationScreen>() != null) {
            screens.popTo(NavigationScreen.MARKER)
            return
        }
        val routing = RoutingController.get()
        val preview = context.findScreen<PlaceScreen>()
        if (routing.isPlanning && preview != null) {
            if (preview.resumesNavigation()) {
                // The map of an interrupted trip is its guidance. A route still being built starts by itself.
                screens.popTo(PlaceScreen.MARKER)
                routing.start()
                return
            }
            // Like Back, closing the route preview cancels its route.
            routing.cancel()
        }
        screens.popToRoot()
    }
}
