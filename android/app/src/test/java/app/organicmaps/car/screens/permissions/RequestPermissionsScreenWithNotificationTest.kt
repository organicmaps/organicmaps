package app.organicmaps.car.screens.permissions

import android.Manifest.permission.ACCESS_COARSE_LOCATION
import android.Manifest.permission.ACCESS_FINE_LOCATION
import android.Manifest.permission.POST_NOTIFICATIONS
import android.app.Application
import android.os.Looper
import androidx.car.app.AppManager
import androidx.car.app.Screen
import androidx.car.app.ScreenManager
import androidx.car.app.model.MessageTemplate
import androidx.car.app.model.Template
import androidx.car.app.testing.TestCarContext
import androidx.lifecycle.Lifecycle
import app.organicmaps.car.screens.NavigationStartFailureTest
import app.organicmaps.sdk.OrganicMaps
import java.time.Duration
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.Mockito.mock
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], application = Application::class, shadows = [NavigationStartFailureTest.ShadowOrganicMaps::class])
class RequestPermissionsScreenWithNotificationTest {
    @Test
    fun preciseGrantCompletesOnlyWhileStartedAndAfterTheScreenLeavesTheStack() {
        val application = RuntimeEnvironment.getApplication()
        shadowOf(application).grantPermissions(ACCESS_COARSE_LOCATION, POST_NOTIFICATIONS)
        val context = TestCarContext.createCarContext(application)
        context.overrideCarService(AppManager::class.java, mock(AppManager::class.java))
        context.lifecycleOwner.mRegistry.currentState = Lifecycle.State.RESUMED
        val screens = context.getCarService(ScreenManager::class.java)
        screens.push(
            object : Screen(context) {
                override fun onGetTemplate(): Template = MessageTemplate.Builder("Map").build()
            },
        )

        var calls = 0
        var request: Screen? = null
        // A route that waited for the request is shown from the callback, so the request must be gone by then.
        request = RequestPermissionsScreenWithNotification(context, mock(OrganicMaps::class.java)) {
            ++calls
            assertFalse(screens.screenStack.contains(request))
        }
        screens.push(request)
        val looper = shadowOf(Looper.getMainLooper())
        looper.idleFor(Duration.ofSeconds(1))
        assertEquals(0, calls)

        context.lifecycleOwner.mRegistry.currentState = Lifecycle.State.CREATED
        shadowOf(application).grantPermissions(ACCESS_FINE_LOCATION)
        looper.idleFor(Duration.ofSeconds(1))
        assertEquals(0, calls)

        context.lifecycleOwner.mRegistry.currentState = Lifecycle.State.RESUMED
        looper.idle()
        assertEquals(1, calls)
    }
}
