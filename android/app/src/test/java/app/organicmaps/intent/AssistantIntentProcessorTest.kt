package app.organicmaps.intent

import android.app.Application
import android.content.Intent
import android.location.Location
import android.net.Uri
import android.os.Looper
import app.organicmaps.MwmActivity
import app.organicmaps.MwmApplication
import app.organicmaps.sdk.Framework
import app.organicmaps.sdk.Map
import app.organicmaps.sdk.Router
import app.organicmaps.sdk.api.ApiController
import app.organicmaps.sdk.api.ParsedGeoUrl
import app.organicmaps.sdk.bookmarks.data.MapObject
import app.organicmaps.sdk.location.LocationHelper
import app.organicmaps.sdk.location.LocationListener
import app.organicmaps.sdk.location.LocationState
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.routing.RoutingOptions
import app.organicmaps.sdk.search.SearchEngine
import app.organicmaps.sdk.settings.RoadType
import app.organicmaps.sdk.sound.TtsPlayer
import app.organicmaps.sdk.util.log.Logger
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.ArgumentCaptor
import org.mockito.ArgumentMatchers.any
import org.mockito.ArgumentMatchers.anyBoolean
import org.mockito.ArgumentMatchers.anyString
import org.mockito.MockedStatic
import org.mockito.Mockito.inOrder
import org.mockito.Mockito.mock
import org.mockito.Mockito.mockStatic
import org.mockito.Mockito.never
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when` as whenever
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.Implementation
import org.robolectric.annotation.Implements

@RunWith(RobolectricTestRunner::class)
@Config(
    sdk = [34],
    application = Application::class,
    shadows = [
        AssistantIntentProcessorTest.NativeApi::class,
        AssistantIntentProcessorTest.NativeFramework::class,
        AssistantIntentProcessorTest.NativeLocation::class,
        AssistantIntentProcessorTest.NativeMap::class,
        AssistantIntentProcessorTest.NativeSearch::class,
    ],
)
class AssistantIntentProcessorTest {
    private val activity = mock(MwmActivity::class.java)
    private val locationHelper = mock(LocationHelper::class.java)
    private val routing = mock(RoutingController::class.java)
    private val statics = mutableListOf<MockedStatic<*>>()
    private lateinit var options: MockedStatic<RoutingOptions>
    private lateinit var tts: MockedStatic<TtsPlayer>

    @Before
    fun setUp() {
        val application = mock(MwmApplication::class.java)
        whenever(application.locationHelper).thenReturn(locationHelper)
        whenever(activity.applicationContext).thenReturn(application)
        val controller = mockStatic(RoutingController::class.java)
        controller.`when`<RoutingController> { RoutingController.get() }.thenReturn(routing)
        statics += controller
        options = mockStatic(RoutingOptions::class.java)
        statics += options
        tts = mockStatic(TtsPlayer::class.java)
        statics += tts
        statics += mockStatic(Logger::class.java)
        NativeFramework.viewportCenter = null
        NativeLocation.mode = LocationState.PENDING_POSITION
        NativeMap.engineCreated = true
    }

    @After
    fun tearDown() {
        statics.forEach { it.close() }
    }

    @Test
    fun geoLinksOfOtherAppsAreLeftToTheLinkProcessor() {
        assertFalse(view("geo:12.5,34.5?q=Cafe"))

        verify(activity, never()).showSearch(anyString(), any(), anyBoolean())
    }

    @Test
    fun assistantSearchListsThePlacesAroundThePoint() {
        assertTrue(view("geo:12.5,34.5?q=Cafe&entry=assistant"))

        verify(activity).showSearch("Cafe", null, false)
        assertEquals(listOf(12.5, 34.5), NativeFramework.viewportCenter)
    }

    @Test
    fun routeIsPlannedWithTheRequestedProfileAndAvoidances() {
        assertTrue(navigate("geo:12.5,34.5?mode=b&avoid=f&q=12.5,34.5(Cafe)"))

        options.verify { RoutingOptions.addOption(Router.Bicycle, RoadType.Ferry) }
        options.verify({ RoutingOptions.addOption(Router.Vehicle, RoadType.Ferry) }, never())
        // The route from the current position is planned with the last selected router.
        val order = inOrder(routing, activity)
        order.verify(routing).setRouterType(Router.Bicycle)
        val destination = ArgumentCaptor.forClass(MapObject::class.java)
        order.verify(activity).startLocationToPoint(destination.capture())
        verify(routing, never()).prepare(any(), any())
        assertEquals("Cafe", destination.value.title)
        assertEquals(12.5, destination.value.lat, 0.0)
        assertEquals(34.5, destination.value.lon, 0.0)
    }

    @Test
    fun routeStartsAtThePositionFoundAfterTheLaunch() {
        whenever(routing.isPlanning).thenReturn(true)
        assertTrue(navigate("geo:12.5,34.5"))
        val listener = ArgumentCaptor.forClass(LocationListener::class.java)
        verify(locationHelper).addListener(listener.capture())
        val position = MapObject.createMapObject(MapObject.MY_POSITION, "", "", 12.0, 34.0)
        whenever(locationHelper.myPosition).thenReturn(position)

        // The core gets the position after the location listeners.
        updateLocation(listener.value)
        verify(routing, never()).setStartPoint(any())

        // The renderer changes the mode before the task that sets the core position.
        listener.value.onLocationUpdated(Location("test"))
        NativeLocation.mode = LocationState.FOLLOW
        shadowOf(Looper.getMainLooper()).idle()
        verify(routing, never()).setStartPoint(any())

        updateLocation(listener.value)
        verify(routing).setStartPoint(position)
        verify(locationHelper).removeListener(listener.value)
    }

    @Test
    fun startChosenBeforeThePositionIsKept() {
        whenever(routing.isPlanning).thenReturn(true)
        assertTrue(navigate("geo:12.5,34.5"))
        val listener = ArgumentCaptor.forClass(LocationListener::class.java)
        verify(locationHelper).addListener(listener.capture())
        whenever(
            locationHelper.myPosition,
        ).thenReturn(MapObject.createMapObject(MapObject.MY_POSITION, "", "", 1.0, 2.0))

        whenever(routing.startPoint).thenReturn(MapObject.createMapObject(MapObject.API_POINT, "", "", 3.0, 4.0))
        NativeLocation.mode = LocationState.FOLLOW
        updateLocation(listener.value)

        verify(routing, never()).setStartPoint(any())
        verify(locationHelper).removeListener(listener.value)
    }

    @Test
    fun destinationNamedByTheAssistantIsChosenInTheSearch() {
        assertTrue(navigate("geo:0,0?q=Cafe"))

        verify(activity).showSearch("Cafe", null, false)
        verify(routing).setRouterType(Router.Vehicle)
        verify(activity, never()).startLocationToPoint(any())
        assertNull(NativeFramework.viewportCenter)
    }

    @Test
    fun destinationQueryIsSearchedNearTheCoordinates() {
        assertTrue(navigate("geo:12.5,34.5?q=Starbucks"))

        verify(activity).showSearch("Starbucks", null, false)
        assertEquals(listOf(12.5, 34.5), NativeFramework.viewportCenter)
        verify(activity, never()).startLocationToPoint(any())
    }

    @Test
    fun searchKeepsTheGuidance() {
        whenever(routing.isNavigating).thenReturn(true)

        assertTrue(navigate("geo:12.5,34.5?q=Cafe&mode=w"))

        verify(routing, never()).setRouterType(any())
        verify(activity).showSearch("Cafe", null, false)
        // Moving the map would stop following the guidance.
        assertNull(NativeFramework.viewportCenter)
    }

    @Test
    fun stopQueryIsSearchedNearTheCoordinates() {
        whenever(routing.isPlanning).thenReturn(true)

        assertTrue(navigate("geo:12.5,34.5?q=Fuel&intent=add_a_stop"))

        verify(activity).showSearch("Fuel", null, false)
        verify(routing, never()).addStop(any(MapObject::class.java))
    }

    @Test
    fun stopIsAddedToThePlannedRoute() {
        whenever(routing.isPlanning).thenReturn(true)

        assertTrue(navigate("geo:12.5,34.5?intent=add_a_stop"))

        verify(routing).addStop(any(MapObject::class.java))
        verify(activity, never()).startLocationToPoint(any())
    }

    @Test
    fun stopStartsANewRouteInsteadOfAFollowedTrack() {
        whenever(routing.isPlanning).thenReturn(true)
        whenever(routing.isFollowingTrack).thenReturn(true)

        assertTrue(navigate("geo:12.5,34.5?intent=add_a_stop"))

        verify(routing, never()).addStop(any(MapObject::class.java))
        verify(activity).startLocationToPoint(any(MapObject::class.java))
    }

    @Test
    fun actionsControlTheRouteAndTheVoice() {
        assertTrue(act("mute"))
        tts.verify { TtsPlayer.setEnabled(false) }

        assertTrue(act("exit_navigation"))
        verify(routing).cancel()

        assertTrue(act("resume_navigation"))
        verify(routing).start()

        assertTrue(act("route_overview"))
        verify(routing).resetToPlanningStateIfNavigating()
    }

    private fun navigate(uri: String) = process(Intent("android.intent.action.NAVIGATE", Uri.parse(uri)))

    private fun view(uri: String) = process(Intent(Intent.ACTION_VIEW, Uri.parse(uri)))

    private fun act(action: String) = view("geo.action:?act=$action")

    private fun process(intent: Intent) = AssistantIntentProcessor().process(intent, activity)

    private fun updateLocation(listener: LocationListener) {
        listener.onLocationUpdated(Location("test"))
        shadowOf(Looper.getMainLooper()).idle()
    }

    @Implements(LocationState::class)
    @Suppress("UtilityClassWithPublicConstructor")
    class NativeLocation {
        companion object {
            var mode = LocationState.PENDING_POSITION

            @Implementation
            @JvmStatic
            fun nativeGetMode() = mode
        }
    }

    @Implements(Map::class)
    @Suppress("UtilityClassWithPublicConstructor")
    class NativeMap {
        companion object {
            var engineCreated = false

            @Implementation
            @JvmStatic
            fun nativeIsEngineCreated() = engineCreated
        }
    }

    // Robolectric shadows require an instantiable class, not an object.
    @Implements(ApiController::class)
    @Suppress("UtilityClassWithPublicConstructor")
    class NativeApi {
        companion object {
            // Like the core, takes q=lat,lon(label) for the position and "geo:0,0" for an unknown position.
            @Implementation
            @JvmStatic
            fun nativeParseGeoUrl(url: String): ParsedGeoUrl? {
                val q = url.substringAfter("q=", "").substringBefore('&')
                Regex("""([-\d.]+),([-\d.]+)\((.*)\)""").matchEntire(q)?.destructured?.let { (lat, lon, label) ->
                    return ParsedGeoUrl(lat.toDouble(), lon.toDouble(), "", label)
                }
                val latLon = url.substringAfter(':').substringBefore('?').split(',').mapNotNull { it.toDoubleOrNull() }
                val position = latLon.takeIf { it.size == 2 && it.any { coordinate -> coordinate != 0.0 } }
                val query = Uri.decode(q.replace('+', ' '))
                if (position == null && query.isEmpty()) return null
                return ParsedGeoUrl(position?.get(0) ?: Double.NaN, position?.get(1) ?: Double.NaN, query, "")
            }
        }
    }

    @Implements(Framework::class)
    @Suppress("UtilityClassWithPublicConstructor", "UnusedParameter")
    class NativeFramework {
        companion object {
            var viewportCenter: List<Double>? = null

            @Implementation
            @JvmStatic
            fun nativeStopLocationFollow() = Unit

            @Implementation
            @JvmStatic
            fun nativeSetViewportCenter(lat: Double, lon: Double, zoom: Int) {
                viewportCenter = listOf(lat, lon)
            }

            @Implementation
            @JvmStatic
            fun nativeSetSearchViewport(lat: Double, lon: Double, zoom: Int) = Unit
        }
    }

    @Implements(SearchEngine::class)
    @Suppress("UtilityClassWithPublicConstructor")
    class NativeSearch {
        companion object {
            @Implementation
            @JvmStatic
            fun nativeCancelInteractiveSearch() = Unit
        }
    }
}
