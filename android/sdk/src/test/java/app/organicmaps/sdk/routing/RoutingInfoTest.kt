package app.organicmaps.sdk.routing

import app.organicmaps.sdk.util.Distance
import org.junit.Assert.assertEquals
import org.junit.Test

class RoutingInfoTest {
    @Test
    fun nextNextTurnIsAnnouncedForEveryManeuverButStraightAndInsideRoundabout() {
        val notAnnounced = setOf(
            CarDirection.NoTurn,
            CarDirection.GoStraight,
            CarDirection.LeaveRoundAbout,
            CarDirection.StayOnRoundAbout,
        )
        for (direction in CarDirection.entries) {
            assertEquals(direction.name, direction !in notAnnounced, routingInfo(direction).hasNextNextTurn())
        }
    }

    private fun routingInfo(nextCarDirection: CarDirection): RoutingInfo {
        val constructor = RoutingInfo::class.java.declaredConstructors.single()
        constructor.isAccessible = true
        return constructor.newInstance(
            Distance.EMPTY, Distance.EMPTY, "", "", null, "", null, 0.0,
            CarDirection.TurnLeft, nextCarDirection, PedestrianDirection.NoTurn, 0, 0,
            null, false, false, 0.0, false, false,
        ) as RoutingInfo
    }
}
