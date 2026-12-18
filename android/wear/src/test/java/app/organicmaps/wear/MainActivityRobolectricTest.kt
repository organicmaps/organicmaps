package app.organicmaps.wear

import android.Manifest
import android.app.NotificationManager
import android.net.Uri
import android.os.Looper
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import app.organicmaps.wear.protocol.WearNavigationData
import app.organicmaps.wear.protocol.WearNavigationDetails
import app.organicmaps.wear.protocol.WearNavigationMode
import app.organicmaps.wear.protocol.gms.WearNavigationDataMapCodec
import app.organicmaps.wear.protocol.gms.WearNavigationDetailsDataMapCodec
import com.google.android.gms.common.api.ApiException
import com.google.android.gms.common.api.Status
import com.google.android.gms.tasks.TaskCompletionSource
import com.google.android.gms.tasks.Tasks
import com.google.android.gms.wearable.CapabilityClient
import com.google.android.gms.wearable.CapabilityInfo
import com.google.android.gms.wearable.DataClient
import com.google.android.gms.wearable.DataItem
import com.google.android.gms.wearable.DataItemBuffer
import com.google.android.gms.wearable.DataMap
import com.google.android.gms.wearable.MessageClient
import com.google.android.gms.wearable.MessageEvent
import com.google.android.gms.wearable.Node
import com.google.android.gms.wearable.PutDataMapRequest
import com.google.android.gms.wearable.WearableStatusCodes
import java.util.concurrent.TimeUnit
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.Mockito.any
import org.mockito.Mockito.eq
import org.mockito.Mockito.mock
import org.mockito.Mockito.never
import org.mockito.Mockito.times
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when`
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config
import org.robolectric.annotation.LooperMode

@RunWith(RobolectricTestRunner::class)
@LooperMode(LooperMode.Mode.PAUSED)
@Config(sdk = [35])
class MainActivityRobolectricTest {
    private lateinit var dataClient: DataClient
    private lateinit var messageClient: MessageClient
    private lateinit var capabilityClient: CapabilityClient
    private lateinit var activeOwner: ActiveWearUiCapabilityOwner
    private lateinit var reachablePhone: CapabilityInfo
    private var phoneOnline = false
    private var publishedMode = WearNavigationMode.NAVIGATION
    private val mainLooper get() = shadowOf(Looper.getMainLooper())

    @Before
    fun setUp() {
        dataClient = mock(DataClient::class.java)
        messageClient = mock(MessageClient::class.java)
        capabilityClient = mock(CapabilityClient::class.java)
        stubClientTasks()
        activeOwner = ActiveWearUiCapabilityRegistry.create(capabilityClient)
    }

    private fun createActivity() = Robolectric.buildActivity(MainActivity::class.java).apply {
        get().wearClientsFactory = {
            WearClients(dataClient, messageClient, capabilityClient, activeOwner)
        }
    }.setup()

    @Test
    fun phoneCapabilityReconnectReadsCachedModeAndAllowsLiveDetails() {
        val controller = createActivity()
        val activity = controller.get()
        mainLooper.idle()
        verify(dataClient, never()).getDataItems(any(Uri::class.java), eq(DataClient.FILTER_LITERAL))

        // No DataItem event or second onResume: the phone capability alone changes.
        phoneOnline = true
        activity.onCapabilityChanged(reachablePhone)
        mainLooper.idle()
        verify(dataClient).getDataItems(any(Uri::class.java), eq(DataClient.FILTER_LITERAL))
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
        assertNull(shadowOf(activity).lastRequestedPermission)
        // Delivery starts a phone app that died during navigation, and its startup republishes the mode.
        verify(messageClient).sendMessage(eq("phone-id"), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())
        controller.pause().stop().destroy()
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
    fun noNavigationNeitherStartsOngoingServiceNorSyncsPhone() {
        phoneOnline = true
        publishedMode = WearNavigationMode.NORMAL
        val controller = createActivity()
        mainLooper.idle()

        verify(dataClient).getDataItems(any(Uri::class.java), eq(DataClient.FILTER_LITERAL))
        assertNull(shadowOf(controller.get().application).nextStartedService)
        assertNull(shadowOf(controller.get()).lastRequestedPermission)
        verify(messageClient, never()).sendMessage(any(), eq(WearNavigationData.PATH_NAVIGATION_SYNC), any())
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
        `when`(capabilityClient.removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI))
            .thenReturn(Tasks.forException(ApiException(Status(WearableStatusCodes.UNKNOWN_CAPABILITY))))

        val controller = createActivity()
        mainLooper.idle()
        controller.pause()
        mainLooper.idleFor(4L, TimeUnit.SECONDS)
        verify(capabilityClient, times(1)).removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
        controller.stop().destroy()
    }

    private fun stubClientTasks() {
        val successful = TaskCompletionSource<Void>().apply { setResult(null) }.task
        `when`(messageClient.addListener(any(MessageClient.OnMessageReceivedListener::class.java)))
            .thenReturn(successful)
        `when`(messageClient.removeListener(any(MessageClient.OnMessageReceivedListener::class.java)))
            .thenReturn(Tasks.forResult(true))
        `when`(messageClient.sendMessage(any(), any(), any())).thenReturn(Tasks.forResult(0))
        `when`(
            dataClient.addListener(
                any(DataClient.OnDataChangedListener::class.java),
                any(Uri::class.java),
                eq(DataClient.FILTER_LITERAL),
            ),
        ).thenReturn(successful)
        `when`(dataClient.removeListener(any(DataClient.OnDataChangedListener::class.java)))
            .thenReturn(Tasks.forResult(true))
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
        `when`(capabilityClient.addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI))
            .thenReturn(successful)
        `when`(capabilityClient.removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI))
            .thenReturn(successful)

        val phone = mock(Node::class.java)
        `when`(phone.id).thenReturn("phone-id")
        `when`(phone.isNearby).thenReturn(true)
        reachablePhone = mock(CapabilityInfo::class.java)
        `when`(reachablePhone.name).thenReturn(WearNavigationData.CAPABILITY_PHONE_APP)
        `when`(reachablePhone.nodes).thenReturn(setOf(phone))
        val unreachable = mock(CapabilityInfo::class.java)
        `when`(unreachable.nodes).thenReturn(emptySet())
        `when`(
            capabilityClient.getCapability(
                WearNavigationData.CAPABILITY_PHONE_APP,
                CapabilityClient.FILTER_REACHABLE,
            ),
        ).thenAnswer {
            Tasks.forResult(if (phoneOnline) reachablePhone else unreachable)
        }
        `when`(dataClient.getDataItems(any(Uri::class.java), eq(DataClient.FILTER_LITERAL))).thenAnswer {
            Tasks.forResult(cachedNavigationMode())
        }
    }

    private fun cachedNavigationMode(): DataItemBuffer {
        val request = PutDataMapRequest.create(WearNavigationData.PATH_NAVIGATION_STATE)
        WearNavigationDataMapCodec.encode(request.dataMap, publishedMode)
        val dataItem = mock(DataItem::class.java)
        `when`(dataItem.uri).thenReturn(request.asPutDataRequest().uri)
        `when`(dataItem.data).thenReturn(request.asPutDataRequest().data)
        `when`(dataItem.assets).thenReturn(emptyMap())
        `when`(dataItem.freeze()).thenReturn(dataItem)
        val buffer = mock(DataItemBuffer::class.java)
        `when`(buffer.count).thenReturn(1)
        `when`(buffer[0]).thenReturn(dataItem)
        return buffer
    }

    private fun deliverDetails(activity: MainActivity, street: String) {
        val data = DataMap()
        WearNavigationDetailsDataMapCodec.encode(data, WearNavigationDetails(nextStreet = street))
        val event = mock(MessageEvent::class.java)
        `when`(event.path).thenReturn(WearNavigationData.PATH_NAVIGATION_DETAILS)
        `when`(event.data).thenReturn(data.toByteArray())
        activity.onMessageReceived(event)
    }

    private fun containsText(view: View, text: String): Boolean {
        if (view is TextView && view.text.toString() == text) return true
        if (view is ViewGroup) {
            return (0 until view.childCount).any { containsText(view.getChildAt(it), text) }
        }
        return false
    }
}
