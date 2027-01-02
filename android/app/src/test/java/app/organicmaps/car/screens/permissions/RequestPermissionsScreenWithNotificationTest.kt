package app.organicmaps.car.screens.permissions

import android.Manifest.permission.ACCESS_COARSE_LOCATION
import android.Manifest.permission.ACCESS_FINE_LOCATION
import android.Manifest.permission.POST_NOTIFICATIONS
import android.app.Application
import android.app.NotificationManager
import android.os.Looper
import androidx.car.app.AppManager
import androidx.car.app.Screen
import androidx.car.app.ScreenManager
import androidx.car.app.model.MessageTemplate
import androidx.car.app.model.Template
import androidx.car.app.testing.TestCarContext
import androidx.core.app.NotificationCompat
import androidx.lifecycle.Lifecycle
import app.organicmaps.car.screens.NavigationStartFailureTest
import app.organicmaps.sdk.OrganicMaps
import java.time.Duration
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNull
import org.junit.Before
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
    private val application = RuntimeEnvironment.getApplication()
    private val manager = application.getSystemService(NotificationManager::class.java)
    private val main = shadowOf(Looper.getMainLooper())
    private lateinit var context: TestCarContext
    private var calls = 0

    @Before
    fun setUp() {
        shadowOf(application).grantPermissions(POST_NOTIFICATIONS)
        shadowOf(application).denyPermissions(ACCESS_COARSE_LOCATION, ACCESS_FINE_LOCATION)
        context = TestCarContext.createCarContext(application)
        context.overrideCarService(AppManager::class.java, mock(AppManager::class.java))
        context.lifecycleOwner.mRegistry.currentState = Lifecycle.State.RESUMED
        val screens = context.getCarService(ScreenManager::class.java)
        screens.push(
            object : Screen(context) {
                override fun onGetTemplate(): Template = MessageTemplate.Builder("Map").build()
            },
        )
    }

    private fun showPermissionRequest() {
        val screens = context.getCarService(ScreenManager::class.java)
        lateinit var request: Screen
        // A route that waited for the request is shown from the callback, so the request must be gone by then.
        request = RequestPermissionsScreenWithNotification(context, mock(OrganicMaps::class.java)) {
            ++calls
            assertFalse(screens.screenStack.contains(request))
        }
        screens.push(request)
    }

    @Test
    fun grantWhileVisibleFinishesBeforeReportingAndCancelsPrompt() {
        shadowOf(application).grantPermissions(ACCESS_COARSE_LOCATION)
        showPermissionRequest()
        val prompt = shadowOf(manager).getNotification(RequestPermissionsScreenWithNotification.NOTIFICATION_ID)
        assertEquals(NotificationCompat.PRIORITY_HIGH, prompt.priority)
        assertNotEquals("ANDROID_AUTO", prompt.channelId)
        assertEquals(NotificationManager.IMPORTANCE_HIGH, manager.getNotificationChannel(prompt.channelId).importance)
        main.idleFor(Duration.ofSeconds(1))
        assertEquals(0, calls)

        shadowOf(application).grantPermissions(ACCESS_FINE_LOCATION)
        main.idleFor(Duration.ofSeconds(1))
        assertEquals(1, calls)
        assertNull(shadowOf(manager).getNotification(RequestPermissionsScreenWithNotification.NOTIFICATION_ID))
    }

    @Test
    fun stoppedScreenWaitsForRestartToReportPermissionGrant() {
        showPermissionRequest()
        main.idleFor(Duration.ofSeconds(1))
        context.lifecycleOwner.mRegistry.currentState = Lifecycle.State.CREATED
        shadowOf(application).grantPermissions(ACCESS_COARSE_LOCATION, ACCESS_FINE_LOCATION)
        main.idleFor(Duration.ofSeconds(1))
        assertEquals(0, calls)
        context.lifecycleOwner.mRegistry.currentState = Lifecycle.State.RESUMED
        main.idle()
        assertEquals(1, calls)
        assertNull(shadowOf(manager).getNotification(RequestPermissionsScreenWithNotification.NOTIFICATION_ID))
    }
}
