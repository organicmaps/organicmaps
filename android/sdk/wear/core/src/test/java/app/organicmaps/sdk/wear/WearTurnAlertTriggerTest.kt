package app.organicmaps.sdk.wear

import app.organicmaps.wear.protocol.WearNavigationDetails
import app.organicmaps.wear.protocol.WearTurn
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class WearTurnAlertTriggerTest {
    private val trigger = WearTurnAlertTrigger()

    private fun details(turn: WearTurn) = WearNavigationDetails(nextStreet = "Rue Victor Hugo", turn = turn)

    @Test
    fun fastPedestrianIsAlertedOnceWhenTheTurnAppears() {
        val approach =
            listOf(
                details(WearTurn.STRAIGHT) to 30.0,
                details(WearTurn.STRAIGHT) to 24.0,
                details(WearTurn.STRAIGHT) to 21.0,
                details(WearTurn.LEFT) to 19.0,
                details(WearTurn.LEFT) to 10.0,
            )

        val alerts = approach.map { (details, meters) -> trigger.shouldAlert(details, meters, 3.0, true) }

        assertEquals(listOf(false, false, false, true, false), alerts)
    }

    @Test
    fun vehicleGoingStraightIsAlerted() {
        assertTrue(trigger.shouldAlert(details(WearTurn.STRAIGHT), 60.0, 10.0, false))
    }
}
