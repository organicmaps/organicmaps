package app.organicmaps.car.intent

import android.content.Intent
import android.net.Uri
import androidx.car.app.AppManager
import androidx.car.app.CarContext
import androidx.car.app.CarToast
import androidx.car.app.Screen
import androidx.car.app.ScreenManager
import androidx.car.app.constraints.ConstraintManager
import androidx.car.app.model.MessageTemplate
import androidx.car.app.model.Template
import androidx.car.app.testing.TestCarContext
import androidx.lifecycle.Lifecycle
import app.organicmaps.car.R
import app.organicmaps.car.screens.NavigationScreen
import app.organicmaps.car.screens.PlaceScreen
import app.organicmaps.car.screens.search.SearchScreen
import app.organicmaps.car.util.IntentUtils
import app.organicmaps.car.util.ThemeUtils
import app.organicmaps.sdk.Framework
import app.organicmaps.sdk.Map
import app.organicmaps.sdk.OrganicMaps
import app.organicmaps.sdk.Router
import app.organicmaps.sdk.api.ApiController
import app.organicmaps.sdk.api.ParsedGeoUrl
import app.organicmaps.sdk.bookmarks.data.MapObject
import app.organicmaps.sdk.car.renderer.Renderer
import app.organicmaps.sdk.display.DisplayManager
import app.organicmaps.sdk.display.DisplayType
import app.organicmaps.sdk.location.LocationHelper
import app.organicmaps.sdk.location.LocationState
import app.organicmaps.sdk.routing.RoutingController
import app.organicmaps.sdk.routing.RoutingInfo
import app.organicmaps.sdk.routing.RoutingOptions
import app.organicmaps.sdk.search.Popularity
import app.organicmaps.sdk.search.SearchEngine
import app.organicmaps.sdk.search.SearchRecents
import app.organicmaps.sdk.search.SearchResult
import app.organicmaps.sdk.settings.RoadType
import app.organicmaps.sdk.sound.TtsPlayer
import app.organicmaps.sdk.util.Distance
import app.organicmaps.sdk.util.log.Logger
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.ArgumentCaptor
import org.mockito.ArgumentMatchers
import org.mockito.MockedStatic
import org.mockito.Mockito.clearInvocations
import org.mockito.Mockito.doAnswer
import org.mockito.Mockito.mock
import org.mockito.Mockito.mockStatic
import org.mockito.Mockito.never
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when` as whenever
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.robolectric.annotation.Implementation
import org.robolectric.annotation.Implements

// Runs geo intents through the car screen stack. Routing, the voice, settings and JNI are mocked.
@RunWith(RobolectricTestRunner::class)
@Config(
    shadows = [
        CarGeoIntentsTest.Sdk::class,
        CarGeoIntentsTest.NativeFramework::class,
        CarGeoIntentsTest.NativeApi::class,
        CarGeoIntentsTest.NativeSearch::class,
        CarGeoIntentsTest.NativeMap::class,
        CarGeoIntentsTest.NativeLocation::class,
    ],
)
class CarGeoIntentsTest {
    private val routing = mock(RoutingController::class.java)
    private val display = mock(DisplayManager::class.java)
    private val sdk = mock(OrganicMaps::class.java)
    private val appManager = mock(AppManager::class.java)
    private val myPosition = MapObject.createMapObject(MapObject.MY_POSITION, "", "", 1.0, 2.0)
    private val destination = MapObject.createMapObject(MapObject.POI, "Destination", "", 3.0, 4.0)
    private val statics = mutableListOf<MockedStatic<*>>()
    private lateinit var tts: MockedStatic<TtsPlayer>
    private lateinit var options: MockedStatic<RoutingOptions>
    private lateinit var context: TestCarContext
    private lateinit var screens: ScreenManager
    private lateinit var root: Screen
    private var navigating = false
    private var planning = false

    @Before
    fun setUp() {
        val controller = mockStatic(RoutingController::class.java)
        controller.`when`<RoutingController> { RoutingController.get() }.thenReturn(routing)
        statics += controller
        statics += mockStatic(Logger::class.java)
        statics += mockStatic(ThemeUtils::class.java)
        statics += mockStatic(SearchRecents::class.java)
        options = mockStatic(RoutingOptions::class.java)
        statics += options
        tts = mockStatic(TtsPlayer::class.java)
        tts.`when`<TtsPlayer.State> { TtsPlayer.getState() }.thenReturn(TtsPlayer.State.READY_ON)
        statics += tts

        whenever(routing.isNavigating).thenAnswer { navigating }
        whenever(routing.isVehicleNavigation).thenAnswer { navigating }
        whenever(routing.isPlanning).thenAnswer { planning }
        whenever(routing.lastRouterType).thenReturn(Router.Vehicle)
        whenever(routing.endPoint).thenReturn(destination)
        whenever(routing.isStopPointAllowed).thenReturn(true)
        whenever(routing.cancel()).thenAnswer { endRoute() }
        whenever(routing.cancel(ArgumentMatchers.anyBoolean())).thenAnswer { endRoute() }
        whenever(routing.resetToPlanningStateIfNavigating()).thenAnswer { navigating.also { if (it) plan() } }
        doAnswer { plan() }.`when`(routing).prepare(ArgumentMatchers.any(), ArgumentMatchers.any())
        doAnswer { plan() }.`when`(routing).addStop(anyValue())

        val location = mock(LocationHelper::class.java)
        whenever(location.myPosition).thenReturn(myPosition)
        whenever(sdk.locationHelper).thenReturn(location)
        whenever(display.isCarDisplayUsed).thenReturn(true)

        context = TestCarContext.createCarContext(RuntimeEnvironment.getApplication())
        // The fake host requests a template on every change; building one needs the map engine.
        context.overrideCarService(AppManager::class.java, appManager)
        val constraints = mock(ConstraintManager::class.java)
        whenever(constraints.getContentLimit(ArgumentMatchers.anyInt())).thenReturn(6)
        context.overrideCarService(ConstraintManager::class.java, constraints)
        context.lifecycleOwner.registry.currentState = Lifecycle.State.RESUMED
        screens = context.getCarService(ScreenManager::class.java)
        root = screen()
        screens.push(root)
        NativeSearch.queries.clear()
        NativeMap.engineCreated = true
        NativeLocation.mode = LocationState.FOLLOW
        NativeLocation.switches = 0
        NativeFramework.backgroundTilesUrl = ""
        NativeFramework.backgroundTilesEnabled = null
    }

    @After
    fun tearDown() {
        statics.forEach { it.close() }
    }

    @Test
    fun coordinatesPreviewARouteThatStartsByItself() {
        assertTrue(navigate("geo:12.5,34.5?avoid=tf"))

        assertTrue((screens.top as PlaceScreen).isAutoStart)
        val planned = plannedDestination()
        assertEquals("12.5, 34.5", planned.title)
        assertEquals(12.5, planned.lat, 0.0)
        assertEquals(34.5, planned.lon, 0.0)
        options.verify { RoutingOptions.addOption(Router.Vehicle, RoadType.Toll) }
        options.verify { RoutingOptions.addOption(Router.Vehicle, RoadType.Ferry) }
    }

    @Test
    fun positionInTheQueryIsPreviewedUnderItsName() {
        assertTrue(navigate("geo:0,0?q=12.5,34.5(Home)"))

        assertTrue(NativeSearch.queries.isEmpty())
        val planned = plannedDestination()
        assertEquals("Home", planned.title)
        assertEquals(12.5, planned.lat, 0.0)
        assertEquals(34.5, planned.lon, 0.0)
    }

    @Test
    fun directionsDoNotStartTheNavigation() {
        assertTrue(navigate("geo:12.5,34.5?intent=directions"))

        assertFalse((screens.top as PlaceScreen).isAutoStart)
    }

    @Test
    fun queriedDestinationIsChosenFromTheSearchResults() {
        assertTrue(navigate("geo:0,0?q=Cafe&intent=directions"))
        assertEquals(listOf("Cafe"), NativeSearch.queries)
        showResults("Cafe Nero")

        assertTrue(act("select_search_result&id=0"))

        assertFalse((screens.top as PlaceScreen).isAutoStart)
        assertEquals("Cafe Nero", plannedDestination().title)
    }

    @Test
    fun newDestinationEndsTheGuidanceLikeItsStopButton() {
        val navigation = startCarNavigation()

        assertTrue(navigate("geo:12.5,34.5"))

        // Unlike a cancelled route, the Stop action doesn't report the trip as finished.
        verify(routing).cancel(true)
        assertFalse(screens.screenStack.contains(navigation))
        assertTrue((screens.top as PlaceScreen).isAutoStart)
    }

    @Test
    fun stopIsAddedToTheGuidedRoute() {
        startCarNavigation()

        assertTrue(navigate("geo:12.5,34.5?intent=add_a_stop"))

        assertEquals(12.5, addedStop().lat, 0.0)
        // The rebuilt route is previewed and continues by itself, its plan isn't replaced.
        assertTrue((screens.top as PlaceScreen).isAutoStart)
        assertTrue((screens.top as PlaceScreen).resumesNavigation())
        verify(routing, never()).prepare(ArgumentMatchers.any(), ArgumentMatchers.any())
    }

    @Test
    fun stopOverTheLimitIsReported() {
        startCarNavigation()
        whenever(routing.isStopPointAllowed).thenReturn(false)

        assertTrue(navigate("geo:12.5,34.5?intent=add_a_stop"))

        verify(routing, never()).addStop(anyValue())
        val text = ArgumentCaptor.forClass(CharSequence::class.java)
        verify(appManager).showToast(capture(text), ArgumentMatchers.eq(CarToast.LENGTH_LONG))
        assertEquals(context.getString(R.string.routing_max_stops_reached), text.value.toString())
    }

    @Test
    fun placeChosenDuringNavigationBecomesTheNextStop() {
        val navigation = startCarNavigation()

        assertTrue(view("geo:0,0?q=Fuel"))
        assertTrue(screens.screenStack.contains(navigation))
        showResults("Fuel station")
        assertTrue(act("select_search_result&id=0"))

        assertEquals("Fuel station", addedStop().title)
        assertTrue(screens.top is PlaceScreen)
    }

    @Test
    fun searchResultsAreClosedOnRequest() {
        assertTrue(view("geo:0,0?q=Cafe"))
        assertTrue(screens.top is SearchScreen)

        assertTrue(act("clear_search_results"))

        assertSame(root, screens.top)
    }

    @Test
    fun phoneHandsTheDisplayOverBeforeARouteIsShown() {
        whenever(display.isCarDisplayUsed).thenReturn(false)

        assertFalse(navigate("geo:12.5,34.5"))

        verify(display).changeDisplay(DisplayType.Car)
        assertSame(root, screens.top)
        // The voice guidance doesn't need the display.
        assertTrue(act("mute"))
        tts.verify { TtsPlayer.setEnabled(false) }
    }

    @Test
    fun unmuteWithoutAVoiceTellsWhy() {
        tts.`when`<TtsPlayer.State> { TtsPlayer.getState() }.thenReturn(TtsPlayer.State.NEEDS_LANGUAGE)

        assertTrue(act("unmute"))

        tts.verify({ TtsPlayer.setEnabled(true) }, never())
        verify(appManager).showToast(anyValue(), ArgumentMatchers.eq(CarToast.LENGTH_LONG))
    }

    @Test
    fun exitNavigationClosesTheRoutePreview() {
        assertTrue(navigate("geo:12.5,34.5?intent=directions"))

        assertTrue(act("exit_navigation"))

        assertFalse(planning)
        assertSame(root, screens.top)
    }

    @Test
    fun exitNavigationStopsTheGuidance() {
        startCarNavigation()

        assertTrue(act("exit_navigation"))

        verify(routing).cancel(true)
        assertFalse(navigating)
    }

    @Test
    fun resumeStartsThePlannedRoute() {
        assertTrue(act("resume_navigation"))

        verify(routing).start()
    }

    @Test
    fun goBackKeepsTheGuidance() {
        val navigation = startCarNavigation()
        assertTrue(act("go_back"))
        assertSame(navigation, screens.top)

        screens.push(screen())
        assertTrue(act("go_back"))
        assertSame(navigation, screens.top)
    }

    @Test
    fun showMapReturnsToTheGuidance() {
        val navigation = startCarNavigation()
        assertTrue(view("geo:0,0?q=Fuel"))

        assertTrue(act("show_map"))

        assertSame(navigation, screens.top)
    }

    @Test
    fun showMapAfterTheOverviewContinuesTheTrip() {
        startCarNavigation()
        assertTrue(act("route_overview"))
        val overview = screens.top as PlaceScreen
        assertTrue(overview.resumesNavigation())
        screens.push(screen())

        assertTrue(act("show_map"))

        verify(routing).start()
        verify(routing, never()).cancel()
        assertSame(overview, screens.top)
    }

    @Test
    fun showMapCancelsANewRoutePreview() {
        assertTrue(navigate("geo:12.5,34.5"))
        assertFalse((screens.top as PlaceScreen).resumesNavigation())
        clearInvocations(routing)

        assertTrue(act("show_map"))

        verify(routing).cancel()
        verify(routing, never()).start()
        assertSame(root, screens.top)
    }

    @Test
    fun routeOverviewPreviewsTheRemainingRoute() {
        val navigation = startCarNavigation()

        assertTrue(act("route_overview"))

        verify(routing).resetToPlanningStateIfNavigating()
        assertFalse(screens.screenStack.contains(navigation))
        assertTrue((screens.top as PlaceScreen).isAutoStart)
    }

    @Test
    fun followModeRecentersTheMap() {
        assertTrue(act("follow_mode"))
        assertEquals(0, NativeLocation.switches)

        NativeLocation.mode = LocationState.NOT_FOLLOW
        assertTrue(act("my_location"))
        assertEquals(1, NativeLocation.switches)

        // Android Auto asks for the position like for a destination, it isn't searched for.
        assertTrue(navigate("geo:0,0?q=MY_LOCATION"))
        assertEquals(2, NativeLocation.switches)
        assertSame(root, screens.top)
    }

    @Test
    fun satelliteImageryIsShownOnceItsSourceIsConfigured() {
        // As numbered by Android Auto.
        val showSatellite = "google.maps://maps.google.com/?act=5&notts=1"
        assertTrue(navigate(showSatellite))
        assertNull(NativeFramework.backgroundTilesEnabled)

        // The tile server is set in the phone settings.
        NativeFramework.backgroundTilesUrl = "https://tiles.example.com/{z}/{x}/{y}.jpg"
        assertTrue(navigate(showSatellite))
        assertEquals(true, NativeFramework.backgroundTilesEnabled)
        assertTrue(act("hide_satellite"))
        assertEquals(false, NativeFramework.backgroundTilesEnabled)
    }

    private fun navigate(uri: String) = process(Intent(CarContext.ACTION_NAVIGATE, Uri.parse(uri)))

    private fun view(uri: String) = process(Intent(Intent.ACTION_VIEW, Uri.parse(uri)))

    private fun act(action: String) = view("geo.action:?act=$action")

    private fun process(intent: Intent) =
        IntentUtils.processIntent(context, sdk, mock(Renderer::class.java), display, true, intent)

    private fun startCarNavigation(): Screen {
        navigating = true
        val navigation = NavigationScreen.Builder(context, sdk, mock(Renderer::class.java)).build()
        screens.push(navigation)
        return navigation
    }

    private fun showResults(name: String) {
        val description = SearchResult.Description("Type", "", Distance.EMPTY, "", 0, 0, 0, false)
        val result = SearchResult(name, description, 5.0, 6.0, intArrayOf(), intArrayOf(), Popularity.defaultInstance())
        (screens.top as SearchScreen).onResultsUpdate(arrayOf(result), 0L)
    }

    private fun plannedDestination(): MapObject {
        val destination = ArgumentCaptor.forClass(MapObject::class.java)
        verify(routing).prepare(ArgumentMatchers.eq(myPosition), destination.capture())
        return destination.value
    }

    private fun addedStop(): MapObject {
        val stop = ArgumentCaptor.forClass(MapObject::class.java)
        verify(routing).addStop(capture(stop))
        return stop.value
    }

    private fun plan() {
        navigating = false
        planning = true
    }

    private fun endRoute(): Boolean {
        val ended = navigating || planning
        navigating = false
        planning = false
        return ended
    }

    private fun screen() = object : Screen(context) {
        override fun onGetTemplate(): Template = MessageTemplate.Builder("Screen").build()
    }

    // Mockito matchers return null. Unlike a non-null parameter type, a generic return type isn't checked for null.
    private fun <T> anyValue(): T = ArgumentMatchers.any<T>()

    private fun <T> capture(captor: ArgumentCaptor<T>): T = captor.capture()

    // Robolectric shadows require an instantiable class, not an object.
    @Implements(OrganicMaps::class)
    @Suppress("UtilityClassWithPublicConstructor")
    class Sdk {
        companion object {
            // Skips loading the native library.
            @Implementation
            @JvmStatic
            @JvmName("__staticInitializer__")
            fun staticInitializer() = Unit
        }
    }

    @Implements(Framework::class)
    @Suppress("UtilityClassWithPublicConstructor", "UnusedParameter", "FunctionOnlyReturningConstant")
    class NativeFramework {
        companion object {
            var backgroundTilesUrl = ""
            var backgroundTilesEnabled: Boolean? = null

            @Implementation
            @JvmStatic
            fun nativeFormatLatLon(lat: Double, lon: Double, formatId: Int) = "$lat, $lon"

            @Implementation
            @JvmStatic
            fun nativeStopLocationFollow() = Unit

            @Implementation
            @JvmStatic
            fun nativeSetViewportCenter(lat: Double, lon: Double, zoom: Int) = Unit

            @Implementation
            @JvmStatic
            fun nativeSetSearchViewport(lat: Double, lon: Double, zoom: Int) = Unit

            @Implementation
            @JvmStatic
            fun nativeGetRouteFollowingInfo(): RoutingInfo? = null

            @Implementation
            @JvmStatic
            fun nativeGetBackgroundTilesUrl() = backgroundTilesUrl

            @Implementation
            @JvmStatic
            fun nativeSetBackgroundTilesEnabled(enabled: Boolean) {
                backgroundTilesEnabled = enabled
            }
        }
    }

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

            @Implementation
            @JvmStatic
            fun nativeClearApiPoints() = Unit
        }
    }

    @Implements(SearchEngine::class)
    @Suppress("UtilityClassWithPublicConstructor", "UnusedParameter")
    class NativeSearch {
        companion object {
            val queries = mutableListOf<String>()

            @Implementation
            @JvmStatic
            @Suppress("LongParameterList")
            fun nativeRunSearch(
                bytes: ByteArray,
                isCategory: Boolean,
                language: String,
                timestamp: Long,
                hasLocation: Boolean,
                lat: Double,
                lon: Double,
            ): Boolean {
                queries += String(bytes)
                return true
            }

            @Implementation
            @JvmStatic
            fun nativeCancelAllSearches() = Unit

            @Implementation
            @JvmStatic
            fun nativeSelectResult(index: Int) = Unit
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

    @Implements(LocationState::class)
    @Suppress("UtilityClassWithPublicConstructor")
    class NativeLocation {
        companion object {
            var mode = LocationState.FOLLOW
            var switches = 0

            @Implementation
            @JvmStatic
            fun nativeGetMode() = mode

            @Implementation
            @JvmStatic
            fun nativeSwitchToNextMode() {
                ++switches
            }
        }
    }
}
