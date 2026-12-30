package app.organicmaps.intent.geo.handlers

import android.content.Context
import app.organicmaps.sdk.location.LocationHelper
import app.organicmaps.sdk.routing.RoutingController
import org.junit.After
import org.junit.Before
import org.junit.Test
import org.mockito.MockedStatic
import org.mockito.Mockito.mock
import org.mockito.Mockito.mockStatic
import org.mockito.Mockito.times
import org.mockito.Mockito.verify

// The map controls are covered by the car tests.
class DefaultControlActionHandlerTest {
    private val routing = mock(RoutingController::class.java)
    private val handler = DefaultControlActionHandler(mock(Context::class.java), mock(LocationHelper::class.java))
    private lateinit var controller: MockedStatic<RoutingController>

    @Before
    fun setUp() {
        controller = mockStatic(RoutingController::class.java)
        controller.`when`<RoutingController> { RoutingController.get() }.thenReturn(routing)
    }

    @After
    fun tearDown() {
        controller.close()
    }

    @Test
    fun routeIsControlledLikeWithItsButtons() {
        handler.exitNavigation()
        verify(routing).cancel()

        handler.resumeNavigation()
        verify(routing).start()

        handler.showRouteOverview()
        handler.showDirectionsList()
        verify(routing, times(2)).resetToPlanningStateIfNavigating()
    }
}
