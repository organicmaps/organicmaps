package app.organicmaps.wear

import android.annotation.SuppressLint
import android.app.AlarmManager
import android.app.Notification
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Handler
import android.os.IBinder
import android.os.Looper
import android.os.SystemClock
import android.util.Log
import androidx.core.app.NotificationChannelCompat
import androidx.core.app.NotificationCompat
import androidx.core.app.NotificationManagerCompat
import androidx.core.app.ServiceCompat
import androidx.wear.ongoing.OngoingActivity
import app.organicmaps.branding.R as BrandingR
import app.organicmaps.wear.protocol.WearNavigationData
import app.organicmaps.wear.protocol.WearNavigationMode
import com.google.android.gms.wearable.CapabilityClient
import com.google.android.gms.wearable.CapabilityInfo
import com.google.android.gms.wearable.DataClient
import com.google.android.gms.wearable.DataEventBuffer
import com.google.android.gms.wearable.Node
import com.google.android.gms.wearable.Wearable

/**
 * While the phone navigates, shows the Organic Maps icon on the watch face and, on Wear OS 5+, keeps
 * the watch returning to Organic Maps instead of the watch face.
 * It does not receive navigation details, so the phone sends no details while the screen is off:
 * the screen advertises itself when it resumes, and the phone then sends the latest details at once.
 * The screen starts the service. It stops when the phone publishes that navigation has ended, or
 * when the phone stays unreachable: a phone that is switched off or out of range during navigation
 * never publishes the end. All callbacks run on the main thread.
 */
class NavigationOngoingService :
    Service(),
    DataClient.OnDataChangedListener,
    CapabilityClient.OnCapabilityChangedListener {
    // Default to real Play services; tests configure the instance before onCreate().
    internal var dataClientFactory: (Context) -> DataClient = { context -> Wearable.getDataClient(context) }
    internal var capabilityClientFactory: (Context) -> CapabilityClient =
        { context -> Wearable.getCapabilityClient(context) }

    private lateinit var dataClient: DataClient
    private lateinit var capabilityClient: CapabilityClient
    private lateinit var notification: Notification
    private lateinit var alarmManager: AlarmManager
    private val handler = Handler(Looper.getMainLooper())
    private var destroyed = false
    private var lastStartId = 0
    private var refreshGeneration = 0

    // The screen starts the service only after it found the phone reachable.
    private var phoneReachable = true

    private val dataListenerRetryRunnable = Runnable { registerDataListener() }
    private val phoneListenerRetryRunnable = Runnable { registerPhoneListener() }
    private val phoneLostListener = AlarmManager.OnAlarmListener {
        // cancel() cannot recall an alarm that has already fired, so the phone may be back by now.
        if (!phoneReachable) {
            Log.i(TAG, "The phone stays unreachable, stopping")
            stopSelf(lastStartId)
        }
    }

    override fun onCreate() {
        super.onCreate()
        dataClient = dataClientFactory(this)
        capabilityClient = capabilityClientFactory(this)
        alarmManager = getSystemService(AlarmManager::class.java)

        NotificationManagerCompat.from(this).createNotificationChannel(
            NotificationChannelCompat
                .Builder(CHANNEL_ID, NotificationManagerCompat.IMPORTANCE_LOW)
                .setName(getString(R.string.prefs_group_route))
                .build(),
        )

        // Brings the existing task to the front and reuses its screen instead of stacking a new one.
        val openIntent = Intent(this, MainActivity::class.java).addFlags(Intent.FLAG_ACTIVITY_SINGLE_TOP)
        val touchIntent = PendingIntent.getActivity(this, 0, openIntent, PendingIntent.FLAG_IMMUTABLE)

        val notificationBuilder =
            NotificationCompat
                .Builder(this, CHANNEL_ID)
                .setSmallIcon(BrandingR.drawable.ic_splash)
                .setContentTitle(getString(R.string.app_name))
                .setContentText(getString(R.string.wear_navigation_active_message))
                .setContentIntent(touchIntent)
                .setCategory(NotificationCompat.CATEGORY_NAVIGATION)
                .setOngoing(true)
                .setOnlyAlertOnce(true)
                .setShowWhen(false)

        // The Ongoing Activity takes its icon, touch intent and status from the notification.
        OngoingActivity.Builder(this, NOTIFICATION_ID, notificationBuilder).build().apply(this)
        notification = notificationBuilder.build()

        registerDataListener()
        registerPhoneListener()
    }

    // ServiceCompat drops the API 34 type on older versions.
    @SuppressLint("InlinedApi")
    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        lastStartId = startId
        // Every startForegroundService() call must be followed by startForeground().
        ServiceCompat.startForeground(
            this,
            NOTIFICATION_ID,
            notification,
            ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE,
        )
        // The screen has just seen the phone, so a pending loss timer must not stop this start. Check
        // again in case the phone was lost or navigation ended before this start was delivered.
        updatePhoneReachability(true)
        refresh()
        return START_NOT_STICKY
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onDestroy() {
        destroyed = true
        // The handler also drops an alarm that has already fired but not yet run.
        alarmManager.cancel(phoneLostListener)
        handler.removeCallbacksAndMessages(null)
        dataClient
            .removeListener(this)
            .addOnFailureListener { exception ->
                Log.w(TAG, "Failed to stop navigation state listener", exception)
            }
        capabilityClient
            .removeListener(this, WearNavigationData.CAPABILITY_PHONE_APP)
            .addOnFailureListener { exception ->
                Log.w(TAG, "Failed to stop phone capability listener", exception)
            }
        super.onDestroy()
    }

    override fun onDataChanged(dataEvents: DataEventBuffer) {
        if (!destroyed && NavigationStateSource.requiresRefresh(dataEvents)) refresh()
    }

    override fun onCapabilityChanged(capability: CapabilityInfo) {
        if (!destroyed && capability.name == WearNavigationData.CAPABILITY_PHONE_APP) refresh()
    }

    private fun registerDataListener() {
        dataClient
            .addListener(this, NavigationStateSource.NAVIGATION_STATE_URI, DataClient.FILTER_LITERAL)
            .addOnSuccessListener {
                // Read after registration so that a change between the two is not missed.
                if (destroyed) dataClient.removeListener(this) else refresh()
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to listen for navigation state", exception)
                if (!destroyed) handler.postDelayed(dataListenerRetryRunnable, RETRY_DELAY_MS)
            }
    }

    private fun refresh() {
        // Only the latest check decides: results may arrive out of order, and an older one must neither
        // mark a reachable phone as lost nor stop a newer start.
        val generation = ++refreshGeneration
        capabilityClient
            .getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE)
            .addOnSuccessListener { capability ->
                if (!isCurrent(generation)) return@addOnSuccessListener
                // Follows the same phone as the screen, so an item left by another node cannot keep the service.
                val companion = NavigationStateSource.selectCompanion(capability.nodes)
                updatePhoneReachability(companion != null)
                if (companion != null) readNavigationState(companion, generation)
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to find the companion phone", exception)
            }
    }

    private fun isCurrent(generation: Int) = !destroyed && generation == refreshGeneration

    private fun readNavigationState(companion: Node, generation: Int) {
        dataClient
            .getDataItems(NavigationStateSource.navigationStateUri(companion.id), DataClient.FILTER_LITERAL)
            .addOnSuccessListener { dataItems ->
                val mode = NavigationStateSource.readMode(dataItems)
                if (mode != WearNavigationMode.NAVIGATION && isCurrent(generation)) stopSelf(lastStartId)
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to read navigation state", exception)
            }
    }

    private fun registerPhoneListener() {
        capabilityClient
            .addListener(this, WearNavigationData.CAPABILITY_PHONE_APP)
            .addOnSuccessListener {
                // Check after registration so that a loss between the two is not missed.
                if (destroyed) {
                    capabilityClient.removeListener(this, WearNavigationData.CAPABILITY_PHONE_APP)
                } else {
                    refresh()
                }
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to listen for phone capability changes", exception)
                if (!destroyed) handler.postDelayed(phoneListenerRetryRunnable, RETRY_DELAY_MS)
            }
    }

    private fun updatePhoneReachability(reachable: Boolean) {
        if (reachable == phoneReachable) return
        phoneReachable = reachable
        if (reachable) {
            alarmManager.cancel(phoneLostListener)
        } else {
            // Counts the time the watch sleeps and, unless it dozes, wakes it to remove the icon. Doze defers
            // the alarm to its maintenance window or screen-on, which is fine since the icon is unseen then.
            // Inexact: an exact alarm needs a permission on Android 12-13.
            alarmManager.set(
                AlarmManager.ELAPSED_REALTIME_WAKEUP,
                SystemClock.elapsedRealtime() + PHONE_LOST_STOP_DELAY_MS,
                TAG,
                phoneLostListener,
                handler,
            )
        }
    }

    companion object {
        private const val CHANNEL_ID = "navigation"
        private const val NOTIFICATION_ID = 1
        private const val RETRY_DELAY_MS = 2_000L

        // Outlasts a Data Layer reconnect, so a short loss of the phone keeps the Ongoing Activity.
        private const val PHONE_LOST_STOP_DELAY_MS = 60_000L
        private val TAG = NavigationOngoingService::class.java.simpleName

        fun start(context: Context) {
            context.startForegroundService(Intent(context, NavigationOngoingService::class.java))
        }
    }
}
