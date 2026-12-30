package app.organicmaps.intent.geo.handlers

import app.organicmaps.sdk.Router
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.routing.RoutingOptions
import app.organicmaps.sdk.settings.RoadType
import org.junit.After
import org.junit.Before
import org.junit.Test
import org.mockito.MockedStatic
import org.mockito.Mockito.mock
import org.mockito.Mockito.mockStatic
import org.mockito.Mockito.never
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when` as whenever

class DefaultAvoidActionHandlerTest {
    private val routing = mock(RoutingController::class.java)
    private val handler = DefaultAvoidActionHandler()
    private lateinit var controller: MockedStatic<RoutingController>
    private lateinit var options: MockedStatic<RoutingOptions>

    @Before
    fun setUp() {
        controller = mockStatic(RoutingController::class.java)
        controller.`when`<RoutingController> { RoutingController.get() }.thenReturn(routing)
        options = mockStatic(RoutingOptions::class.java)
        whenever(routing.lastRouterType).thenReturn(Router.Vehicle)
    }

    @After
    fun tearDown() {
        options.close()
        controller.close()
    }

    @Test
    fun avoidedRoadTypeRebuildsThePlannedDrive() {
        handler.processTollsAction(allow = false)

        options.verify { RoutingOptions.addOption(Router.Vehicle, RoadType.Toll) }
        verify(routing).onRoutingOptionsChanged()
        verify(routing, never()).rebuildLastRoute()
    }

    @Test
    fun allowedRoadTypeIsNoLongerAvoided() {
        options.`when`<Boolean> { RoutingOptions.hasOption(Router.Vehicle, RoadType.Ferry) }.thenReturn(true)

        handler.processFerriesAction(allow = true)

        options.verify { RoutingOptions.removeOption(Router.Vehicle, RoadType.Ferry) }
        verify(routing).onRoutingOptionsChanged()
    }

    @Test
    fun unchangedOptionKeepsTheRoute() {
        options.`when`<Boolean> { RoutingOptions.hasOption(Router.Vehicle, RoadType.Motorway) }.thenReturn(true)

        handler.processHighwaysAction(allow = false)

        options.verify({ RoutingOptions.addOption(Router.Vehicle, RoadType.Motorway) }, never())
        verify(routing, never()).onRoutingOptionsChanged()
    }

    @Test
    fun otherProfilesKeepTheirOptionsAndRoutes() {
        for (router in listOf(Router.Bicycle, Router.Pedestrian, Router.Transit, Router.Ruler)) {
            whenever(routing.lastRouterType).thenReturn(router)

            handler.processFerriesAction(allow = false)

            options.verify({ RoutingOptions.addOption(router, RoadType.Ferry) }, never())
        }
        verify(routing, never()).onRoutingOptionsChanged()
        verify(routing, never()).rebuildLastRoute()
    }
}
