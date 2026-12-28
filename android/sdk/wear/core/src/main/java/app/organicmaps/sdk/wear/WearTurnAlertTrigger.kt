package app.organicmaps.sdk.wear

import app.organicmaps.wear.protocol.WearNavigationDetails
import app.organicmaps.wear.protocol.WearTurn

class WearTurnAlertTrigger {
    private var turnKey: Any? = null
    private var lastMeters = 0.0
    private var alerted = false

    fun shouldAlert(details: WearNavigationDetails, meters: Double, speedMps: Double, pedestrian: Boolean): Boolean {
        val key = Triple(details.turn, details.roundaboutExit, details.nextStreet)
        if (key != turnKey || meters >= lastMeters + NEW_TURN_JUMP_METERS) alerted = false
        turnKey = key
        lastMeters = meters

        val turnKnown = details.turn != null && !(pedestrian && details.turn == WearTurn.STRAIGHT)
        if (!turnKnown || alerted || meters < 0.0) return false
        val range = if (pedestrian) PEDESTRIAN_METERS else VEHICLE_METERS
        if (meters > (speedMps * START_BEFORE_SECONDS).coerceIn(range)) return false

        alerted = true
        return true
    }

    private companion object {
        const val START_BEFORE_SECONDS = 8.0
        const val NEW_TURN_JUMP_METERS = 20.0
        val VEHICLE_METERS = 35.0..150.0
        val PEDESTRIAN_METERS = 15.0..25.0
    }
}
