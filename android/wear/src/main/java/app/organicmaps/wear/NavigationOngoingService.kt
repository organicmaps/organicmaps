package app.organicmaps.wear

import android.annotation.SuppressLint
import android.app.AlarmManager
import android.app.ForegroundServiceStartNotAllowedException
import android.app.Notification
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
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
 * While the phone navigates, keeps an Ongoing Activity: from Wear OS 3 (API 30) the watch face shows the
 * Organic Maps icon, and on Wear OS 5+ the watch returns to Organic Maps instead of the watch face.
 * On API 26-29 it is shown as an ordinary ongoing notification.
 * It does not receive navigation details, so the phone sends no details while the screen is off or in
 * ambient mode: the screen advertises itself when it is on, and the phone then sends the latest details at once.
 * The screen starts the service. It stops when the phone publishes that navigation has ended, or
 * when the phone stays unreachable: a phone that is switched off or out of range during navigation
 * never publishes the end. For the same reason it stops when the Data Layer stays unavailable.
 * All callbacks run on the main thread.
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

    // Set while the phone is unreachable. The screen starts the service only after it found the phone reachable.
    private var phoneLostAlarm: AlarmManager.OnAlarmListener? = null

    private val dataListenerRetry = RetryBackoff()
    private val phoneListenerRetry = RetryBackoff()
    private val refreshRetry = RetryBackoff()
    private val dataListenerRetryRunnable = Runnable { registerDataListener() }
    private val phoneListenerRetryRunnable = Runnable { registerPhoneListener() }
    private var refreshRetryAtMs: Long? = null
    private val refreshRetryRunnable = Runnable {
        refreshRetryAtMs = null
        refresh()
    }

    // The first start registers both listeners after promotion. Later starts retry only failed registrations.
    private val registrationsAwaitingRetry = mutableSetOf(dataListenerRetryRunnable, phoneListenerRetryRunnable)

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

        val openIntent = Intent(this, MainActivity::class.java)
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
    }

    // ServiceCompat drops the API 34 type on older versions.
    @SuppressLint("InlinedApi")
    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        lastStartId = startId
        // Every startForegroundService() call must be followed by startForeground().
        val started = runUnlessRefused {
            ServiceCompat.startForeground(
                this,
                NOTIFICATION_ID,
                notification,
                ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE,
            )
        }
        if (!started) {
            // A refused start no longer requires startForeground(), so stopping it does not crash the app.
            stopSelf(startId)
            return START_NOT_STICKY
        }
        isRunning = true
        // The screen has just read the state and seen the phone, so a pending loss timer must not stop this
        // start, and earlier failed checks and registrations no longer count. Check again in case the phone was
        // lost or navigation ended before this start was delivered.
        updatePhoneReachability(true)
        dataListenerRetry.reset()
        phoneListenerRetry.reset()
        resetRefreshRetry()
        registrationsAwaitingRetry.toList().forEach { registration ->
            handler.removeCallbacks(registration)
            registration.run()
        }
        refresh()
        return START_NOT_STICKY
    }

    override fun onBind(intent: Intent?): IBinder? = null

    override fun onDestroy() {
        destroyed = true
        isRunning = false
        // An alarm that has already fired still runs, as a no-op, and reports its completion to Android.
        phoneLostAlarm?.let { alarmManager.cancel(it) }
        phoneLostAlarm = null
        handler.removeCallbacks(dataListenerRetryRunnable)
        handler.removeCallbacks(phoneListenerRetryRunnable)
        handler.removeCallbacks(refreshRetryRunnable)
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
        if (!destroyed) refresh()
    }

    override fun onCapabilityChanged(capability: CapabilityInfo) {
        // Applied at once: a lookup could complete only after the phone-loss alarm.
        if (!destroyed && capability.name == WearNavigationData.CAPABILITY_PHONE_APP) {
            applyPhoneNodes(capability.nodes, nextGeneration())
        }
    }

    private fun registerDataListener() {
        registrationsAwaitingRetry -= dataListenerRetryRunnable
        dataClient
            .addListener(this, NavigationStateSource.NAVIGATION_STATE_URI, DataClient.FILTER_LITERAL)
            .addOnSuccessListener {
                // Read after registration so that a change between the two is not missed.
                if (destroyed) dataClient.removeListener(this) else refresh()
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to listen for navigation state", exception)
                if (!destroyed) retryRegistration(dataListenerRetry, dataListenerRetryRunnable)
            }
    }

    private fun refresh() {
        val generation = nextGeneration()
        capabilityClient
            .getCapability(WearNavigationData.CAPABILITY_PHONE_APP, CapabilityClient.FILTER_REACHABLE)
            .addOnSuccessListener { capability ->
                if (isCurrent(generation)) applyPhoneNodes(capability.nodes, generation)
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to find the companion phone", exception)
                retryRefresh(generation)
            }
    }

    // Only the latest check decides: results may arrive out of order, and an older one must neither
    // mark a reachable phone as lost nor stop a newer start.
    private fun nextGeneration(): Int {
        handler.removeCallbacks(refreshRetryRunnable)
        return ++refreshGeneration
    }

    private fun isCurrent(generation: Int) = !destroyed && generation == refreshGeneration

    private fun resetRefreshRetry() {
        refreshRetryAtMs = null
        refreshRetry.reset()
    }

    // A listener event can trigger an extra check. If it fails, keep the original retry deadline.
    private fun retryRefresh(generation: Int) {
        if (!isCurrent(generation)) return
        val retryAt = refreshRetryAtMs ?: nextRetryTime(refreshRetry) ?: return
        refreshRetryAtMs = retryAt
        handler.postAtTime(refreshRetryRunnable, retryAt)
    }

    private fun retryRegistration(backoff: RetryBackoff, registration: Runnable) {
        registrationsAwaitingRetry += registration
        val retryAt = nextRetryTime(backoff) ?: return
        handler.postAtTime(registration, retryAt)
    }

    // Without the Data Layer the service sees neither a lost phone nor the end of navigation, so it gives up
    // after about a minute of uptime: unlike the phone-loss alarm, the retry delays do not count deep sleep.
    private fun nextRetryTime(backoff: RetryBackoff): Long? {
        backoff.nextDelayMs()?.let { return SystemClock.uptimeMillis() + it }
        Log.w(TAG, "The Data Layer stays unavailable, stopping")
        stopSelf(lastStartId)
        return null
    }

    private fun applyPhoneNodes(nodes: Set<Node>, generation: Int) {
        // Follows the same phone as the screen, so an item left by another node cannot keep the service.
        val companion = NavigationStateSource.selectCompanion(nodes)
        updatePhoneReachability(companion != null)
        if (companion != null) readNavigationState(companion, generation) else resetRefreshRetry()
    }

    private fun readNavigationState(companion: Node, generation: Int) {
        dataClient
            .getDataItem(NavigationStateSource.navigationStateUri(companion.id))
            .addOnSuccessListener { dataItem ->
                if (!isCurrent(generation)) return@addOnSuccessListener
                resetRefreshRetry()
                if (NavigationStateSource.readMode(dataItem) != WearNavigationMode.NAVIGATION) stopSelf(lastStartId)
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to read navigation state", exception)
                retryRefresh(generation)
            }
    }

    private fun registerPhoneListener() {
        registrationsAwaitingRetry -= phoneListenerRetryRunnable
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
                if (!destroyed) retryRegistration(phoneListenerRetry, phoneListenerRetryRunnable)
            }
    }

    private fun updatePhoneReachability(reachable: Boolean) {
        val lostAlarm = phoneLostAlarm
        if (reachable && lostAlarm != null) {
            alarmManager.cancel(lostAlarm)
            phoneLostAlarm = null
        } else if (!reachable && lostAlarm == null) {
            phoneLostAlarm = setPhoneLostAlarm()
        }
    }

    private fun setPhoneLostAlarm(): AlarmManager.OnAlarmListener {
        // A separate listener per loss: cancel() cannot recall an alarm that has already fired, so the phone
        // may be back by now, or lost again with a grace period of its own.
        val alarm =
            object : AlarmManager.OnAlarmListener {
                override fun onAlarm() {
                    if (phoneLostAlarm !== this) return
                    Log.i(TAG, "The phone stays unreachable, stopping")
                    stopSelf(lastStartId)
                }
            }
        // Counts the time the watch sleeps and, unless it dozes, wakes it to remove the icon. Doze defers
        // the alarm to its maintenance window or screen-on, which is fine since the icon is unseen then.
        // Inexact: an exact alarm needs a permission on Android 12-13.
        alarmManager.set(
            AlarmManager.ELAPSED_REALTIME_WAKEUP,
            SystemClock.elapsedRealtime() + PHONE_LOST_STOP_DELAY_MS,
            TAG,
            alarm,
            handler,
        )
        return alarm
    }

    companion object {
        internal const val CHANNEL_ID = "navigation"
        private const val NOTIFICATION_ID = 1

        // Outlasts a Data Layer reconnect, so a short loss of the phone keeps the Ongoing Activity.
        private const val PHONE_LOST_STOP_DELAY_MS = 60_000L
        private val TAG = NavigationOngoingService::class.java.simpleName

        @Volatile
        var isRunning = false
            private set

        // A refusal is only logged: the screen keeps showing navigation and starts the service on its next check.
        fun start(context: Context) {
            // A blocked channel hides the Ongoing Activity. The channel does not exist before the first start.
            val channel = NotificationManagerCompat.from(context).getNotificationChannel(CHANNEL_ID)
            if (channel?.importance == NotificationManagerCompat.IMPORTANCE_NONE) return
            runUnlessRefused {
                context.startForegroundService(Intent(context, NavigationOngoingService::class.java))
            }
        }

        // Android refuses a foreground service through an app op or, on Android 12+, while the app is in the
        // background. A missing foreground service permission also throws SecurityException, but lint fails the
        // build on it. Other exceptions are configuration errors. The Android 12 exception cannot be caught on its
        // own before Android 12.
        @Suppress("InstanceOfCheckForException")
        private inline fun runUnlessRefused(start: () -> Unit): Boolean {
            try {
                start()
                return true
            } catch (exception: SecurityException) {
                Log.e(TAG, "Android refused the foreground service", exception)
            } catch (exception: IllegalStateException) {
                if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S ||
                    exception !is ForegroundServiceStartNotAllowedException
                ) {
                    throw exception
                }
                Log.e(TAG, "Android refused the foreground service", exception)
            }
            return false
        }
    }
}
