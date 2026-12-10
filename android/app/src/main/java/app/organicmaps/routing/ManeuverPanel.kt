package app.organicmaps.routing

import app.organicmaps.sdk.routing.RoutingInfo

/** The top part of the navigation screen that shows the upcoming maneuver. */
interface ManeuverPanel {
    fun updateVehicle(info: RoutingInfo)

    fun updatePedestrian(info: RoutingInfo)
}
