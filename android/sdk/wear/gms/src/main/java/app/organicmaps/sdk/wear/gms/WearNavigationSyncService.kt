package app.organicmaps.sdk.wear.gms

import com.google.android.gms.wearable.WearableListenerService

/**
 * Receives the watch's navigation sync messages. It has nothing to handle: if the app died during
 * navigation, delivering a message starts the process, and the app publishes the current navigation
 * mode at startup. Otherwise the published mode is already current.
 */
class WearNavigationSyncService : WearableListenerService()
