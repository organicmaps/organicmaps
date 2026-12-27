package app.organicmaps.sdk.wear.gms

import app.organicmaps.wear.protocol.WearNavigationDetails
import app.organicmaps.wear.protocol.WearNavigationMode

/**
 * Main-thread navigation-delivery policy, independent from Android and Play services.
 *
 * - Source freshness is independent from retransmission times.
 * - Only an active watch UI can receive packets; empty membership is cached.
 * - Late discovery results are ignored after stop/restart and after newer topology events.
 * - Discovery sends the latest details only to newly added recipients.
 *   If a heartbeat is due, one broadcast covers all watches.
 * - Unchanged or empty membership does not trigger a send.
 */
internal class WearNavigationDeliveryState(
    private val nowMs: () -> Long,
    private val send: (Set<String>, WearNavigationDetails) -> Unit,
) {
    private var navigationActive = false
    private var discoverySequence = 0L
    private var pendingDiscovery: Long? = null
    private var activeNodes: Set<String> = emptySet()
    private var latestDetails: WearNavigationDetails? = null
    private var lastSourceAtMs = 0L
    private var nextHeartbeatAtMs = 0L

    val isActive: Boolean get() = navigationActive

    fun heartbeatDelayMs(): Long? {
        if (activeNodes.isEmpty() || freshDetails() == null) return null
        return (nextHeartbeatAtMs - nowMs()).coerceAtLeast(0L)
    }

    fun setMode(mode: WearNavigationMode) {
        if (mode == WearNavigationMode.NAVIGATION) {
            if (navigationActive) return
            navigationActive = true
        } else {
            navigationActive = false
        }
        pendingDiscovery = null
        invalidateDetails()
    }

    fun publishDetails(details: WearNavigationDetails) {
        if (!navigationActive) return
        val changed = details != latestDetails
        latestDetails = details
        lastSourceAtMs = nowMs()
        if (activeNodes.isNotEmpty() && (changed || lastSourceAtMs >= nextHeartbeatAtMs)) {
            broadcast(details)
        }
    }

    fun invalidateDetails() {
        latestDetails = null
    }

    /** Event-delivered membership wins over any earlier in-flight discovery. */
    fun onTopologyChanged(nodeIds: Set<String>) {
        pendingDiscovery = null
        updateNodes(nodeIds)
    }

    fun beginDiscovery(): Long? {
        if (!navigationActive || pendingDiscovery != null) return null
        val token = ++discoverySequence
        pendingDiscovery = token
        return token
    }

    fun completeDiscovery(token: Long, nodeIds: Set<String>) {
        if (!navigationActive || pendingDiscovery != token) return
        pendingDiscovery = null
        updateNodes(nodeIds)
    }

    fun failDiscovery(token: Long): Boolean {
        if (!navigationActive || pendingDiscovery != token) return false
        pendingDiscovery = null
        return true
    }

    fun heartbeat() {
        if (activeNodes.isEmpty()) return
        val details = freshDetails() ?: return
        if (nowMs() >= nextHeartbeatAtMs) broadcast(details)
    }

    private fun updateNodes(nodes: Set<String>) {
        val added = nodes - activeNodes
        activeNodes = nodes
        if (added.isEmpty()) return
        val details = freshDetails() ?: return
        // A joiner gets a snapshot without postponing the next send to existing watches.
        if (added.size == nodes.size || nowMs() >= nextHeartbeatAtMs) {
            broadcast(details)
        } else {
            send(added, details)
        }
    }

    private fun freshDetails(): WearNavigationDetails? {
        val details = latestDetails ?: return null
        val ageMs = nowMs() - lastSourceAtMs
        if (ageMs < 0L || ageMs >= SOURCE_FRESHNESS_MS) {
            invalidateDetails()
            return null
        }
        return details
    }

    private fun broadcast(details: WearNavigationDetails) {
        nextHeartbeatAtMs = nowMs() + HEARTBEAT_INTERVAL_MS
        send(activeNodes, details)
    }

    private companion object {
        const val HEARTBEAT_INTERVAL_MS = 2_000L

        // Match LocationHelper's 30-second source location timeout.
        const val SOURCE_FRESHNESS_MS = 30_000L
    }
}
