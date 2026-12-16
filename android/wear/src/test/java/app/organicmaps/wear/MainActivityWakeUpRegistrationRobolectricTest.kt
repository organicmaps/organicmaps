package app.organicmaps.wear

import app.organicmaps.wear.protocol.WearNavigationData
import com.google.android.gms.tasks.TaskCompletionSource
import com.google.android.gms.tasks.Tasks
import com.google.android.gms.wearable.DataClient
import com.google.android.gms.wearable.MessageClient
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.Mockito.any
import org.mockito.Mockito.times
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when`
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.LooperMode

@RunWith(RobolectricTestRunner::class)
@LooperMode(LooperMode.Mode.PAUSED)
@Config(sdk = [35])
class MainActivityWakeUpRegistrationRobolectricTest : MainActivityTestBase() {
    @Test
    fun registrationsThatRanOutOfRetriesStartOverOnWakeUp() {
        val unavailable = Tasks.forException<Void>(IllegalStateException("Data Layer unavailable"))
        val registered = TaskCompletionSource<Void>().apply { setResult(null) }.task
        whenStateListenerAdded()
            .thenReturn(unavailable, unavailable, unavailable, unavailable, unavailable, unavailable, registered)
        whenPhoneListenerAdded()
            .thenReturn(unavailable, unavailable, unavailable, unavailable, unavailable, unavailable, registered)
        val controller = createActivity()
        val activity = controller.get()
        // Retries back off: 2, 4, 8, 16 and 32 s.
        mainLooper.idleFor(10, TimeUnit.MINUTES)
        verify(dataClient, times(6))
            .addListener(activity, NavigationStateSource.NAVIGATION_STATE_URI, DataClient.FILTER_LITERAL)
        verify(capabilityClient, times(6)).addListener(activity, WearNavigationData.CAPABILITY_PHONE_APP)

        // On Wear OS 6 the screen stays resumed in ambient mode and when the watch wakes up.
        powerManager.turnScreenOn(false)
        mainLooper.idle()
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        verify(dataClient, times(7))
            .addListener(activity, NavigationStateSource.NAVIGATION_STATE_URI, DataClient.FILTER_LITERAL)
        verify(capabilityClient, times(7)).addListener(activity, WearNavigationData.CAPABILITY_PHONE_APP)
        controller.pause().stop().destroy()
    }

    @Test
    fun registrationsWithScheduledRetryAreRetriedAtOnceOnWakeUp() {
        phoneOnline = true
        val unavailable = Tasks.forException<Void>(IllegalStateException("Data Layer unavailable"))
        val registered = TaskCompletionSource<Void>().apply { setResult(null) }.task
        `when`(messageClient.addListener(any(MessageClient.OnMessageReceivedListener::class.java)))
            .thenReturn(unavailable, unavailable, unavailable, unavailable, unavailable, registered)
        whenStateListenerAdded()
            .thenReturn(unavailable, unavailable, unavailable, unavailable, unavailable, registered)
        whenPhoneListenerAdded()
            .thenReturn(unavailable, unavailable, unavailable, unavailable, unavailable, registered)
        val controller = createActivity()
        val activity = controller.get()
        // The registrations fail at 0, 2, 6, 14 and 30 s, so the next retry is 32 s away.
        mainLooper.idleFor(31, TimeUnit.SECONDS)
        verifyListenerRegistrationCount(activity, 5)

        // The Data Layer recovers while the screen is off. On Wear OS 6 waking up does not resume the screen.
        powerManager.turnScreenOn(false)
        mainLooper.idle()
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        verifyListenerRegistrationCount(activity, 6)
        verify(capabilityClient).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        deliverDetails(activity, "First street")
        assertTrue(containsText(activity.window.decorView, "First street"))

        // Neither the retry scheduled before the wake-up nor the next wake-up registers again.
        mainLooper.idleFor(2, TimeUnit.MINUTES)
        powerManager.turnScreenOn(false)
        mainLooper.idle()
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        verifyListenerRegistrationCount(activity, 6)
        controller.pause().stop().destroy()
    }

    @Test
    fun registrationRetriesBackOffAgainAfterWakeUp() {
        val unavailable = Tasks.forException<Void>(IllegalStateException("Data Layer unavailable"))
        `when`(messageClient.addListener(any(MessageClient.OnMessageReceivedListener::class.java)))
            .thenReturn(unavailable)
        whenStateListenerAdded().thenReturn(unavailable)
        whenPhoneListenerAdded().thenReturn(unavailable)
        val controller = createActivity()
        val activity = controller.get()
        // The last retry, 32 s away, is scheduled.
        mainLooper.idleFor(31, TimeUnit.SECONDS)
        verifyListenerRegistrationCount(activity, 5)

        powerManager.turnScreenOn(false)
        mainLooper.idle()
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        verifyListenerRegistrationCount(activity, 6)
        // Retried after 2 and 4 s, as after a resume.
        mainLooper.idleFor(3, TimeUnit.SECONDS)
        verifyListenerRegistrationCount(activity, 7)
        mainLooper.idleFor(4, TimeUnit.SECONDS)
        verifyListenerRegistrationCount(activity, 8)
        controller.pause().stop().destroy()
    }

    @Test
    fun messageListenerRegistrationWaitsForWakeUpInAmbientMode() {
        phoneOnline = true
        val unavailable = Tasks.forException<Void>(IllegalStateException("Data Layer unavailable"))
        val registered = TaskCompletionSource<Void>().apply { setResult(null) }.task
        `when`(messageClient.addListener(any(MessageClient.OnMessageReceivedListener::class.java)))
            .thenReturn(unavailable, unavailable, registered)
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        verify(messageClient).addListener(activity)

        // The retry already scheduled fails in ambient mode, and then the registration waits.
        powerManager.turnScreenOn(false)
        mainLooper.idleFor(2, TimeUnit.MINUTES)
        verify(messageClient, times(2)).addListener(activity)

        powerManager.turnScreenOn(true)
        mainLooper.idle()
        verify(messageClient, times(3)).addListener(activity)
        verify(capabilityClient).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        controller.pause().stop().destroy()
    }

    private fun verifyListenerRegistrationCount(activity: MainActivity, expected: Int) {
        verify(messageClient, times(expected)).addListener(activity)
        verify(dataClient, times(expected))
            .addListener(activity, NavigationStateSource.NAVIGATION_STATE_URI, DataClient.FILTER_LITERAL)
        verify(capabilityClient, times(expected)).addListener(activity, WearNavigationData.CAPABILITY_PHONE_APP)
    }
}
