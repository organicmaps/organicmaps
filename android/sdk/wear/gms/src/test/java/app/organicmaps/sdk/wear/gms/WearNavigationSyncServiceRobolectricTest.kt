package app.organicmaps.sdk.wear.gms

import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.Looper
import androidx.test.core.app.ApplicationProvider
import app.organicmaps.sdk.wear.WearBridge
import app.organicmaps.wear.protocol.WearNavigationData
import app.organicmaps.wear.protocol.WearNavigationMode
import com.google.android.gms.tasks.TaskCompletionSource
import com.google.android.gms.tasks.Tasks
import com.google.android.gms.wearable.CapabilityClient
import com.google.android.gms.wearable.DataClient
import com.google.android.gms.wearable.DataItem
import com.google.android.gms.wearable.MessageClient
import com.google.android.gms.wearable.MessageEvent
import com.google.android.gms.wearable.PutDataRequest
import kotlin.concurrent.thread
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.mockito.ArgumentCaptor
import org.mockito.Mockito.any
import org.mockito.Mockito.eq
import org.mockito.Mockito.mock
import org.mockito.Mockito.times
import org.mockito.Mockito.verify
import org.mockito.Mockito.`when`
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class WearNavigationSyncServiceRobolectricTest {
    @Test
    fun manifestRoutesWatchSyncMessagesToService() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val message =
            Intent(
                MESSAGE_RECEIVED,
                Uri.parse("wear://watch-id${WearNavigationData.PATH_NAVIGATION_SYNC}"),
            ).setPackage(context.packageName)

        val services = context.packageManager.queryIntentServices(message, 0)

        assertEquals(listOf(WearNavigationSyncService::class.java.name), services.map { it.serviceInfo.name })
        // Play services binds to the service from another process.
        assertTrue(services.single().serviceInfo.exported)
    }

    @Test
    fun syncRepublishesModeWhoseWriteFailed() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val dataClient = mock(DataClient::class.java)
        `when`(dataClient.putDataItem(any(PutDataRequest::class.java)))
            .thenReturn(Tasks.forException(IllegalStateException("Data Layer unavailable")))
            .thenReturn(Tasks.forResult(mock(DataItem::class.java)))
        val capabilityClient = mock(CapabilityClient::class.java)
        `when`(
            capabilityClient.addListener(
                any(CapabilityClient.OnCapabilityChangedListener::class.java),
                eq(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI),
            ),
        ).thenReturn(TaskCompletionSource<Void>().task)
        val publisher =
            GmsWearNavigationPublisher(context, dataClient, mock(MessageClient::class.java), capabilityClient)
        // The end of navigation fails to reach the Data Layer while the app keeps running.
        publisher.publish(WearNavigationMode.NORMAL)
        shadowOf(Looper.getMainLooper()).idle()

        WearBridge.register(publisher)
        val service = Robolectric.buildService(WearNavigationSyncService::class.java).get()
        // Listener services receive messages on a background thread.
        val message = mock(MessageEvent::class.java)
        `when`(message.sourceNodeId).thenReturn("watch-id")
        thread { service.onMessageReceived(message) }.join()
        shadowOf(Looper.getMainLooper()).idle()

        val writes = ArgumentCaptor.forClass(PutDataRequest::class.java)
        verify(dataClient, times(2)).putDataItem(writes.capture())
        assertArrayEquals(writes.allValues[0].data, writes.allValues[1].data)
    }

    private companion object {
        const val MESSAGE_RECEIVED = "com.google.android.gms.wearable.MESSAGE_RECEIVED"
    }
}
