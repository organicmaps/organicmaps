package app.organicmaps.wear

import android.Manifest
import android.app.NotificationManager
import android.content.ComponentName
import android.content.pm.ActivityInfo
import android.net.Uri
import app.organicmaps.wear.protocol.WearNavigationData
import app.organicmaps.wear.protocol.WearNavigationMode
import com.google.android.gms.common.api.ApiException
import com.google.android.gms.common.api.Status
import com.google.android.gms.tasks.TaskCompletionSource
import com.google.android.gms.tasks.Tasks
import com.google.android.gms.wearable.CapabilityClient
import com.google.android.gms.wearable.DataClient
import com.google.android.gms.wearable.DataEventBuffer
import com.google.android.gms.wearable.DataItem
import com.google.android.gms.wearable.MessageClient
import com.google.android.gms.wearable.WearableStatusCodes
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.Mockito.any
import org.mockito.Mockito.clearInvocations
import org.mockito.Mockito.eq
import org.mockito.Mockito.mock
import org.mockito.Mockito.never
import org.mockito.Mockito.times
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when`
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.LooperMode

@RunWith(RobolectricTestRunner::class)
@LooperMode(LooperMode.Mode.PAUSED)
@Config(sdk = [35])
class MainActivityRobolectricTest : MainActivityTestBase() {
    @Test
    fun phoneCapabilityReconnectReadsCachedModeAndAllowsLiveDetails() {
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        verify(dataClient, never()).getDataItem(any(Uri::class.java))

        // No DataItem event or second onResume: the phone capability alone changes. A lookup could fail, so the
        // reconnect is applied from the callback.
        clearInvocations(capabilityClient)
        activity.onCapabilityChanged(reachablePhone)
        mainLooper.idle()
        verify(capabilityClient, never())
            .getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE)
        verify(dataClient).getDataItem(any(Uri::class.java))
        deliverDetails(activity, "Rue Lamartine")
        assertTrue(containsText(activity.window.decorView, "Rue Lamartine"))
        controller.pause().stop().destroy()
    }

    @Test
    fun navigationStartsOngoingServiceAndSyncsPhone() {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        val started = shadowOf(activity.application).nextStartedService
        assertEquals(NavigationOngoingService::class.java.name, started.component?.className)
        verify(capabilityClient, never()).removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        assertTrue(containsText(activity.window.decorView, activity.getString(R.string.wear_navigation_active_message)))
        assertNull(shadowOf(activity).lastRequestedPermission)
        // Delivery starts a phone app that died during navigation, and its startup republishes the mode.
        verify(messageClient).sendMessage(eq("phone-id"), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())
        controller.pause().stop().destroy()
    }

    @Test
    fun screenIsNotStackedWhenStartedWithAnotherIntent() {
        val context = RuntimeEnvironment.getApplication()
        val screen = context.packageManager.getActivityInfo(ComponentName(context, MainActivity::class.java), 0)

        // The app list and the Ongoing Activity start the screen with different intents.
        assertEquals(ActivityInfo.LAUNCH_SINGLE_TOP, screen.launchMode)
    }

    @Test
    fun navigationAsksForNotificationsOnceAndStartsOngoingServiceOnceAllowed() {
        phoneOnline = true
        // Robolectric does not tie this to the permission, unlike Android 13+.
        val notifications =
            shadowOf(RuntimeEnvironment.getApplication().getSystemService(NotificationManager::class.java))
        notifications.setNotificationsEnabled(false)
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        // The Ongoing Activity is hidden without notifications, so the service is not started yet.
        assertNull(shadowOf(activity.application).nextStartedService)
        val request = shadowOf(activity).lastRequestedPermission
        assertArrayEquals(arrayOf(Manifest.permission.POST_NOTIFICATIONS), request.requestedPermissions)

        // The dialog pauses the screen; a denial is not asked again when the screen returns.
        controller.pause().resume()
        mainLooper.idle()
        assertNull(shadowOf(activity.application).nextStartedService)
        assertSame(request, shadowOf(activity).lastRequestedPermission)

        notifications.setNotificationsEnabled(true)
        controller.pause().resume()
        mainLooper.idle()
        assertEquals(
            NavigationOngoingService::class.java.name,
            shadowOf(activity.application).nextStartedService.component?.className,
        )
        assertSame(request, shadowOf(activity).lastRequestedPermission)
        controller.pause().stop().destroy()
    }

    @Test
    fun onlyNavigationRequestsTurnsAndStartsOngoingService() {
        phoneOnline = true
        publishedMode = WearNavigationMode.NORMAL
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        verify(dataClient).getDataItem(any(Uri::class.java))
        assertTrue(containsText(activity.window.decorView, activity.getString(R.string.wear_no_navigation_message)))
        assertNull(shadowOf(activity.application).nextStartedService)
        assertNull(shadowOf(activity).lastRequestedPermission)
        verify(messageClient, never()).sendMessage(any(), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())
        verify(capabilityClient, never()).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)

        publishedMode = WearNavigationMode.NAVIGATION
        activity.onDataChanged(mock(DataEventBuffer::class.java))
        mainLooper.idle()
        verify(capabilityClient).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        assertEquals(
            NavigationOngoingService::class.java.name,
            shadowOf(activity.application).nextStartedService.component?.className,
        )
        controller.pause().stop().destroy()
    }

    @Test
    @Config(sdk = [30])
    fun navigationWithoutNotificationsAsksForNothingBeforeAndroid13() {
        phoneOnline = true
        shadowOf(RuntimeEnvironment.getApplication().getSystemService(NotificationManager::class.java))
            .setNotificationsEnabled(false)
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        // There is no notification permission to ask for yet.
        assertNull(shadowOf(activity).lastRequestedPermission)
        assertNull(shadowOf(activity.application).nextStartedService)
        controller.pause().stop().destroy()
    }

    @Test
    fun laterMessageExtendsExpiryAndPauseClearsViews() {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        deliverDetails(activity, "First street")
        assertTrue(containsText(activity.window.decorView, "First street"))
        mainLooper.idleFor(3, TimeUnit.SECONDS)
        deliverDetails(activity, "Second street")
        mainLooper.idleFor(3, TimeUnit.SECONDS)
        assertTrue(containsText(activity.window.decorView, "Second street"))
        mainLooper.idleFor(2, TimeUnit.SECONDS)
        assertFalse(containsText(activity.window.decorView, "Second street"))

        deliverDetails(activity, "Before pause")
        controller.pause()
        assertFalse(containsText(activity.window.decorView, "Before pause"))
        controller.stop().destroy()
    }

    @Test
    fun navigationStartRetriesMessageListenerBeforeScheduledRetry() {
        assertNavigationStartRetriesMessageListener(15, 4)
    }

    @Test
    fun navigationStartRetriesMessageListenerAfterRetriesRunOut() {
        assertNavigationStartRetriesMessageListener(63, 6)
    }

    @Test
    fun recoveredNavigationReadRestartsExhaustedMessageListener() {
        assertNavigationStartRetriesMessageListener(63, 6, failFirstRead = true)
    }

    private fun assertNavigationStartRetriesMessageListener(
        elapsedSeconds: Long,
        attempts: Int,
        failFirstRead: Boolean = false,
    ) {
        phoneOnline = true
        publishedMode = WearNavigationMode.NORMAL
        `when`(messageClient.addListener(any(MessageClient.OnMessageReceivedListener::class.java)))
            .thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idleFor(elapsedSeconds, TimeUnit.SECONDS)
        verify(messageClient, times(attempts)).addListener(activity)

        `when`(messageClient.addListener(activity)).thenReturn(Tasks.forResult(null))
        publishedMode = WearNavigationMode.NAVIGATION
        if (failFirstRead) {
            `when`(dataClient.getDataItem(any(Uri::class.java)))
                .thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
                .thenAnswer { Tasks.forResult(cachedNavigationMode()) }
        }
        activity.onDataChanged(mock(DataEventBuffer::class.java))
        mainLooper.idle()
        if (failFirstRead) {
            verify(messageClient, times(attempts)).addListener(activity)
            mainLooper.idleFor(2, TimeUnit.SECONDS)
        }
        verify(capabilityClient).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        mainLooper.idleFor(1, TimeUnit.MINUTES)
        verify(messageClient, times(attempts + 1)).addListener(activity)
        controller.pause().stop().destroy()
    }

    @Test
    fun failedMessageListenerRegistrationRetriesWithoutAnotherResume() {
        phoneOnline = true

        val first = TaskCompletionSource<Void>()
        val second = TaskCompletionSource<Void>()
        `when`(messageClient.addListener(any(MessageClient.OnMessageReceivedListener::class.java)))
            .thenReturn(first.task, second.task)

        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        verify(messageClient, times(1)).addListener(activity)
        verify(capabilityClient, never()).addLocalCapability(
            WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI,
        )

        first.setException(IllegalStateException("Transient message listener failure"))
        mainLooper.idle()

        mainLooper.idleFor(1_999L, TimeUnit.MILLISECONDS)
        verify(messageClient, times(1)).addListener(activity)

        mainLooper.idleFor(1L, TimeUnit.MILLISECONDS)
        verify(messageClient, times(2)).addListener(activity)

        // The watch must not advertise before the recovered registration succeeds.
        verify(capabilityClient, never()).addLocalCapability(
            WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI,
        )

        second.setResult(null)
        mainLooper.idle()

        verify(capabilityClient).addLocalCapability(
            WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI,
        )

        deliverDetails(activity, "Recovered navigation")
        assertTrue(containsText(activity.window.decorView, "Recovered navigation"))

        controller.pause().stop().destroy()
    }

    @Test
    fun pauseCancelsPendingMessageListenerRegistrationRetry() {
        val first = TaskCompletionSource<Void>()
        `when`(messageClient.addListener(any(MessageClient.OnMessageReceivedListener::class.java)))
            .thenReturn(first.task)

        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        first.setException(IllegalStateException("Transient message listener failure"))
        mainLooper.idle()

        controller.pause()
        mainLooper.idleFor(2L, TimeUnit.SECONDS)

        verify(messageClient, times(1)).addListener(activity)
        verify(capabilityClient, never()).addLocalCapability(
            WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI,
        )

        controller.stop().destroy()
    }

    @Test
    fun failedMessageListenerRegistrationAfterPauseDoesNotRetry() {
        val first = TaskCompletionSource<Void>()
        `when`(messageClient.addListener(any(MessageClient.OnMessageReceivedListener::class.java)))
            .thenReturn(first.task)

        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        controller.pause()

        // A callback from the previous resumed generation is now obsolete.
        first.setException(IllegalStateException("Late registration failure"))
        mainLooper.idleFor(2L, TimeUnit.SECONDS)

        verify(messageClient, times(1)).addListener(activity)
        verify(capabilityClient, never()).addLocalCapability(
            WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI,
        )

        controller.stop().destroy()
    }

    @Test
    fun oldActivityAddCompletionCannotRemoveNewActivityCapability() {
        phoneOnline = true
        val pendingAdd = TaskCompletionSource<Void>()
        `when`(capabilityClient.addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI))
            .thenReturn(pendingAdd.task)

        val oldActivity = createActivity()
        mainLooper.idle()
        oldActivity.pause().stop().destroy()
        val newActivity = createActivity()
        mainLooper.idle()
        pendingAdd.setResult(null)
        mainLooper.idle()

        verify(capabilityClient, never()).removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        newActivity.pause()
        mainLooper.idle()
        verify(capabilityClient).removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        newActivity.stop().destroy()
    }

    @Test
    fun capabilityLeftByDeadProcessIsNotRetriedAndIsRemovedOnPause() {
        phoneOnline = true
        `when`(capabilityClient.addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI))
            .thenReturn(Tasks.forException(ApiException(Status(WearableStatusCodes.DUPLICATE_CAPABILITY))))

        val controller = createActivity()
        mainLooper.idleFor(4L, TimeUnit.SECONDS)
        verify(capabilityClient, times(1)).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)

        controller.pause()
        mainLooper.idle()
        verify(capabilityClient).removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        controller.stop().destroy()
    }

    @Test
    fun alreadyRemovedCapabilityIsNotRetried() {
        phoneOnline = true
        `when`(capabilityClient.removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI))
            .thenReturn(Tasks.forException(ApiException(Status(WearableStatusCodes.UNKNOWN_CAPABILITY))))

        val controller = createActivity()
        mainLooper.idle()
        controller.pause()
        mainLooper.idleFor(4L, TimeUnit.SECONDS)
        verify(capabilityClient, times(1)).removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        controller.stop().destroy()
    }

    @Test
    fun ambientModeStopsDetailsAndWakingUpSyncsPhone() {
        phoneOnline = true
        val controller = createActivity()
        mainLooper.idle()
        verify(capabilityClient).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        verify(messageClient).sendMessage(eq("phone-id"), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())

        // On Wear OS 6 the screen stays resumed in ambient mode and when the watch wakes up.
        powerManager.turnScreenOn(false)
        mainLooper.idle()
        verify(capabilityClient).removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)

        powerManager.turnScreenOn(true)
        mainLooper.idle()
        verify(capabilityClient, times(2)).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        verify(messageClient, times(2))
            .sendMessage(eq("phone-id"), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())
        controller.pause().stop().destroy()
    }

    @Test
    fun screenOffClearsTurnAndIgnoresLateDetails() {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        deliverDetails(activity, "Before ambient")
        assertTrue(containsText(activity.window.decorView, "Before ambient"))

        // The clock stays still: the expiry timer does not run while the watch sleeps.
        powerManager.turnScreenOn(false)
        mainLooper.idle()
        assertFalse(containsText(activity.window.decorView, "Before ambient"))

        // Sent before the phone saw the screen turn off.
        deliverDetails(activity, "Late street")
        assertFalse(containsText(activity.window.decorView, "Late street"))

        // The state read on wake-up must not bring back the old turn.
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        assertFalse(containsText(activity.window.decorView, "Before ambient"))
        deliverDetails(activity, "After wake-up")
        assertTrue(containsText(activity.window.decorView, "After wake-up"))

        // The watch is awake again by the time the screen receives that it turned off.
        powerManager.turnScreenOn(false)
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        assertFalse(containsText(activity.window.decorView, "After wake-up"))
        controller.pause().stop().destroy()
    }

    @Test
    fun navigationStartedInAmbientModeAsksAndSyncsOnlyAfterWakeUp() {
        phoneOnline = true
        publishedMode = WearNavigationMode.NORMAL
        val notifications =
            shadowOf(RuntimeEnvironment.getApplication().getSystemService(NotificationManager::class.java))
        notifications.setNotificationsEnabled(false)
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        // On Wear OS 6 the screen stays resumed in ambient mode.
        powerManager.turnScreenOn(false)
        mainLooper.idle()
        publishedMode = WearNavigationMode.NAVIGATION
        activity.onDataChanged(mock(DataEventBuffer::class.java))
        mainLooper.idle()
        assertNull(shadowOf(activity).lastRequestedPermission)
        verify(messageClient, never())
            .sendMessage(eq("phone-id"), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())

        powerManager.turnScreenOn(true)
        mainLooper.idle()
        assertArrayEquals(
            arrayOf(Manifest.permission.POST_NOTIFICATIONS),
            shadowOf(activity).lastRequestedPermission.requestedPermissions,
        )
        verify(messageClient).sendMessage(eq("phone-id"), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())
        controller.pause().stop().destroy()
    }

    @Test
    fun navigationStartedInAmbientModeStartsServiceWhenAllowed() {
        phoneOnline = true
        publishedMode = WearNavigationMode.NORMAL
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        powerManager.turnScreenOn(false)
        mainLooper.idle()
        publishedMode = WearNavigationMode.NAVIGATION
        activity.onDataChanged(mock(DataEventBuffer::class.java))
        mainLooper.idle()
        assertEquals(
            NavigationOngoingService::class.java.name,
            shadowOf(activity.application).nextStartedService?.component?.className,
        )
        verify(messageClient, never())
            .sendMessage(eq("phone-id"), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())
        controller.pause().stop().destroy()
    }

    @Test
    fun screenResumedInAmbientModeAndPausedScreenDoNotRequestDetails() {
        phoneOnline = true
        powerManager.turnScreenOn(false)
        val controller = createActivity()
        mainLooper.idle()
        verify(capabilityClient, never()).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)

        controller.pause()
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        verify(capabilityClient, never()).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        controller.stop().destroy()
    }

    @Test
    fun resumeShowsNoModeAndRequestsNoDetailsUntilStateIsRead() {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()

        val read = TaskCompletionSource<DataItem>()
        `when`(dataClient.getDataItem(any(Uri::class.java))).thenReturn(read.task)
        clearInvocations(capabilityClient)
        controller.pause().resume()
        mainLooper.idle()
        // The mode read before the pause may be outdated, and the phone would send a turn that is dropped.
        assertFalse(containsText(activity.window.decorView, activity.getString(R.string.wear_no_navigation_message)))
        assertFalse(
            containsText(activity.window.decorView, activity.getString(R.string.wear_navigation_active_message)),
        )
        verify(capabilityClient, never()).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)

        read.setResult(cachedNavigationMode())
        mainLooper.idle()
        verify(capabilityClient).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        deliverDetails(activity, "First street")
        assertTrue(containsText(activity.window.decorView, "First street"))
        controller.pause().stop().destroy()
    }

    @Test
    fun pauseWithdrawsPreviousProcessCapabilityAndIgnoresLateRead() {
        phoneOnline = true
        val lateRead = TaskCompletionSource<DataItem>()
        `when`(dataClient.getDataItem(any(Uri::class.java))).thenReturn(lateRead.task)
        val controller = createActivity()
        mainLooper.idle()
        verify(dataClient).getDataItem(any(Uri::class.java))
        verify(capabilityClient, never()).removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        controller.pause()

        lateRead.setResult(cachedNavigationMode())
        mainLooper.idle()

        verify(capabilityClient).removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        verify(capabilityClient, never()).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        // Android does not allow starting a foreground service from the background.
        assertNull(shadowOf(controller.get().application).nextStartedService)
        verify(messageClient, never()).sendMessage(any(), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())
        controller.stop().destroy()
    }

    @Test
    fun screenOffWithdrawsPreviousProcessCapabilityBeforeFirstReadCompletes() {
        phoneOnline = true
        val read = TaskCompletionSource<DataItem>()
        `when`(dataClient.getDataItem(any(Uri::class.java))).thenReturn(read.task)
        val controller = createActivity()
        mainLooper.idle()
        verify(dataClient).getDataItem(any(Uri::class.java))
        verify(capabilityClient, never()).removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)

        powerManager.turnScreenOn(false)
        mainLooper.idle()
        verify(capabilityClient).removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        read.setResult(cachedNavigationMode())
        mainLooper.idle()
        verify(capabilityClient, never()).addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        controller.pause().stop().destroy()
    }

    @Test
    fun failedSyncRetriesUntilSendSucceeds() {
        phoneOnline = true
        `when`(messageClient.sendMessage(any(), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any()))
            .thenReturn(Tasks.forException(IllegalStateException("Transport unavailable")))
            .thenReturn(Tasks.forResult(0))
        val controller = createActivity()
        mainLooper.idle()
        verifySyncCount(1)

        mainLooper.idleFor(2, TimeUnit.SECONDS)
        verifySyncCount(2)
        mainLooper.idleFor(60, TimeUnit.SECONDS)
        verifySyncCount(2)
        controller.pause().stop().destroy()
    }

    @Test
    fun syncRetriesRunOutAndStopWhenScreenTurnsOff() {
        phoneOnline = true
        `when`(messageClient.sendMessage(any(), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any()))
            .thenAnswer { Tasks.forException<Int>(IllegalStateException("Transport unavailable")) }
        val controller = createActivity()
        mainLooper.idleFor(120, TimeUnit.SECONDS)
        // The first sync and five retries over about a minute.
        verifySyncCount(6)

        powerManager.turnScreenOn(false)
        mainLooper.idle()
        powerManager.turnScreenOn(true)
        mainLooper.idle()
        verifySyncCount(7)
        // The retries start over after the wake-up.
        mainLooper.idleFor(2, TimeUnit.SECONDS)
        verifySyncCount(8)
        powerManager.turnScreenOn(false)
        mainLooper.idleFor(10, TimeUnit.SECONDS)
        verifySyncCount(8)
        controller.pause().stop().destroy()
    }

    @Test
    fun failedSyncOfOlderCheckDoesNotUseUpRetriesOfNewerOne() {
        phoneOnline = true
        val olderSync = TaskCompletionSource<Int>()
        val unavailable = Tasks.forException<Int>(IllegalStateException("Transport unavailable"))
        `when`(messageClient.sendMessage(any(), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any()))
            .thenReturn(olderSync.task, unavailable, unavailable, Tasks.forResult(0))
        val controller = createActivity()
        mainLooper.idle()
        controller.get().onDataChanged(mock(DataEventBuffer::class.java))
        mainLooper.idle()
        verifySyncCount(2)

        olderSync.setException(IllegalStateException("Transport unavailable"))
        mainLooper.idle()
        // The newer sync is still retried after 2 and 4 s.
        mainLooper.idleFor(2, TimeUnit.SECONDS)
        verifySyncCount(3)
        mainLooper.idleFor(4, TimeUnit.SECONDS)
        verifySyncCount(4)
        controller.pause().stop().destroy()
    }

    @Test
    fun failedStateAndPhoneListenerRegistrationsAreRetriedWhileResumed() {
        phoneOnline = true
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        shadowOf(activity.application).clearStartedServices()

        // The screen returns while the Data Layer is unavailable.
        val unavailable = Tasks.forException<Void>(IllegalStateException("Data Layer unavailable"))
        val registered = TaskCompletionSource<Void>().apply { setResult(null) }.task
        whenStateListenerAdded().thenReturn(unavailable, registered)
        whenPhoneListenerAdded().thenReturn(unavailable, registered)
        clearInvocations(dataClient, capabilityClient)
        controller.pause().resume()
        mainLooper.idle()
        // Without the listeners the screen does not see navigation, and does not keep the one shown before.
        assertNull(shadowOf(activity.application).nextStartedService)
        assertFalse(
            containsText(activity.window.decorView, activity.getString(R.string.wear_navigation_active_message)),
        )
        // The phone may still navigate, so the screen does not ask to start navigation either.
        assertFalse(containsText(activity.window.decorView, activity.getString(R.string.wear_no_navigation_message)))

        mainLooper.idleFor(2, TimeUnit.SECONDS)
        verify(dataClient, times(2))
            .addListener(activity, NavigationStateSource.NAVIGATION_STATE_URI, DataClient.FILTER_LITERAL)
        verify(capabilityClient, times(2)).addListener(activity, WearNavigationData.CAPABILITY_PHONE_APP)
        assertEquals(
            NavigationOngoingService::class.java.name,
            shadowOf(controller.get().application).nextStartedService?.component?.className,
        )
        controller.pause().stop().destroy()
    }

    @Test
    fun failedStateListenerRegistrationKeepsNavigationReadByPhoneListener() {
        phoneOnline = true
        whenStateListenerAdded().thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        deliverDetails(activity, "First street")
        assertTrue(containsText(activity.window.decorView, "First street"))

        // The retry fails again.
        mainLooper.idleFor(2, TimeUnit.SECONDS)
        verify(dataClient, times(2))
            .addListener(activity, NavigationStateSource.NAVIGATION_STATE_URI, DataClient.FILTER_LITERAL)
        deliverDetails(activity, "Second street")
        assertTrue(containsText(activity.window.decorView, "Second street"))
        controller.pause().stop().destroy()
    }

    @Test
    fun phoneListenerRegistrationFromPreviousResumeIsIgnored() {
        phoneOnline = true
        val firstRegistration = TaskCompletionSource<Void>()
        val registered = TaskCompletionSource<Void>().apply { setResult(null) }.task
        whenPhoneListenerAdded().thenReturn(firstRegistration.task, registered)
        val controller = createActivity()
        mainLooper.idle()
        // For example, the notification permission dialog pauses the screen.
        controller.pause().resume()
        mainLooper.idle()
        val application = shadowOf(controller.get().application)
        application.clearStartedServices()
        clearInvocations(messageClient)

        firstRegistration.setResult(null)
        mainLooper.idle()
        assertNull(application.nextStartedService)
        verify(messageClient, never())
            .sendMessage(eq("phone-id"), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())
        controller.pause().stop().destroy()
    }

    @Test
    fun pauseCancelsListenerRegistrationRetries() {
        val unavailable = Tasks.forException<Void>(IllegalStateException("Data Layer unavailable"))
        whenStateListenerAdded().thenReturn(unavailable)
        whenPhoneListenerAdded().thenReturn(unavailable)
        val controller = createActivity()
        mainLooper.idle()
        controller.pause()
        mainLooper.idleFor(2, TimeUnit.SECONDS)

        verify(dataClient, times(1)).addListener(
            any(DataClient.OnDataChangedListener::class.java),
            any(Uri::class.java),
            eq(DataClient.FILTER_LITERAL),
        )
        verify(capabilityClient, times(1)).addListener(
            any(CapabilityClient.OnCapabilityChangedListener::class.java),
            eq(WearNavigationData.CAPABILITY_PHONE_APP),
        )
        controller.stop().destroy()
    }

    private fun verifySyncCount(expected: Int) {
        verify(messageClient, times(expected))
            .sendMessage(eq("phone-id"), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())
    }
}
