package app.organicmaps.wear

import android.content.Context
import android.os.Handler
import android.os.Looper
import android.util.Log
import app.organicmaps.wear.protocol.WearNavigationData
import com.google.android.gms.common.api.ApiException
import com.google.android.gms.wearable.CapabilityClient
import com.google.android.gms.wearable.Wearable
import com.google.android.gms.wearable.WearableStatusCodes

/**
 * Serializes local capability changes across Activity recreations.
 * Activity instances never remove another Activity's active consumer.
 * All transitions and Google Task callbacks are delivered on the main thread.
 */
internal class ActiveWearUiCapabilityOwner(private val changeCapability: (Boolean, (Boolean) -> Unit) -> Unit) {
    private val activeConsumers = mutableSetOf<Any>()

    // A previous process may have left the capability advertised.
    private var advertised: Boolean? = null
    private var changePending = false

    fun activate(consumer: Any) {
        if (activeConsumers.add(consumer)) reconcile()
    }

    fun deactivate(consumer: Any) {
        if (activeConsumers.remove(consumer) || advertised == null) reconcile()
    }

    fun retry() {
        reconcile()
    }

    private fun reconcile() {
        val desired = activeConsumers.isNotEmpty()
        if (changePending || desired == advertised) return
        changePending = true
        changeCapability(desired) { success ->
            changePending = false
            if (success) advertised = desired
            if (desired != activeConsumers.isNotEmpty()) reconcile()
        }
    }
}

internal object ActiveWearUiCapabilityRegistry {
    private var owner: ActiveWearUiCapabilityOwner? = null

    fun get(context: Context): ActiveWearUiCapabilityOwner {
        check(Looper.myLooper() == Looper.getMainLooper())
        return owner ?: create(Wearable.getCapabilityClient(context.applicationContext)).also { owner = it }
    }

    internal fun create(client: CapabilityClient): ActiveWearUiCapabilityOwner {
        val handler = Handler(Looper.getMainLooper())
        lateinit var sharedOwner: ActiveWearUiCapabilityOwner
        val retry = Runnable { sharedOwner.retry() }
        var retryDelayMs = FIRST_RETRY_DELAY_MS
        sharedOwner = ActiveWearUiCapabilityOwner { active, onComplete ->
            val task = if (active) {
                client.addLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
            } else {
                client.removeLocalCapability(WearNavigationData.CAPABILITY_ACTIVE_WATCH_UI)
            }
            task.addOnCompleteListener { result ->
                // Wearable keeps local capabilities across process death, so an already applied state is a success.
                val appliedStatus =
                    if (active) WearableStatusCodes.DUPLICATE_CAPABILITY else WearableStatusCodes.UNKNOWN_CAPABILITY
                val success =
                    result.isSuccessful || (result.exception as? ApiException)?.statusCode == appliedStatus
                if (success) {
                    retryDelayMs = FIRST_RETRY_DELAY_MS
                } else {
                    Log.w(TAG, "Failed to update active Wear UI capability", result.exception)
                    // Slows down but never gives up: a capability left behind keeps the phone sending turns.
                    // A change of the wanted state tries at once, so only one retry stays scheduled.
                    handler.removeCallbacks(retry)
                    handler.postDelayed(retry, retryDelayMs)
                    retryDelayMs = minOf(retryDelayMs * 2, MAX_RETRY_DELAY_MS)
                }
                onComplete(success)
            }
        }
        return sharedOwner
    }

    private const val FIRST_RETRY_DELAY_MS = 2_000L
    private const val MAX_RETRY_DELAY_MS = 60_000L
    private val TAG = ActiveWearUiCapabilityRegistry::class.java.simpleName
}
