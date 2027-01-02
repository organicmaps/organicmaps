package app.organicmaps.wear

import android.net.Uri
import android.os.Looper
import android.os.PowerManager
import android.view.View
import android.view.ViewGroup
import android.widget.TextView
import app.organicmaps.wear.protocol.WearNavigationData
import app.organicmaps.wear.protocol.WearNavigationDetails
import app.organicmaps.wear.protocol.WearNavigationMode
import app.organicmaps.wear.protocol.gms.WearNavigationDataMapCodec
import app.organicmaps.wear.protocol.gms.WearNavigationDetailsDataMapCodec
import com.google.android.gms.tasks.TaskCompletionSource
import com.google.android.gms.tasks.Tasks
import com.google.android.gms.wearable.CapabilityClient
import com.google.android.gms.wearable.CapabilityInfo
import com.google.android.gms.wearable.DataClient
import com.google.android.gms.wearable.DataItem
import com.google.android.gms.wearable.DataMap
import com.google.android.gms.wearable.MessageClient
import com.google.android.gms.wearable.MessageEvent
import com.google.android.gms.wearable.Node
import com.google.android.gms.wearable.PutDataMapRequest
import org.junit.Before
import org.mockito.Mockito.any
import org.mockito.Mockito.eq
import org.mockito.Mockito.mock
import org.mockito.Mockito.`when`
import org.robolectric.Robolectric
import org.robolectric.RuntimeEnvironment
import org.robolectric.Shadows.shadowOf

open class MainActivityTestBase {
    protected lateinit var dataClient: DataClient
    protected lateinit var messageClient: MessageClient
    protected lateinit var capabilityClient: CapabilityClient
    private lateinit var activeOwner: ActiveWearUiCapabilityOwner
    protected lateinit var reachablePhone: CapabilityInfo
    protected var phoneOnline = false
    protected var publishedMode = WearNavigationMode.NAVIGATION
    protected val mainLooper get() = shadowOf(Looper.getMainLooper())
    protected val powerManager
        get() = shadowOf(RuntimeEnvironment.getApplication().getSystemService(PowerManager::class.java))

    @Before
    fun setUp() {
        dataClient = mock(DataClient::class.java)
        messageClient = mock(MessageClient::class.java)
        capabilityClient = mock(CapabilityClient::class.java)
        stubClientTasks()
        activeOwner = ActiveWearUiCapabilityRegistry.create(capabilityClient)
    }

    protected fun createActivity() = Robolectric.buildActivity(MainActivity::class.java).apply {
        get().wearClientsFactory = {
            WearClients(dataClient, messageClient, capabilityClient, activeOwner)
        }
    }.setup()

    protected fun whenStateListenerAdded() = `when`(
        dataClient.addListener(
            any(DataClient.OnDataChangedListener::class.java),
            any(Uri::class.java),
            eq(DataClient.FILTER_LITERAL),
        ),
    )

    protected fun whenPhoneListenerAdded() = `when`(
        capabilityClient.addListener(
            any(CapabilityClient.OnCapabilityChangedListener::class.java),
            eq(WearNavigationData.CAPABILITY_PHONE_APP),
        ),
    )

    private fun stubClientTasks() {
        val successful = TaskCompletionSource<Void>().apply { setResult(null) }.task
        `when`(messageClient.addListener(any(MessageClient.OnMessageReceivedListener::class.java)))
            .thenReturn(successful)
        `when`(messageClient.removeListener(any(MessageClient.OnMessageReceivedListener::class.java)))
            .thenReturn(Tasks.forResult(true))
        `when`(messageClient.sendMessage(any(), any(), any())).thenReturn(Tasks.forResult(0))
        whenStateListenerAdded().thenReturn(successful)
        `when`(dataClient.removeListener(any(DataClient.OnDataChangedListener::class.java)))
            .thenReturn(Tasks.forResult(true))
        whenPhoneListenerAdded().thenReturn(successful)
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
        `when`(dataClient.getDataItem(any(Uri::class.java))).thenAnswer {
            Tasks.forResult(cachedNavigationMode())
        }
    }

    protected fun cachedNavigationMode(): DataItem {
        val request = PutDataMapRequest.create(WearNavigationData.PATH_NAVIGATION_STATE)
        WearNavigationDataMapCodec.encode(request.dataMap, publishedMode)
        val dataItem = mock(DataItem::class.java)
        `when`(dataItem.uri).thenReturn(request.asPutDataRequest().uri)
        `when`(dataItem.data).thenReturn(request.asPutDataRequest().data)
        `when`(dataItem.assets).thenReturn(emptyMap())
        `when`(dataItem.freeze()).thenReturn(dataItem)
        return dataItem
    }

    protected fun deliverDetails(activity: MainActivity, street: String) =
        deliverDetails(activity, WearNavigationDetails(nextStreet = street))

    protected fun deliverDetails(activity: MainActivity, details: WearNavigationDetails) {
        val data = DataMap()
        WearNavigationDetailsDataMapCodec.encode(data, details)
        val event = mock(MessageEvent::class.java)
        `when`(event.path).thenReturn(WearNavigationData.PATH_NAVIGATION_DETAILS)
        `when`(event.data).thenReturn(data.toByteArray())
        activity.onMessageReceived(event)
    }

    protected fun containsText(view: View, text: String): Boolean {
        if (view.visibility != View.VISIBLE) return false
        if (view is TextView && view.text.toString() == text) return true
        if (view is ViewGroup) {
            return (0 until view.childCount).any { containsText(view.getChildAt(it), text) }
        }
        return false
    }
}
