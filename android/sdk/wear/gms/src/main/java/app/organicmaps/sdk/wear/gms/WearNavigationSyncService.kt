package app.organicmaps.sdk.wear.gms

import android.os.Handler
import android.os.Looper
import app.organicmaps.sdk.wear.WearBridge
import com.google.android.gms.wearable.MessageEvent
import com.google.android.gms.wearable.WearableListenerService

/**
 * Receives the sync messages that the watch sends while it shows navigation, and publishes the latest
 * navigation mode again, in case its write failed. If the app died during navigation, delivering the
 * message starts the process, and the app publishes the current mode at startup.
 */
class WearNavigationSyncService : WearableListenerService() {
    override fun onMessageReceived(messageEvent: MessageEvent) {
        // Listener services receive messages on a background thread.
        Handler(Looper.getMainLooper()).post { WearBridge.republishMode() }
    }
}
