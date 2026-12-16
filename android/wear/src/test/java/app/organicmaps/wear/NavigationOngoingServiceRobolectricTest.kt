package app.organicmaps.wear

import android.app.AlarmManager
import android.app.ForegroundServiceStartNotAllowedException
import android.app.NotificationChannel
import android.app.NotificationManager
import android.content.ComponentName
import android.content.Context
import android.content.ContextWrapper
import android.content.Intent
import android.net.Uri
import android.os.Looper
import androidx.test.core.app.ApplicationProvider
import androidx.wear.ongoing.OngoingActivity
import app.organicmaps.wear.protocol.WearNavigationData
import app.organicmaps.wear.protocol.WearNavigationMode
import app.organicmaps.wear.protocol.gms.WearNavigationDataMapCodec
import com.google.android.gms.common.api.ApiException
import com.google.android.gms.common.api.CommonStatusCodes
import com.google.android.gms.common.api.Status
import com.google.android.gms.tasks.Task
import com.google.android.gms.tasks.TaskCompletionSource
import com.google.android.gms.tasks.Tasks
import com.google.android.gms.wearable.CapabilityClient
import com.google.android.gms.wearable.CapabilityInfo
import com.google.android.gms.wearable.DataClient
import com.google.android.gms.wearable.DataEventBuffer
import com.google.android.gms.wearable.DataItem
import com.google.android.gms.wearable.Node
import com.google.android.gms.wearable.PutDataMapRequest
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertThrows
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.Mockito.any
import org.mockito.Mockito.clearInvocations
import org.mockito.Mockito.eq
import org.mockito.Mockito.mock
import org.mockito.Mockito.mockingDetails
import org.mockito.Mockito.never
import org.mockito.Mockito.times
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when`
import org.mockito.stubbing.OngoingStubbing
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.android.controller.ServiceController
import org.robolectric.annotation.Config
import org.robolectric.annotation.LooperMode
import org.robolectric.shadows.ShadowAlarmManager

@RunWith(RobolectricTestRunner::class)
@LooperMode(LooperMode.Mode.PAUSED)
@Config(sdk = [35])
class NavigationOngoingServiceRobolectricTest {
    private lateinit var dataClient: DataClient
    private lateinit var capabilityClient: CapabilityClient
    private var publishedMode: WearNavigationMode? = WearNavigationMode.NAVIGATION
    private var heldStateRead: TaskCompletionSource<DataItem?>? = null
    private var phoneReachable = true
    private lateinit var phone: Node
    private val mainLooper get() = shadowOf(Looper.getMainLooper())
    private val context get() = ApplicationProvider.getApplicationContext<Context>()
    private val alarms get() = shadowOf(context.getSystemService(AlarmManager::class.java))

    @Before
    fun setUp() {
        // Fires alarms as the looper clock advances.
        ShadowAlarmManager.setAutoSchedule(true)
        dataClient = mock(DataClient::class.java)
        capabilityClient = mock(CapabilityClient::class.java)
        stubClientTasks()
    }

    private fun createService(): ServiceController<NavigationOngoingService> = Robolectric
        .buildService(NavigationOngoingService::class.java)
        .apply {
            get().dataClientFactory = { dataClient }
            get().capabilityClientFactory = { capabilityClient }
        }
        .create()

    private fun startService(): ServiceController<NavigationOngoingService> = createService().startCommand(0, 1)

    @Test
    fun runsInForegroundWithOngoingActivity() {
        val controller = startService()
        mainLooper.idle()

        val service = shadowOf(controller.get())
        assertNotNull(service.lastForegroundNotification)
        assertEquals(context.getString(R.string.wear_navigation_active_message), ongoingStatus())
        val openIntent = shadowOf(service.lastForegroundNotification.contentIntent).savedIntent
        assertEquals(MainActivity::class.java.name, openIntent.component?.className)
        assertFalse(service.isStoppedBySelf)

        controller.destroy()
        mainLooper.idle()
        verify(dataClient).removeListener(controller.get())
        verify(capabilityClient).removeListener(controller.get(), WearNavigationData.CAPABILITY_PHONE_APP)
    }

    @Test
    fun stopsWhenPhoneEndsNavigation() {
        val controller = startService()
        mainLooper.idle()
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)

        publishedMode = WearNavigationMode.NORMAL
        controller.get().onDataChanged(changedState())
        mainLooper.idle()

        assertTrue(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun navigationLeftByAnotherNodeDoesNotKeepService() {
        `when`(dataClient.getDataItem(any(Uri::class.java))).thenAnswer { invocation ->
            // Only the previously paired phone has a state item left.
            val companion = invocation.getArgument<Uri>(0).authority == phone.id
            Tasks.forResult(if (companion) null else stateItem(WearNavigationMode.NAVIGATION))
        }
        val controller = startService()
        mainLooper.idle()

        // Like the screen, the service follows only the companion phone.
        assertTrue(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun stopsWhenNavigationEndedBeforeStartWasDelivered() {
        val controller = startService()
        mainLooper.idle()

        publishedMode = WearNavigationMode.NORMAL
        controller.startCommand(0, 2)
        mainLooper.idle()

        assertEquals(2, shadowOf(controller.get()).stopSelfId)
        controller.destroy()
    }

    @Test
    fun failedStateReadIsRetriedWithoutStoppingService() {
        val controller = startService()
        mainLooper.idle()

        val failedRead = TaskCompletionSource<DataItem?>()
        heldStateRead = failedRead
        publishedMode = WearNavigationMode.NORMAL
        controller.get().onDataChanged(changedState())
        // A failed read says nothing about navigation, so it must not end it.
        failedRead.setException(RuntimeException("Data Layer unavailable"))
        mainLooper.idle()
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)

        // The phone publishes no further change, so only the retry sees that navigation has ended.
        mainLooper.idleFor(2, TimeUnit.SECONDS)
        assertTrue(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun failedPhoneLookupIsRetried() {
        val controller = startService()
        mainLooper.idle()

        `when`(
            capabilityClient.getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE),
        ).thenReturn(Tasks.forException(RuntimeException("Data Layer unavailable")))
            .thenAnswer { Tasks.forResult(phoneCapability()) }
        publishedMode = WearNavigationMode.NORMAL
        controller.get().onDataChanged(changedState())
        mainLooper.idle()
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)

        mainLooper.idleFor(2, TimeUnit.SECONDS)
        assertTrue(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun registrationsCompletedAfterDestroyRemoveListeners() {
        val dataRegistration = holdDataRegistration()
        val phoneRegistration = holdPhoneRegistration()
        val controller = startService()
        mainLooper.idle()
        controller.destroy()

        dataRegistration.setResult(null)
        phoneRegistration.setResult(null)
        mainLooper.idle()

        // The removal in onDestroy() may run before the registration completes, so it is repeated.
        verify(dataClient, times(2)).removeListener(controller.get())
        verify(capabilityClient, times(2)).removeListener(controller.get(), WearNavigationData.CAPABILITY_PHONE_APP)
        // Only the start reads the state and checks the phone; the late registrations do not.
        verify(dataClient).getDataItem(any(Uri::class.java))
        verify(capabilityClient).getCapability(
            WearNavigationData.CAPABILITY_PHONE_APP,
            CapabilityClient.FILTER_REACHABLE,
        )
    }

    @Test
    fun changesBeforeRegistrationAreNoticedOnceRegistered() {
        val dataRegistration = holdDataRegistration()
        val phoneRegistration = holdPhoneRegistration()
        val controller = startService()
        mainLooper.idle()

        // No listener reports these changes yet.
        phoneReachable = false
        phoneRegistration.setResult(null)
        mainLooper.idle()
        assertNotNull(alarms.peekNextScheduledAlarm())

        phoneReachable = true
        publishedMode = WearNavigationMode.NORMAL
        dataRegistration.setResult(null)
        mainLooper.idle()
        assertTrue(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun staleReadCannotStopNewerStart() {
        val controller = startService()
        mainLooper.idle()

        val staleRead = TaskCompletionSource<DataItem?>()
        heldStateRead = staleRead
        controller.get().onDataChanged(changedState())
        mainLooper.idle()
        controller.startCommand(0, 2)
        mainLooper.idle()

        publishedMode = WearNavigationMode.NORMAL
        staleRead.setResult(publishedState())
        mainLooper.idle()

        assertFalse(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun phoneLossTimerCountsWatchSleepAndEndsWithService() {
        phoneReachable = false
        val controller = startService()
        mainLooper.idle()

        // Elapsed realtime includes deep sleep, and outside Doze the wakeup alarm removes the icon while the screen
        // is off.
        assertEquals(AlarmManager.ELAPSED_REALTIME_WAKEUP, alarms.peekNextScheduledAlarm()?.type)
        controller.destroy()
        assertNull(alarms.peekNextScheduledAlarm())
    }

    @Test
    fun phoneReturnBeforeLossAlarmKeepsServiceWithoutLookup() {
        val controller = startService()
        mainLooper.idle()

        setPhoneReachable(controller.get(), false)
        val lossAlarm = checkNotNull(alarms.peekNextScheduledAlarm()?.onAlarmListener)
        mainLooper.idleFor(59, TimeUnit.SECONDS)
        clearInvocations(capabilityClient)
        // A lookup could complete only after the alarm, so the return is applied from the callback.
        setPhoneReachable(controller.get(), true)
        verify(capabilityClient, never())
            .getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE)
        assertNull(alarms.peekNextScheduledAlarm())

        // AlarmManager.cancel() cannot recall an alarm that has already fired and waits for the handler.
        lossAlarm.onAlarm()
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun phoneLossStartsTimerWithoutLookup() {
        val controller = startService()
        mainLooper.idle()
        clearInvocations(capabilityClient)

        // A lookup could fail or complete only after the alarm, so the loss is applied from the callback.
        setPhoneReachable(controller.get(), false)
        mainLooper.idleFor(60, TimeUnit.SECONDS)

        verify(capabilityClient, never())
            .getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE)
        assertTrue(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun startFromScreenRestartsPhoneLossCheck() {
        val controller = startService()
        mainLooper.idle()

        setPhoneReachable(controller.get(), false)
        mainLooper.idleFor(59, TimeUnit.SECONDS)
        // The screen saw the phone again before the service received the capability change.
        phoneReachable = true
        controller.startCommand(0, 2)
        mainLooper.idleFor(60, TimeUnit.SECONDS)
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)

        // The phone is lost again before the next start is delivered: the start's own check notices it.
        phoneReachable = false
        controller.startCommand(0, 3)
        mainLooper.idleFor(59, TimeUnit.SECONDS)
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)
        mainLooper.idleFor(1, TimeUnit.SECONDS)
        assertEquals(3, shadowOf(controller.get()).stopSelfId)
        controller.destroy()
    }

    @Test
    fun startFromScreenDropsPhoneLossTimerBeforeItsCheckCompletes() {
        val controller = startService()
        mainLooper.idle()

        setPhoneReachable(controller.get(), false)
        mainLooper.idleFor(59, TimeUnit.SECONDS)
        // The start's own check could fail, or complete only after the alarm.
        `when`(
            capabilityClient.getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE),
        ).thenReturn(TaskCompletionSource<CapabilityInfo>().task)
        controller.startCommand(0, 2)
        mainLooper.idleFor(60, TimeUnit.SECONDS)
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun phoneFoundStillLostDoesNotRestartLossTimer() {
        val controller = startService()
        mainLooper.idle()

        setPhoneReachable(controller.get(), false)
        mainLooper.idleFor(59, TimeUnit.SECONDS)
        // A state change checks the phone again.
        controller.get().onDataChanged(changedState())
        mainLooper.idleFor(1, TimeUnit.SECONDS)
        assertTrue(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun outOfOrderPhoneCheckCannotMarkReachablePhoneLost() {
        val controller = startService()
        mainLooper.idle()

        // A check started while the phone was briefly lost completes after the phone came back.
        val staleCheck = TaskCompletionSource<CapabilityInfo>()
        `when`(
            capabilityClient.getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE),
        ).thenReturn(staleCheck.task).thenAnswer { Tasks.forResult(phoneCapability()) }
        setPhoneReachable(controller.get(), false)
        controller.get().onDataChanged(changedState())
        val lostCapability = phoneCapability()
        setPhoneReachable(controller.get(), true)
        staleCheck.setResult(lostCapability)
        mainLooper.idleFor(120, TimeUnit.SECONDS)

        assertFalse(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun outOfOrderPhoneCheckCannotKeepLostPhone() {
        val controller = startService()
        mainLooper.idle()

        // The check of a start saw the phone but completes after the check of a later phone loss.
        val staleCheck = TaskCompletionSource<CapabilityInfo>()
        `when`(
            capabilityClient.getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE),
        ).thenReturn(staleCheck.task).thenAnswer { Tasks.forResult(phoneCapability()) }
        controller.startCommand(0, 2)
        val reachableBeforeLoss = phoneCapability()
        setPhoneReachable(controller.get(), false)
        staleCheck.setResult(reachableBeforeLoss)
        mainLooper.idleFor(120, TimeUnit.SECONDS)

        assertTrue(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun firstLossAlarmCannotStopStartAfterSecondLoss() {
        val controller = startService()
        mainLooper.idle()

        setPhoneReachable(controller.get(), false)
        val firstLossAlarm = checkNotNull(alarms.peekNextScheduledAlarm()?.onAlarmListener)
        setPhoneReachable(controller.get(), true)
        controller.startCommand(0, 2)
        mainLooper.idle()
        setPhoneReachable(controller.get(), false)
        // The first loss's alarm fired before the reconnect but runs only now.
        firstLossAlarm.onAlarm()
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)

        mainLooper.idleFor(60, TimeUnit.SECONDS)
        assertEquals(2, shadowOf(controller.get()).stopSelfId)
        controller.destroy()
    }

    @Test
    fun unavailableDataLayerStopsServiceAfterAboutAMinute() {
        `when`(
            dataClient.addListener(
                any(DataClient.OnDataChangedListener::class.java),
                any(Uri::class.java),
                eq(DataClient.FILTER_LITERAL),
            ),
        ).thenReturn(apiNotConnected())
        `when`(
            capabilityClient.addListener(
                any(CapabilityClient.OnCapabilityChangedListener::class.java),
                eq(WearNavigationData.CAPABILITY_PHONE_APP),
            ),
        ).thenReturn(apiNotConnected())
        `when`(
            capabilityClient.getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE),
        ).thenReturn(apiNotConnected())
        val controller = startService()

        // The service sees neither a lost phone nor the end of navigation, so it gives up like after a phone loss.
        mainLooper.idleFor(61, TimeUnit.SECONDS)
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)
        mainLooper.idleFor(1, TimeUnit.SECONDS)
        assertTrue(shadowOf(controller.get()).isStoppedBySelf)
        // The phone checks back off 2, 4, 8, 16 and 32 s. The start repeats the first registration retry, so the
        // registrations are one step behind.
        verify(capabilityClient, times(6)).addListener(controller.get(), WearNavigationData.CAPABILITY_PHONE_APP)
        verify(dataClient, times(6))
            .addListener(
                any(DataClient.OnDataChangedListener::class.java),
                any(Uri::class.java),
                eq(DataClient.FILTER_LITERAL),
            )
        controller.destroy()
    }

    @Test
    fun successfulCheckRestartsRetryCount() {
        val controller = startService()
        mainLooper.idle()

        val unavailable = apiNotConnected<CapabilityInfo>()
        `when`(
            capabilityClient.getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE),
        ).thenReturn(unavailable, unavailable)
            .thenAnswer { Tasks.forResult(phoneCapability()) }
            .thenReturn(unavailable)
        controller.get().onDataChanged(changedState())
        // Fails at 0 and 2 s, then the check at 6 s succeeds.
        mainLooper.idleFor(6, TimeUnit.SECONDS)
        controller.get().onDataChanged(changedState())
        mainLooper.idleFor(61, TimeUnit.SECONDS)
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)
        mainLooper.idleFor(1, TimeUnit.SECONDS)
        assertTrue(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    @Test
    fun newStartRestartsRetryCount() {
        val controller = startService()
        mainLooper.idle()
        failChecksUntilLastRetryIsScheduled(controller.get())

        controller.startCommand(0, 2)
        mainLooper.idleFor(61, TimeUnit.SECONDS)
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)
        mainLooper.idleFor(1, TimeUnit.SECONDS)
        assertEquals(2, shadowOf(controller.get()).stopSelfId)
        controller.destroy()
    }

    @Test
    fun checkThatFindsNoPhoneRestartsRetryCount() {
        val controller = startService()
        mainLooper.idle()
        failChecksUntilLastRetryIsScheduled(controller.get())

        // Reported by the callback, so the Data Layer is available again.
        setPhoneReachable(controller.get(), false)
        controller.get().onDataChanged(changedState())
        mainLooper.idle()
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)
        controller.destroy()
    }

    private fun failChecksUntilLastRetryIsScheduled(service: NavigationOngoingService) {
        `when`(
            capabilityClient.getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE),
        ).thenReturn(apiNotConnected())
        service.onDataChanged(changedState())
        // Fails at 0, 2, 6, 14 and 30 s.
        mainLooper.idleFor(40, TimeUnit.SECONDS)
    }

    @Test
    fun alarmFiredBeforeDestroyStillRuns() {
        val controller = startService()
        mainLooper.idle()
        setPhoneReachable(controller.get(), false)
        val alarm = checkNotNull(alarms.peekNextScheduledAlarm())
        val listener = checkNotNull(alarm.onAlarmListener)

        // Android posts a fired alarm to the given handler and reports its completion once the listener returns.
        var completed = false
        checkNotNull(alarm.handler).post {
            listener.onAlarm()
            completed = true
        }
        controller.destroy()
        mainLooper.idle()

        assertTrue(completed)
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)
    }

    @Test
    fun blockedNavigationChannelSkipsStart() {
        context.getSystemService(NotificationManager::class.java).createNotificationChannel(
            NotificationChannel(NavigationOngoingService.CHANNEL_ID, "Navigation", NotificationManager.IMPORTANCE_NONE),
        )

        NavigationOngoingService.start(context)

        assertNull(shadowOf(RuntimeEnvironment.getApplication()).nextStartedService)
    }

    @Test
    fun refusedForegroundServiceStartDoesNotThrow() {
        NavigationOngoingService.start(refusingContext(ForegroundServiceStartNotAllowedException("In the background")))
        NavigationOngoingService.start(refusingContext(SecurityException("Foreground not allowed as per app op")))

        assertThrows(IllegalStateException::class.java) {
            NavigationOngoingService.start(refusingContext(IllegalStateException("Configuration error")))
        }
    }

    @Test
    fun refusedForegroundPromotionStopsItsStart() {
        val controller = createService()
        shadowOf(controller.get()).setThrowInStartForeground(
            ForegroundServiceStartNotAllowedException("In the background"),
        )

        controller.startCommand(0, 1)
        mainLooper.idle()

        assertEquals(1, shadowOf(controller.get()).stopSelfId)
        controller.destroy()
    }

    @Test
    fun lateDataListenerFailureDoesNotStopNewerStart() {
        assertLateRegistrationFailureDoesNotStopNewerStart(::whenDataListenerAdded, ::verifyDataListenerAdded)
    }

    @Test
    fun latePhoneListenerFailureDoesNotStopNewerStart() {
        assertLateRegistrationFailureDoesNotStopNewerStart(::whenPhoneListenerAdded, ::verifyPhoneListenerAdded)
    }

    @Test
    fun queuedStartRepeatsDataListenerOutOfRetries() {
        assertQueuedStartRepeatsRegistrationOutOfRetries(::whenDataListenerAdded, ::verifyDataListenerAdded)
    }

    @Test
    fun queuedStartRepeatsPhoneListenerOutOfRetries() {
        assertQueuedStartRepeatsRegistrationOutOfRetries(::whenPhoneListenerAdded, ::verifyPhoneListenerAdded)
    }

    private fun verifyDataListenerAdded(count: Int) {
        verify(dataClient, times(count)).addListener(
            any(DataClient.OnDataChangedListener::class.java),
            any(Uri::class.java),
            eq(DataClient.FILTER_LITERAL),
        )
    }

    private fun verifyPhoneListenerAdded(count: Int) {
        verify(capabilityClient, times(count)).addListener(
            any(CapabilityClient.OnCapabilityChangedListener::class.java),
            eq(WearNavigationData.CAPABILITY_PHONE_APP),
        )
    }

    private fun assertQueuedStartRepeatsRegistrationOutOfRetries(
        whenListenerAdded: () -> OngoingStubbing<Task<Void>>,
        verifyListenerAdded: (Int) -> Unit,
    ) {
        whenListenerAdded().thenReturn(apiNotConnected())
        val controller = startService()
        // The start repeats the first retry, so the delays are 2, 2, 4, 8, 16 and 32 s.
        mainLooper.idleFor(64, TimeUnit.SECONDS)
        verifyListenerAdded(7)
        assertEquals(1, shadowOf(controller.get()).stopSelfId)

        // Android ignores that stop when a newer start is already queued, and delivers the start to this service.
        whenListenerAdded().thenReturn(TaskCompletionSource<Void>().apply { setResult(null) }.task)
        controller.startCommand(0, 2)
        mainLooper.idle()
        verifyListenerAdded(8)
        publishedMode = WearNavigationMode.NORMAL
        controller.get().onDataChanged(changedState())
        mainLooper.idle()
        assertEquals(2, shadowOf(controller.get()).stopSelfId)
        controller.destroy()
    }

    private fun assertLateRegistrationFailureDoesNotStopNewerStart(
        whenListenerAdded: () -> OngoingStubbing<Task<Void>>,
        verifyListenerAdded: (Int) -> Unit,
    ) {
        val unavailable = apiNotConnected<Void>()
        val lateRegistration = TaskCompletionSource<Void>()
        val registered = TaskCompletionSource<Void>().apply { setResult(null) }.task
        whenListenerAdded().thenReturn(
            unavailable,
            unavailable,
            unavailable,
            unavailable,
            unavailable,
            lateRegistration.task,
            registered,
        )
        val controller = startService()
        // The start repeats the first retry, so the delays are 2, 2, 4, 8 and 16 s. The last registration stays
        // in flight.
        mainLooper.idleFor(62, TimeUnit.SECONDS)
        verifyListenerAdded(6)
        val readsBeforeStart = stateReadCount()

        controller.startCommand(0, 2)
        mainLooper.idle()
        assertEquals(readsBeforeStart + 1, stateReadCount())
        lateRegistration.setException(ApiException(Status(CommonStatusCodes.API_NOT_CONNECTED)))
        mainLooper.idle()
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)

        mainLooper.idleFor(2, TimeUnit.SECONDS)
        verifyListenerAdded(7)
        assertFalse(shadowOf(controller.get()).isStoppedBySelf)
        publishedMode = WearNavigationMode.NORMAL
        controller.get().onDataChanged(changedState())
        mainLooper.idle()
        assertEquals(2, shadowOf(controller.get()).stopSelfId)
        controller.destroy()
    }

    private fun stateReadCount() = mockingDetails(dataClient).invocations.count { it.method.name == "getDataItem" }

    private fun whenDataListenerAdded() = `when`(
        dataClient.addListener(
            any(DataClient.OnDataChangedListener::class.java),
            any(Uri::class.java),
            eq(DataClient.FILTER_LITERAL),
        ),
    )

    private fun whenPhoneListenerAdded() = `when`(
        capabilityClient.addListener(
            any(CapabilityClient.OnCapabilityChangedListener::class.java),
            eq(WearNavigationData.CAPABILITY_PHONE_APP),
        ),
    )

    private fun refusingContext(refusal: RuntimeException) = object : ContextWrapper(context) {
        override fun startForegroundService(service: Intent): ComponentName? = throw refusal
    }

    private fun holdDataRegistration() = TaskCompletionSource<Void>().also {
        whenDataListenerAdded().thenReturn(it.task)
    }

    private fun holdPhoneRegistration() = TaskCompletionSource<Void>().also {
        whenPhoneListenerAdded().thenReturn(it.task)
    }

    private fun <T> apiNotConnected(): Task<T> =
        Tasks.forException(ApiException(Status(CommonStatusCodes.API_NOT_CONNECTED)))

    private fun setPhoneReachable(service: NavigationOngoingService, reachable: Boolean) {
        phoneReachable = reachable
        service.onCapabilityChanged(phoneCapability())
        mainLooper.idle()
    }

    private fun phoneCapability(): CapabilityInfo {
        val capability = mock(CapabilityInfo::class.java)
        `when`(capability.name).thenReturn(WearNavigationData.CAPABILITY_PHONE_APP)
        `when`(capability.nodes).thenReturn(if (phoneReachable) setOf(phone) else emptySet())
        return capability
    }

    private fun ongoingStatus(): String {
        val ongoingActivity = OngoingActivity.recoverOngoingActivity(context)
        assertNotNull(ongoingActivity)
        return ongoingActivity!!.status!!.getText(context, 0L).toString()
    }

    private fun stubClientTasks() {
        phone = mock(Node::class.java)
        `when`(phone.id).thenReturn("phone-id")
        `when`(phone.isNearby).thenReturn(true)
        val successful = TaskCompletionSource<Void>().apply { setResult(null) }.task
        `when`(
            dataClient.addListener(
                any(DataClient.OnDataChangedListener::class.java),
                any(Uri::class.java),
                eq(DataClient.FILTER_LITERAL),
            ),
        ).thenReturn(successful)
        `when`(dataClient.removeListener(any(DataClient.OnDataChangedListener::class.java)))
            .thenReturn(Tasks.forResult(true))
        `when`(dataClient.getDataItem(any(Uri::class.java))).thenAnswer { nextStateRead() }
        `when`(
            capabilityClient.addListener(
                any(CapabilityClient.OnCapabilityChangedListener::class.java),
                eq(WearNavigationData.CAPABILITY_PHONE_APP),
            ),
        ).thenReturn(successful)
        `when`(
            capabilityClient.removeListener(
                any(CapabilityClient.OnCapabilityChangedListener::class.java),
                eq(WearNavigationData.CAPABILITY_PHONE_APP),
            ),
        ).thenReturn(Tasks.forResult(true))
        `when`(
            capabilityClient.getCapability(
                WearNavigationData.CAPABILITY_PHONE_APP,
                CapabilityClient.FILTER_REACHABLE,
            ),
        ).thenAnswer { Tasks.forResult(phoneCapability()) }
    }

    private fun nextStateRead(): Task<DataItem?> {
        val held = heldStateRead ?: return Tasks.forResult(publishedState())
        heldStateRead = null
        return held.task
    }

    private fun publishedState(): DataItem? = publishedMode?.let(::stateItem)

    private fun stateItem(mode: WearNavigationMode): DataItem {
        val request = PutDataMapRequest.create(WearNavigationData.PATH_NAVIGATION_STATE)
        WearNavigationDataMapCodec.encode(request.dataMap, mode)
        val dataItem = mock(DataItem::class.java)
        `when`(dataItem.uri).thenReturn(request.asPutDataRequest().uri)
        `when`(dataItem.data).thenReturn(request.asPutDataRequest().data)
        `when`(dataItem.assets).thenReturn(emptyMap())
        `when`(dataItem.freeze()).thenReturn(dataItem)
        return dataItem
    }

    private fun changedState(): DataEventBuffer = mock(DataEventBuffer::class.java)
}
