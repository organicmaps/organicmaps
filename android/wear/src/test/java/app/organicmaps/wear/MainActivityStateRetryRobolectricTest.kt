package app.organicmaps.wear

import android.net.Uri
import app.organicmaps.wear.protocol.WearNavigationData
import app.organicmaps.wear.protocol.WearNavigationMode
import com.google.android.gms.tasks.TaskCompletionSource
import com.google.android.gms.tasks.Tasks
import com.google.android.gms.wearable.CapabilityClient
import com.google.android.gms.wearable.CapabilityInfo
import com.google.android.gms.wearable.DataEventBuffer
import com.google.android.gms.wearable.DataItem
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.Mockito.any
import org.mockito.Mockito.clearInvocations
import org.mockito.Mockito.mock
import org.mockito.Mockito.times
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when`
import org.robolectric.RobolectricTestRunner
import org.robolectric.android.controller.ActivityController
import org.robolectric.annotation.Config
import org.robolectric.annotation.LooperMode

@RunWith(RobolectricTestRunner::class)
@LooperMode(LooperMode.Mode.PAUSED)
@Config(sdk = [35])
class MainActivityStateRetryRobolectricTest : MainActivityTestBase() {
    @Test
    fun reconnectReplacesPhoneHintWithNavigationPrompt() {
        publishedMode = WearNavigationMode.NORMAL
        val controller = createActivity()
        val activity = controller.get()
        val screen = activity.window.decorView
        val phoneHint = activity.getString(R.string.wear_no_phone_message)
        val navigationPrompt = activity.getString(R.string.wear_no_navigation_message)
        mainLooper.idle()
        assertTrue(containsText(screen, phoneHint))
        assertFalse(containsText(screen, navigationPrompt))

        val read = TaskCompletionSource<DataItem>()
        `when`(dataClient.getDataItem(any(Uri::class.java))).thenReturn(read.task)
        activity.onCapabilityChanged(reachablePhone)
        mainLooper.idle()
        assertFalse(containsText(screen, phoneHint))
        assertFalse(containsText(screen, navigationPrompt))
        assertTrue(containsText(screen, activity.getString(R.string.app_name)))

        read.setResult(cachedNavigationMode())
        mainLooper.idle()
        assertFalse(containsText(screen, phoneHint))
        assertTrue(containsText(screen, navigationPrompt))
        controller.pause().stop().destroy()
    }

    @Test
    fun phoneHintKeepsTitleHiddenOnPauseUntilResume() {
        val controller = createActivity()
        val activity = controller.get()
        val screen = activity.window.decorView
        val title = activity.getString(R.string.app_name)
        mainLooper.idle()
        assertTrue(containsText(screen, activity.getString(R.string.wear_no_phone_message)))

        controller.pause()
        assertFalse(containsText(screen, title))
        controller.resume()
        assertTrue(containsText(screen, title))
        controller.pause().stop().destroy()
    }

    @Test
    fun disconnectDuringRefreshReplacesTurnWithPhoneHintAndIgnoresLateRead() {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        val screen = activity.window.decorView
        mainLooper.idle()
        deliverDetails(activity, "Current street")

        val read = TaskCompletionSource<DataItem>()
        `when`(dataClient.getDataItem(any(Uri::class.java))).thenReturn(read.task)
        activity.onDataChanged(mock(DataEventBuffer::class.java))
        mainLooper.idle()
        assertTrue(containsText(screen, "Current street"))

        val disconnected = mock(CapabilityInfo::class.java)
        `when`(disconnected.name).thenReturn(WearNavigationData.CAPABILITY_PHONE_APP)
        `when`(disconnected.nodes).thenReturn(emptySet())
        activity.onCapabilityChanged(disconnected)
        mainLooper.idle()
        val phoneHint = activity.getString(R.string.wear_no_phone_message)
        assertTrue(containsText(screen, phoneHint))
        assertFalse(containsText(screen, "Current street"))

        read.setResult(cachedNavigationMode())
        mainLooper.idle()
        deliverDetails(activity, "Late street")
        assertTrue(containsText(screen, phoneHint))
        assertFalse(containsText(screen, "Late street"))
        controller.pause().stop().destroy()
    }

    @Test
    fun failedPhoneLookupOnWakeUpIsRetriedWithoutAnotherWakeUp() {
        assertFailedReadOnWakeUpIsRetried {
            whenPhoneLookedUp()
                .thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
                .thenAnswer { Tasks.forResult(reachablePhone) }
        }
    }

    @Test
    fun failedStateReadOnWakeUpIsRetriedWithoutAnotherWakeUp() {
        assertFailedReadOnWakeUpIsRetried {
            `when`(dataClient.getDataItem(any(Uri::class.java)))
                .thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
                .thenAnswer { Tasks.forResult(cachedNavigationMode()) }
        }
    }

    private fun assertFailedReadOnWakeUpIsRetried(failNextRead: () -> Unit) {
        val controller = createActivityInAmbientMode()
        val activity = controller.get()

        failNextRead()
        // On Wear OS 6 the screen stays resumed when the watch wakes up.
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        deliverDetails(activity, "Missed street")
        assertFalse(containsText(activity.window.decorView, "Missed street"))
        // The phone may still navigate, so the screen does not ask to start navigation.
        assertFalse(containsText(activity.window.decorView, activity.getString(R.string.wear_no_navigation_message)))
        assertFalse(containsText(activity.window.decorView, activity.getString(R.string.wear_no_phone_message)))

        mainLooper.idleFor(2, TimeUnit.SECONDS)
        deliverDetails(activity, "Next street")
        assertTrue(containsText(activity.window.decorView, "Next street"))
        controller.pause().stop().destroy()
    }

    @Test
    fun wakeUpShowsNeitherLateTurnNorStatusUntilStateIsRead() {
        val controller = createActivityInAmbientMode()
        val activity = controller.get()

        whenPhoneLookedUp().thenReturn(TaskCompletionSource<CapabilityInfo>().task)
        powerManager.turnScreenOn(true)
        // Arrives once the watch is awake, before the screen receives that it woke up.
        deliverDetails(activity, "Late street")
        mainLooper.idle()
        assertFalse(containsText(activity.window.decorView, "Late street"))
        // The mode read before the watch slept is not trusted while the new read is pending.
        deliverDetails(activity, "While reading")
        assertFalse(containsText(activity.window.decorView, "While reading"))
        verify(capabilityClient, times(1)).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        mainLooper.idleFor(6, TimeUnit.SECONDS)

        assertFalse(
            containsText(activity.window.decorView, activity.getString(R.string.wear_navigation_active_message)),
        )
        controller.pause().stop().destroy()
    }

    @Test
    fun failedReadHidesStatusShownBeforeUntilRetried() {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        val navigationStatus = activity.getString(R.string.wear_navigation_active_message)
        assertTrue(containsText(activity.window.decorView, navigationStatus))

        `when`(dataClient.getDataItem(any(Uri::class.java)))
            .thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
            .thenAnswer { Tasks.forResult(cachedNavigationMode()) }
        activity.onDataChanged(mock(DataEventBuffer::class.java))
        mainLooper.idle()
        // The change that could not be read may be the end of navigation.
        assertFalse(containsText(activity.window.decorView, navigationStatus))

        mainLooper.idleFor(2, TimeUnit.SECONDS)
        assertTrue(containsText(activity.window.decorView, navigationStatus))
        controller.pause().stop().destroy()
    }

    @Test
    fun screenChangeReceivedLateFollowsCurrentScreenState() {
        phoneOnline = true
        val controller = createActivity()
        mainLooper.idle()

        // The watch is awake again by the time the screen receives that it turned off: one wake-up, one check.
        clearInvocations(capabilityClient)
        powerManager.turnScreenOn(false)
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        verifyPhoneLookupCount(1)

        powerManager.turnScreenOn(false)
        mainLooper.idle()
        // The watch sleeps again by the time the screen receives that it woke up.
        clearInvocations(capabilityClient)
        powerManager.turnScreenOn(true)
        powerManager.turnScreenOn(false)
        mainLooper.idle()
        verifyPhoneLookupCount(0)
        controller.pause().stop().destroy()
    }

    @Test
    fun stateReadRetriesRunOutAndStartOverOnPhoneCapabilityChange() {
        assertStateReadRetriesRunOutAndStartOver { activity -> activity.onCapabilityChanged(reachablePhone) }
    }

    @Test
    fun stateReadRetriesRunOutAndStartOverOnStateChange() {
        assertStateReadRetriesRunOutAndStartOver { activity ->
            activity.onDataChanged(mock(DataEventBuffer::class.java))
        }
    }

    private fun assertStateReadRetriesRunOutAndStartOver(change: (MainActivity) -> Unit) {
        val controller = createActivityInAmbientMode()
        val activity = controller.get()

        `when`(dataClient.getDataItem(any(Uri::class.java)))
            .thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
        clearInvocations(dataClient, capabilityClient)
        powerManager.turnScreenOn(true)
        mainLooper.idleFor(10, TimeUnit.MINUTES)
        // The first read and five retries, each from the phone lookup: 2, 4, 8, 16 and 32 s.
        verifyStateReadCount(6)
        verifyPhoneLookupCount(6)

        change(activity)
        mainLooper.idle()
        verifyStateReadCount(7)
        mainLooper.idleFor(2, TimeUnit.SECONDS)
        verifyStateReadCount(8)
        controller.pause().stop().destroy()
    }

    @Test
    fun pauseCancelsStateReadRetry() {
        val controller = createActivityInAmbientMode()

        whenPhoneLookedUp().thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
        clearInvocations(capabilityClient)
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        mainLooper.idleFor(2, TimeUnit.SECONDS)
        verifyPhoneLookupCount(2)

        controller.pause()
        mainLooper.idleFor(2, TimeUnit.MINUTES)
        verifyPhoneLookupCount(2)
        controller.stop().destroy()
    }

    @Test
    fun newerCheckReplacesPendingStateReadRetry() {
        val controller = createActivityInAmbientMode()
        val activity = controller.get()

        whenPhoneLookedUp()
            .thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
            .thenAnswer { Tasks.forResult(reachablePhone) }
        `when`(dataClient.getDataItem(any(Uri::class.java)))
            .thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
            .thenAnswer { Tasks.forResult(cachedNavigationMode()) }
        clearInvocations(capabilityClient)
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        mainLooper.idleFor(1, TimeUnit.SECONDS)
        // A newer check fails one second before the retry of the wake-up check is due.
        activity.onCapabilityChanged(reachablePhone)
        mainLooper.idle()
        mainLooper.idleFor(1, TimeUnit.SECONDS)
        verifyPhoneLookupCount(1)

        mainLooper.idleFor(1, TimeUnit.SECONDS)
        verifyPhoneLookupCount(2)
        deliverDetails(activity, "Next street")
        assertTrue(containsText(activity.window.decorView, "Next street"))
        mainLooper.idleFor(2, TimeUnit.MINUTES)
        verifyPhoneLookupCount(2)
        controller.pause().stop().destroy()
    }

    @Test
    fun lookupFailedAfterNewerCheckIsNotRetried() {
        val controller = createActivityInAmbientMode()
        val activity = controller.get()

        val staleLookup = TaskCompletionSource<CapabilityInfo>()
        whenPhoneLookedUp().thenReturn(staleLookup.task).thenAnswer { Tasks.forResult(reachablePhone) }
        clearInvocations(capabilityClient)
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        activity.onCapabilityChanged(reachablePhone)
        mainLooper.idle()

        staleLookup.setException(IllegalStateException("Data Layer unavailable"))
        mainLooper.idleFor(2, TimeUnit.MINUTES)
        verifyPhoneLookupCount(1)
        deliverDetails(activity, "Next street")
        assertTrue(containsText(activity.window.decorView, "Next street"))
        controller.pause().stop().destroy()
    }

    private fun createActivityInAmbientMode(): ActivityController<MainActivity> {
        phoneOnline = true
        val controller = createActivity()
        mainLooper.idle()
        powerManager.turnScreenOn(false)
        mainLooper.idle()
        return controller
    }

    private fun whenPhoneLookedUp() = `when`(
        capabilityClient.getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE),
    )

    private fun verifyPhoneLookupCount(expected: Int) {
        verify(capabilityClient, times(expected))
            .getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE)
    }

    private fun verifyStateReadCount(expected: Int) {
        verify(dataClient, times(expected)).getDataItem(any(Uri::class.java))
    }
}
