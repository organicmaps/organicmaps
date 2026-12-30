package app.organicmaps.intent.geo.handlers

import app.organicmaps.sdk.Router
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.routing.RoutingOptions
import app.organicmaps.sdk.settings.RoadType

/** Changes the driving options like the routing settings do, on the phone and in the car. */
class DefaultAvoidActionHandler : AvoidActionHandler {
    override fun processFerriesAction(allow: Boolean) = setAvoided(RoadType.Ferry, !allow)

    override fun processHighwaysAction(allow: Boolean) = setAvoided(RoadType.Motorway, !allow)

    override fun processTollsAction(allow: Boolean) = setAvoided(RoadType.Toll, !allow)

    private fun setAvoided(roadType: RoadType, avoid: Boolean) {
        if (RoutingOptions.hasOption(Router.Vehicle, roadType) == avoid) {
            return
        }
        if (avoid) {
            RoutingOptions.addOption(Router.Vehicle, roadType)
        } else {
            RoutingOptions.removeOption(Router.Vehicle, roadType)
        }

        // Only driving routes use these options. A planned route is rebuilt, the navigation keeps its route.
        val routing = RoutingController.get()
        if (routing.lastRouterType == Router.Vehicle) {
            routing.onRoutingOptionsChanged()
        }
    }
}
