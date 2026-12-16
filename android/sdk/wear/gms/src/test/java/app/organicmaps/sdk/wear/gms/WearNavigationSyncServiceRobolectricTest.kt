package app.organicmaps.sdk.wear.gms

import android.content.Context
import android.content.Intent
import android.net.Uri
import androidx.test.core.app.ApplicationProvider
import app.organicmaps.wear.protocol.WearNavigationData
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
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
    }

    private companion object {
        const val MESSAGE_RECEIVED = "com.google.android.gms.wearable.MESSAGE_RECEIVED"
    }
}
