package app.organicmaps.car

import android.Manifest.permission.ACCESS_FINE_LOCATION
import android.app.Application
import android.content.Intent
import androidx.car.app.CarContext
import androidx.car.app.HandshakeInfo
import androidx.car.app.Screen
import androidx.car.app.ScreenManager
import androidx.car.app.SessionInfo
import androidx.car.app.model.MessageTemplate
import androidx.car.app.model.Template
import androidx.car.app.testing.SessionController
import androidx.car.app.testing.TestCarContext
import androidx.car.app.testing.TestScreenManager
import androidx.car.app.versioning.CarAppApiLevels
import androidx.lifecycle.Lifecycle
import app.organicmaps.car.screens.NavigationScreen
import app.organicmaps.car.screens.NavigationStartFailureTest
import app.organicmaps.car.screens.permissions.RequestPermissionsScreenBuilder
import app.organicmaps.car.util.ThemeUtils
import app.organicmaps.car.util.UserActionRequired
import app.organicmaps.sdk.MapsReadiness
import app.organicmaps.sdk.OrganicMaps
import app.organicmaps.sdk.car.CarSensorsManager
import app.organicmaps.sdk.car.renderer.Renderer
import app.organicmaps.sdk.car.renderer.RendererFactory
import app.organicmaps.sdk.display.DisplayManager
import app.organicmaps.sdk.location.LocationHelper
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.util.log.Logger
import org.junit.After
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.ArgumentMatchers.any
import org.mockito.MockedConstruction
import org.mockito.Mockito.mock
import org.mockito.Mockito.mockConstruction
import org.mockito.Mockito.mockStatic
import org.mockito.Mockito.never
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when`
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(
    sdk = [34],
    application = Application::class,
    shadows = [
        NavigationStartFailureTest.ShadowOrganicMaps::class,
        NavigationStartFailureTest.ShadowFramework::class,
        NavigationStartFailureTest.ShadowStringUtils::class,
        NavigationStartFailureTest.ShadowLocationState::class,
        NavigationStartFailureTest.ShadowMapManager::class,
    ],
)
class AndroidAutoSessionTest {
    private val routing: RoutingController = mock(RoutingController::class.java)
    private val mocks = mutableListOf<AutoCloseable>()
    private lateinit var sensors: MockedConstruction<CarSensorsManager>
    private var permissionRequest: Screen? = null
    private var onPermissionGranted: Runnable? = null

    @Before
    fun mockCarServices() {
        val controller = mockStatic(RoutingController::class.java)
        controller.`when`<RoutingController> { RoutingController.get() }.thenReturn(routing)
        val renderer = mock(Renderer::class.java)
        `when`(renderer.isRenderingActive).thenReturn(true)
        val renderers = mockStatic(RendererFactory::class.java)
        renderers
            .`when`<Renderer> { RendererFactory.create(any(), any(), any(), any()) }
            .thenReturn(renderer)
        val requests = mockStatic(RequestPermissionsScreenBuilder::class.java)
        requests
            .`when`<Screen> { RequestPermissionsScreenBuilder.build(any(), any(), any()) }
            .thenAnswer { call ->
                onPermissionGranted = call.getArgument(2)
                PermissionRequest(call.getArgument(0)).also { permissionRequest = it }
            }
        sensors = mockConstruction(CarSensorsManager::class.java)
        mocks +=
            listOf(
                controller,
                renderers,
                requests,
                sensors,
                mockStatic(Logger::class.java),
                mockStatic(ThemeUtils::class.java),
            )
    }

    @After
    fun closeMocks() {
        mocks.forEach { it.close() }
    }

    @Test
    fun grantedLocationPermissionStartsSensorsAndShowsTheWaitingNavigation() {
        `when`(routing.isNavigating).thenReturn(true)
        `when`(routing.isVehicleNavigation).thenReturn(true)
        val readiness = mock(MapsReadiness::class.java)
        `when`(readiness.isReady).thenReturn(true)
        `when`(readiness.runWhenReady(any())).thenAnswer { call -> call.getArgument<Runnable>(0).run() }
        val sdk = mock(OrganicMaps::class.java)
        `when`(sdk.locationHelper).thenReturn(mock(LocationHelper::class.java))
        `when`(sdk.mapsReadiness).thenReturn(readiness)
        val display = mock(DisplayManager::class.java)
        `when`(display.isCarDisplayUsed).thenReturn(true)

        val context = TestCarContext.createCarContext(RuntimeEnvironment.getApplication())
        context.updateHandshakeInfo(HandshakeInfo("test", CarAppApiLevels.getLatest()))
        val session = AndroidAutoSession(sdk, display, SessionInfo.DEFAULT_SESSION_INFO, true)
        val manager = mock(TestScreenManager::class.java)
        context.overrideCarService(ScreenManager::class.java, manager)
        val lifecycle = SessionController(session, context, Intent(Intent.ACTION_MAIN))
        lifecycle.moveToState(Lifecycle.State.CREATED)
        // The navigation waits while the location permission request is in the stack.
        `when`(manager.screenStack).thenReturn(listOf(permissionRequest, mock(Screen::class.java)))
        lifecycle.moveToState(Lifecycle.State.STARTED)
        verify(manager, never()).push(any(NavigationScreen::class.java))

        // The request leaves the stack before it reports the grant.
        `when`(manager.screenStack).thenReturn(listOf(mock(Screen::class.java)))
        shadowOf(RuntimeEnvironment.getApplication()).grantPermissions(ACCESS_FINE_LOCATION)
        checkNotNull(onPermissionGranted).run()
        verify(sensors.constructed()[0]).onStart()
        verify(manager).push(any(NavigationScreen::class.java))

        lifecycle.moveToState(Lifecycle.State.DESTROYED)
    }

    private class PermissionRequest(context: CarContext) :
        Screen(context),
        UserActionRequired {
        override fun onGetTemplate(): Template = MessageTemplate.Builder("Request").build()
    }
}
