package app.organicmaps.intent.geo.handlers

import android.content.Context
import app.organicmaps.sdk.Map
import app.organicmaps.sdk.location.LocationHelper
import app.organicmaps.sdk.location.LocationState
import org.junit.Assert.assertEquals
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.Mockito.mock
import org.mockito.Mockito.`when` as whenever
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.Implementation
import org.robolectric.annotation.Implements

@RunWith(RobolectricTestRunner::class)
@Config(
    shadows = [DefaultControlActionHandlerTest.NativeMap::class, DefaultControlActionHandlerTest.NativeLocation::class],
)
class DefaultControlActionHandlerTest {
    private val locationHelper = mock(LocationHelper::class.java)
    private val handler = DefaultControlActionHandler(mock(Context::class.java), locationHelper)

    @Before
    fun setUp() {
        NativeMap.engineCreated = true
        NativeLocation.mode = LocationState.PENDING_POSITION
        NativeLocation.switches = 0
        whenever(locationHelper.isActive).thenReturn(true)
    }

    @Test
    fun pendingPositionIsFollowedOnceItIsFound() {
        // The next mode would turn the location off.
        handler.changeMapViewToFollowMode()
        handler.showMyLocation()

        assertEquals(0, NativeLocation.switches)
    }

    @Test
    fun movedMapFollowsThePositionAgain() {
        NativeLocation.mode = LocationState.NOT_FOLLOW

        handler.changeMapViewToFollowMode()

        assertEquals(1, NativeLocation.switches)
    }

    // Robolectric shadows require an instantiable class, not an object.
    @Implements(Map::class)
    @Suppress("UtilityClassWithPublicConstructor")
    class NativeMap {
        companion object {
            var engineCreated = true

            @Implementation
            @JvmStatic
            fun nativeIsEngineCreated() = engineCreated
        }
    }

    @Implements(LocationState::class)
    @Suppress("UtilityClassWithPublicConstructor")
    class NativeLocation {
        companion object {
            var mode = LocationState.PENDING_POSITION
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
