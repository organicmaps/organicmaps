package app.organicmaps.wear

import android.Manifest
import android.app.Activity
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.os.PowerManager
import android.text.TextUtils
import android.util.Log
import android.view.Gravity
import android.view.View
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.app.NotificationManagerCompat
import app.organicmaps.wear.protocol.WearDistanceUnit
import app.organicmaps.wear.protocol.WearNavigationData
import app.organicmaps.wear.protocol.WearNavigationDetails
import app.organicmaps.wear.protocol.WearNavigationMode
import app.organicmaps.wear.protocol.WearTurn
import app.organicmaps.wear.protocol.gms.WearNavigationDetailsDataMapCodec
import com.google.android.gms.wearable.CapabilityClient
import com.google.android.gms.wearable.CapabilityInfo
import com.google.android.gms.wearable.DataClient
import com.google.android.gms.wearable.DataEventBuffer
import com.google.android.gms.wearable.DataItem
import com.google.android.gms.wearable.DataMap
import com.google.android.gms.wearable.MessageClient
import com.google.android.gms.wearable.MessageEvent
import com.google.android.gms.wearable.Node
import com.google.android.gms.wearable.Wearable

/**
 * Wear Data Layer clients used by an Activity. The provider is instance-scoped so lifecycle
 * tests can supply clients without process-global or thread-local Play services mocks.
 */
internal class WearClients(
    val dataClient: DataClient,
    val messageClient: MessageClient,
    val capabilityClient: CapabilityClient,
    val capabilityOwner: ActiveWearUiCapabilityOwner,
)

class MainActivity :
    Activity(),
    DataClient.OnDataChangedListener,
    MessageClient.OnMessageReceivedListener,
    CapabilityClient.OnCapabilityChangedListener {
    private lateinit var title: TextView
    private lateinit var subtitle: TextView
    private lateinit var turnIcon: ImageView
    private lateinit var turnDistance: LinearLayout
    private lateinit var turnDistanceValue: TextView
    private lateinit var turnDistanceUnit: TextView
    private lateinit var nextStreet: TextView
    private lateinit var remaining: TextView

    private lateinit var dataClient: DataClient
    private lateinit var messageClient: MessageClient
    private lateinit var capabilityClient: CapabilityClient
    private lateinit var activeCapabilityOwner: ActiveWearUiCapabilityOwner
    private lateinit var powerManager: PowerManager

    // Defaults to real Play services; tests configure the instance before onCreate().
    internal var wearClientsFactory: (Context) -> WearClients = { context ->
        WearClients(
            dataClient = Wearable.getDataClient(context),
            messageClient = Wearable.getMessageClient(context),
            capabilityClient = Wearable.getCapabilityClient(context),
            capabilityOwner = ActiveWearUiCapabilityRegistry.get(context.applicationContext),
        )
    }

    private val uiState = WearNavigationUiState()
    private val handler = Handler(Looper.getMainLooper())
    private val staleDetailsRunnable = Runnable { expireDetails() }
    private val messageListenerRetryRunnable =
        Runnable { registerMessageListener(uiState.generation) }
    private val messageListenerRetry = RetryBackoff()
    private val stateListenerRetry = RetryBackoff()
    private val phoneListenerRetry = RetryBackoff()
    private val syncRetry = RetryBackoff()
    private val refreshRetry = RetryBackoff()
    private val stateListenerRetryRunnable = Runnable { registerStateListener(uiState.generation) }
    private val phoneListenerRetryRunnable = Runnable { registerPhoneListener(uiState.generation) }
    private val refreshRetryRunnable = Runnable { checkNavigationState() }
    private var refreshGeneration = 0
    private var messageListenerReady = false

    // Includes failed registrations even after retries run out. In-flight registrations are never started twice.
    private val registrationsAwaitingRetry = mutableSetOf<Runnable>()

    // On Wear OS 6 a screen targeting API 36 stays resumed in ambient mode and when the watch wakes up.
    private val screenReceiver =
        object : BroadcastReceiver() {
            override fun onReceive(context: Context, intent: Intent) {
                if (intent.action == Intent.ACTION_SCREEN_ON && powerManager.isInteractive) {
                    // The mode read before the watch slept may be outdated, as after a pause. This also drops a turn
                    // that arrived before the screen received that it woke up.
                    render(null)
                    retryRegistrationsAfterWakeUp()
                    // Wakes a phone app that died while the screen was off, as onResume() does.
                    refreshNavigationState()
                } else {
                    // The phone stops sending details, and the expiry timer does not run while the watch sleeps.
                    expireDetails()
                    updateActiveConsumer()
                }
            }
        }

    // Per screen instance, so resuming after the dialog does not ask again. A recreated screen may ask once more:
    // Android stops showing the dialog after the second denial.
    private var notificationPermissionRequested = false

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)

        setupViews()
        renderNavigationDetails(null)

        val clients = wearClientsFactory(this)
        dataClient = clients.dataClient
        messageClient = clients.messageClient
        capabilityClient = clients.capabilityClient
        activeCapabilityOwner = clients.capabilityOwner
        powerManager = getSystemService(PowerManager::class.java)
    }

    // Leave room for a two-line route summary above the lower edge of a small round screen.
    private fun useCompactLayout(): Boolean {
        val config = resources.configuration
        return config.screenWidthDp < 200 && config.fontScale > 1f
    }

    private fun setupViews() {
        val compact = useCompactLayout()
        val layout =
            LinearLayout(this).apply {
                gravity = Gravity.CENTER
                orientation = LinearLayout.VERTICAL

                val padding = resources.getDimensionPixelSize(R.dimen.screen_padding)
                val verticalPadding = if (compact) padding / 2 else padding
                setPadding(padding, verticalPadding, padding, verticalPadding)
            }

        title =
            TextView(this).apply {
                gravity = Gravity.CENTER
                setText(R.string.app_name)
                textSize = 18f
            }

        subtitle =
            TextView(this).apply {
                gravity = Gravity.CENTER
                textSize = 14f
            }

        turnIcon = createTurnIcon(compact)

        turnDistanceValue =
            TextView(this).apply {
                gravity = Gravity.CENTER
                textSize = 28f
            }

        turnDistanceUnit =
            TextView(this).apply {
                gravity = Gravity.CENTER
                textSize = 14f
            }

        turnDistance =
            LinearLayout(this).apply {
                gravity = Gravity.CENTER
                orientation = LinearLayout.HORIZONTAL
                addView(turnDistanceValue)
                addView(turnDistanceUnit)
            }

        nextStreet =
            TextView(this).apply {
                gravity = Gravity.CENTER
                textSize = 14f
                maxLines = 2
                ellipsize = TextUtils.TruncateAt.END
            }

        remaining =
            TextView(this).apply {
                gravity = Gravity.CENTER
                textSize = 12f
            }

        layout.addView(title)
        layout.addView(subtitle)
        layout.addView(turnIcon)
        layout.addView(turnDistance)
        layout.addView(nextStreet)
        layout.addView(remaining)

        setContentView(layout)
    }

    private fun createTurnIcon(compact: Boolean): ImageView {
        val size = resources.getDimensionPixelSize(
            if (compact) R.dimen.turn_icon_size_compact else R.dimen.turn_icon_size,
        )
        return ImageView(this).apply {
            layoutParams = LinearLayout.LayoutParams(size, size)
        }
    }

    private fun registerMessageListener(generation: Int) {
        registrationsAwaitingRetry -= messageListenerRetryRunnable
        messageClient
            .addListener(this)
            .addOnSuccessListener {
                if (isResumed(generation)) {
                    messageListenerReady = true
                    // Wait for the first read to avoid withdrawing and immediately adding the capability.
                    if (uiState.mode != null || !powerManager.isInteractive) updateActiveConsumer()
                } else if (!uiState.resumed) {
                    messageClient.removeListener(this)
                }
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to listen for navigation details", exception)
                if (isResumed(generation)) {
                    // Details are sent only while the screen is on.
                    if (powerManager.isInteractive) {
                        retryWhileResumed(messageListenerRetry, messageListenerRetryRunnable)
                    } else {
                        registrationsAwaitingRetry += messageListenerRetryRunnable
                    }
                }
            }
    }

    override fun onResume() {
        super.onResume()

        // Listen only while resumed to avoid background wakeups. Register before reading the
        // persistent item so a state change cannot be missed between the initial read and listener
        // registration.
        val generation = uiState.resume()
        // No status is known to be right until the phone lookup and, if a phone is found, the state read finish.
        clearStatus()

        registerReceiver(
            screenReceiver,
            IntentFilter().apply {
                addAction(Intent.ACTION_SCREEN_ON)
                addAction(Intent.ACTION_SCREEN_OFF)
            },
        )
        messageListenerRetry.reset()
        registerMessageListener(generation)
        stateListenerRetry.reset()
        registerStateListener(generation)
        phoneListenerRetry.reset()
        registerPhoneListener(generation)
    }

    private fun registerStateListener(generation: Int) {
        registrationsAwaitingRetry -= stateListenerRetryRunnable
        dataClient
            .addListener(this, NavigationStateSource.NAVIGATION_STATE_URI, DataClient.FILTER_LITERAL)
            .addOnSuccessListener {
                if (isResumed(generation)) {
                    refreshNavigationState()
                } else if (!uiState.resumed) {
                    dataClient.removeListener(this)
                }
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to listen for navigation state", exception)
                // Keeps the last mode read: the phone listener may have read navigation meanwhile.
                if (isResumed(generation)) retryWhileResumed(stateListenerRetry, stateListenerRetryRunnable)
            }
    }

    private fun registerPhoneListener(generation: Int) {
        registrationsAwaitingRetry -= phoneListenerRetryRunnable
        capabilityClient
            .addListener(this, WearNavigationData.CAPABILITY_PHONE_APP)
            .addOnSuccessListener {
                if (isResumed(generation)) {
                    refreshNavigationState()
                } else if (!uiState.resumed) {
                    capabilityClient.removeListener(this, WearNavigationData.CAPABILITY_PHONE_APP)
                }
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to listen for phone capability changes", exception)
                if (isResumed(generation)) retryWhileResumed(phoneListenerRetry, phoneListenerRetryRunnable)
            }
    }

    // Without the state and phone listeners the screen misses the start of navigation and so never starts the
    // Ongoing Activity. Without the message listener it shows no turns.
    private fun retryWhileResumed(backoff: RetryBackoff, runnable: Runnable) {
        registrationsAwaitingRetry += runnable
        backoff.nextDelayMs()?.let { delayMs -> handler.postDelayed(runnable, delayMs) }
    }

    // As onResume() does on Wear OS 5 and older, where waking up resumes the screen.
    private fun retryRegistrationsAfterWakeUp() {
        messageListenerRetry.reset()
        stateListenerRetry.reset()
        phoneListenerRetry.reset()
        // Copied: a registration that starts removes itself.
        registrationsAwaitingRetry.toList().forEach(::retryRegistrationNow)
    }

    private fun retryRegistrationNow(registration: Runnable) {
        handler.removeCallbacks(registration)
        registration.run()
    }

    override fun onPause() {
        expireDetails()
        uiState.pause()
        unregisterReceiver(screenReceiver)
        messageListenerReady = false
        registrationsAwaitingRetry.clear()
        handler.removeCallbacksAndMessages(null)
        refreshGeneration += 1

        dataClient
            .removeListener(this)
            .addOnFailureListener { exception ->
                Log.w(TAG, "Failed to stop navigation listener", exception)
            }

        messageClient
            .removeListener(this)
            .addOnFailureListener { exception ->
                Log.w(TAG, "Failed to stop navigation details listener", exception)
            }

        activeCapabilityOwner.deactivate(this)
        capabilityClient.removeListener(this, WearNavigationData.CAPABILITY_PHONE_APP)
            .addOnFailureListener { exception ->
                Log.w(TAG, "Failed to stop phone capability listener", exception)
            }

        super.onPause()
    }

    override fun onDataChanged(dataEvents: DataEventBuffer) {
        if (uiState.resumed) refreshNavigationState()
    }

    override fun onCapabilityChanged(capability: CapabilityInfo) {
        if (uiState.resumed && capability.name == WearNavigationData.CAPABILITY_PHONE_APP) {
            refreshRetry.reset()
            applyPhoneNodes(capability.nodes, nextRefreshGeneration())
        }
    }

    override fun onMessageReceived(messageEvent: MessageEvent) {
        if (messageEvent.path != WearNavigationData.PATH_NAVIGATION_DETAILS) {
            return
        }

        val details =
            try {
                WearNavigationDetailsDataMapCodec.decode(
                    DataMap.fromByteArray(messageEvent.data),
                )
            } catch (exception: IllegalArgumentException) {
                Log.w(TAG, "Failed to decode Wear navigation details", exception)
                null
            }

        // A message sent before the phone saw the screen turn off would bring back an old turn, and its expiry
        // timer does not run while the watch sleeps.
        if (details == null || !powerManager.isInteractive) {
            return
        }

        // MessageClient listeners run on the main thread by default.
        if (uiState.acceptDetails(details)) {
            renderNavigationDetails(details)
            scheduleStaleDetailsTimer()
        }
    }

    private fun refreshNavigationState() {
        refreshRetry.reset()
        checkNavigationState()
    }

    private fun checkNavigationState() {
        val generation = nextRefreshGeneration()

        capabilityClient
            .getCapability(
                WearNavigationData.CAPABILITY_PHONE_APP,
                CapabilityClient.FILTER_REACHABLE,
            ).addOnSuccessListener { capability ->
                if (isCurrent(generation)) applyPhoneNodes(capability.nodes, generation)
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to find the companion phone", exception)
                retryFailedCheck(generation)
            }
    }

    private fun nextRefreshGeneration(): Int {
        handler.removeCallbacks(refreshRetryRunnable)
        return ++refreshGeneration
    }

    // A screen that stays resumed gets no other event to read the state again until the next wake-up.
    private fun retryFailedCheck(generation: Int) {
        if (!isCurrent(generation)) return
        render(null)
        refreshRetry.nextDelayMs()?.let { delayMs -> handler.postDelayed(refreshRetryRunnable, delayMs) }
    }

    private fun applyPhoneNodes(nodes: Set<Node>, generation: Int) {
        val companion = NavigationStateSource.selectCompanion(nodes)
        if (companion == null) {
            render(WearNavigationMode.NORMAL, R.string.wear_no_phone_message)
        } else {
            // Only the phone hint hides the title without turn details.
            if (uiState.details == null && title.visibility == View.GONE) clearStatus()
            readNavigationState(companion, generation)
        }
    }

    private fun clearStatus() {
        subtitle.text = ""
        title.visibility = View.VISIBLE
    }

    private fun readNavigationState(companion: Node, generation: Int) {
        val uri = NavigationStateSource.navigationStateUri(companion.id)

        dataClient
            .getDataItem(uri)
            .addOnSuccessListener { dataItem ->
                renderFromDataItem(companion, dataItem, generation)
            }.addOnFailureListener { exception ->
                Log.w(TAG, "Failed to read navigation state", exception)
                retryFailedCheck(generation)
            }
    }

    private fun renderFromDataItem(companion: Node, dataItem: DataItem?, generation: Int) {
        if (!isCurrent(generation)) return

        val previousMode = uiState.mode
        val mode = NavigationStateSource.readMode(dataItem)
        render(mode)
        if (mode != WearNavigationMode.NAVIGATION) return

        keepNavigationInBackground()
        // Waking up retries registrations and syncs with the phone.
        if (!powerManager.isInteractive) return

        // A failed read can hide the transition from NORMAL, leaving the details listener out of retries.
        if (messageListenerRetryRunnable in registrationsAwaitingRetry &&
            (previousMode == WearNavigationMode.NORMAL || messageListenerRetry.isExhausted)
        ) {
            messageListenerRetry.reset()
            retryRegistrationNow(messageListenerRetryRunnable)
        }
        syncRetry.reset()
        syncNavigationWithPhone(companion, generation)
    }

    private fun syncNavigationWithPhone(companion: Node, generation: Int) {
        messageClient
            .sendMessage(companion.id, WearNavigationData.PATH_NAVIGATION_SYNC, byteArrayOf())
            .addOnFailureListener { exception ->
                Log.w(TAG, "Failed to sync navigation with the phone", exception)
                // MessageClient does not retry. A newer check, a pause or the screen turning off ends the retries:
                // the next check syncs again.
                if (!isCurrent(generation)) return@addOnFailureListener
                syncRetry.nextDelayMs()?.let { delayMs ->
                    handler.postDelayed({
                        if (isCurrent(generation) && powerManager.isInteractive) {
                            syncNavigationWithPhone(companion, generation)
                        }
                    }, delayMs)
                }
            }
    }

    // Advertising requests a fresh turn from the phone. Wait until the screen can display it.
    private fun updateActiveConsumer() {
        if (uiState.mode == WearNavigationMode.NAVIGATION && messageListenerReady && powerManager.isInteractive) {
            activeCapabilityOwner.activate(this)
        } else {
            activeCapabilityOwner.deactivate(this)
        }
    }

    private fun isCurrent(generation: Int): Boolean = uiState.resumed && generation == refreshGeneration

    private fun isResumed(generation: Int): Boolean = uiState.isCurrent(generation)

    // A failed read or a wake-up leaves the mode unknown: the screen shows no status and asks the phone for no details.
    private fun render(mode: WearNavigationMode?, idleMessage: Int = R.string.wear_no_navigation_message) {
        uiState.setMode(mode)
        updateActiveConsumer()

        if (mode != WearNavigationMode.NAVIGATION) cancelStaleDetailsTimer()
        subtitle.text = when (mode) {
            WearNavigationMode.NAVIGATION -> getString(R.string.wear_navigation_active_message)
            WearNavigationMode.NORMAL -> getString(idleMessage)
            null -> ""
        }
        renderNavigationDetails(uiState.details)
        // The hint already names the app and needs the space on a small round screen.
        val phoneHint = idleMessage == R.string.wear_no_phone_message
        if (phoneHint) title.visibility = View.GONE
        // On screens narrower than 208 dp the round edge can cut off 14sp text at the largest font size.
        subtitle.textSize = if (phoneHint && resources.configuration.screenWidthDp < 208) 12f else 14f
    }

    // Called only while resumed: Android does not allow starting a foreground service from the background.
    // A start it still refuses, as it may in ambient mode, is repeated when the watch wakes up.
    private fun keepNavigationInBackground() {
        // Without notifications the Ongoing Activity is hidden, so the service would be of no use.
        if (NotificationManagerCompat.from(this).areNotificationsEnabled()) {
            NavigationOngoingService.start(this)
        } else if (canRequestNotificationPermission()) {
            // The screen resumes after the dialog and starts the service once the permission is granted.
            notificationPermissionRequested = true
            requestPermissions(arrayOf(Manifest.permission.POST_NOTIFICATIONS), NOTIFICATION_PERMISSION_REQUEST)
        }
    }

    // Not in ambient mode, where a Wear OS 6 screen stays resumed: waking up reads the state again and asks then.
    private fun canRequestNotificationPermission() = Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
        !notificationPermissionRequested &&
        powerManager.isInteractive

    private fun cancelStaleDetailsTimer() {
        handler.removeCallbacks(staleDetailsRunnable)
    }

    private fun expireDetails() {
        cancelStaleDetailsTimer()
        if (uiState.expireDetails()) renderNavigationDetails(null)
    }

    private fun scheduleStaleDetailsTimer() {
        cancelStaleDetailsTimer()
        handler.postDelayed(staleDetailsRunnable, DETAILS_STALE_TIMEOUT_MS)
    }

    private fun renderNavigationDetails(details: WearNavigationDetails?) {
        val idleVisibility = if (details == null) View.VISIBLE else View.GONE
        title.visibility = idleVisibility
        subtitle.visibility = idleVisibility

        // Empty text rows would push the hint into the curved edge of the screen.
        val detailsVisibility = if (details == null) View.GONE else View.VISIBLE
        turnDistance.visibility = detailsVisibility
        nextStreet.visibility = detailsVisibility
        remaining.visibility = detailsVisibility

        val turn = details?.turn
        turnIcon.visibility = if (turn == null) View.GONE else View.VISIBLE
        if (details == null) return

        if (turn != null) {
            turnIcon.setImageResource(turnIconRes(turn, details.roundaboutExit))
            turnIcon.contentDescription = turnDescription(turn, details.roundaboutExit)
        }

        val distanceToTurn = details.distanceToTurn

        if (distanceToTurn == null) {
            turnDistanceValue.text = ""
            turnDistanceUnit.text = ""
        } else {
            turnDistanceValue.text = distanceToTurn.value
            turnDistanceUnit.text = unitText(distanceToTurn.unit)
        }

        nextStreet.maxLines = if (turn == null) 2 else 1
        nextStreet.text = details.nextStreet.orEmpty()

        val remainingParts = mutableListOf<String>()

        details.remainingDistance?.let { distance ->
            remainingParts += "${distance.value} ${unitText(distance.unit)}"
        }

        formatRemainingTime(details.remainingTimeSeconds)?.let { time ->
            remainingParts += time
        }

        remaining.text = remainingParts.joinToString(" | ")
    }

    private fun turnIconRes(turn: WearTurn, roundaboutExit: Int?): Int = when (turn) {
        WearTurn.STRAIGHT -> R.drawable.ic_turn_straight
        WearTurn.RIGHT -> R.drawable.ic_turn_right
        WearTurn.SHARP_RIGHT -> R.drawable.ic_turn_right_sharp
        WearTurn.SLIGHT_RIGHT -> R.drawable.ic_turn_right_slight
        WearTurn.LEFT -> R.drawable.ic_turn_left
        WearTurn.SHARP_LEFT -> R.drawable.ic_turn_left_sharp
        WearTurn.SLIGHT_LEFT -> R.drawable.ic_turn_left_slight
        WearTurn.U_TURN_LEFT -> R.drawable.ic_turn_uleft
        WearTurn.U_TURN_RIGHT -> R.drawable.ic_turn_uright
        WearTurn.ROUNDABOUT -> roundaboutIconRes(roundaboutExit)
        WearTurn.DESTINATION -> R.drawable.ic_turn_finish
        WearTurn.EXIT_HIGHWAY_LEFT -> R.drawable.ic_exit_highway_to_left
        WearTurn.EXIT_HIGHWAY_RIGHT -> R.drawable.ic_exit_highway_to_right
    }

    private fun roundaboutIconRes(exit: Int?): Int = when (exit) {
        1 -> R.drawable.ic_roundabout_exit_1
        2 -> R.drawable.ic_roundabout_exit_2
        3 -> R.drawable.ic_roundabout_exit_3
        4 -> R.drawable.ic_roundabout_exit_4
        5 -> R.drawable.ic_roundabout_exit_5
        6 -> R.drawable.ic_roundabout_exit_6
        7 -> R.drawable.ic_roundabout_exit_7
        8 -> R.drawable.ic_roundabout_exit_8
        9 -> R.drawable.ic_roundabout_exit_9
        10 -> R.drawable.ic_roundabout_exit_10
        11 -> R.drawable.ic_roundabout_exit_11
        12 -> R.drawable.ic_roundabout_exit_12
        else -> R.drawable.ic_turn_round
    }

    private fun turnDescription(turn: WearTurn, roundaboutExit: Int?): String = when (turn) {
        WearTurn.STRAIGHT -> getString(R.string.wear_turn_straight)
        WearTurn.RIGHT -> getString(R.string.wear_turn_right)
        WearTurn.SHARP_RIGHT -> getString(R.string.wear_turn_sharp_right)
        WearTurn.SLIGHT_RIGHT -> getString(R.string.wear_turn_slight_right)
        WearTurn.LEFT -> getString(R.string.wear_turn_left)
        WearTurn.SHARP_LEFT -> getString(R.string.wear_turn_sharp_left)
        WearTurn.SLIGHT_LEFT -> getString(R.string.wear_turn_slight_left)
        WearTurn.U_TURN_LEFT, WearTurn.U_TURN_RIGHT -> getString(R.string.wear_turn_u_turn)
        WearTurn.ROUNDABOUT -> roundaboutDescription(roundaboutExit)
        WearTurn.DESTINATION -> getString(R.string.wear_turn_destination)
        WearTurn.EXIT_HIGHWAY_LEFT -> getString(R.string.wear_turn_exit_left)
        WearTurn.EXIT_HIGHWAY_RIGHT -> getString(R.string.wear_turn_exit_right)
    }

    private fun roundaboutDescription(exit: Int?): String = when (exit) {
        null -> getString(R.string.wear_turn_roundabout)
        else -> getString(R.string.wear_turn_roundabout_exit, exit)
    }

    private fun unitText(unit: WearDistanceUnit): String = getString(
        when (unit) {
            WearDistanceUnit.METERS -> R.string.m
            WearDistanceUnit.KILOMETERS -> R.string.km
            WearDistanceUnit.FEET -> R.string.ft
            WearDistanceUnit.MILES -> R.string.mi
        },
    )

    private fun formatRemainingTime(seconds: Int?): String? = RemainingTimeFormatter.format(
        seconds,
        getString(R.string.hour),
        getString(R.string.minute),
    )

    companion object {
        private const val DETAILS_STALE_TIMEOUT_MS = 5_000L
        private const val NOTIFICATION_PERMISSION_REQUEST = 1
        private val TAG = MainActivity::class.java.simpleName
    }
}
