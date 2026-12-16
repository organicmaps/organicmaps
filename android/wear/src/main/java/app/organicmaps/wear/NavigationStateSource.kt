package app.organicmaps.wear

import android.net.Uri
import android.util.Log
import app.organicmaps.wear.protocol.WearNavigationData
import app.organicmaps.wear.protocol.WearNavigationMode
import app.organicmaps.wear.protocol.gms.WearNavigationDataMapCodec
import com.google.android.gms.wearable.DataEvent
import com.google.android.gms.wearable.DataItem
import com.google.android.gms.wearable.DataItemBuffer
import com.google.android.gms.wearable.DataMapItem
import com.google.android.gms.wearable.Node
import com.google.android.gms.wearable.PutDataRequest

internal object NavigationStateSource {
    // State items of every node. Lazy keeps plain JVM tests of this object free of android.net.Uri.
    val NAVIGATION_STATE_URI: Uri by lazy { navigationStateUri("*") }

    private val TAG = NavigationStateSource::class.java.simpleName

    fun navigationStateUri(nodeId: String): Uri = Uri
        .Builder()
        .scheme(PutDataRequest.WEAR_URI_SCHEME)
        .authority(nodeId)
        .path(WearNavigationData.PATH_NAVIGATION_STATE)
        .build()

    fun selectCompanion(nodes: Collection<Node>): Node? =
        nodes.minWithOrNull(compareByDescending<Node> { it.isNearby }.thenBy { it.id })

    fun requiresRefresh(events: Iterable<DataEvent>): Boolean = events.any {
        it.type == DataEvent.TYPE_CHANGED || it.type == DataEvent.TYPE_DELETED
    }

    private fun decodeMode(dataItem: DataItem): WearNavigationMode? = try {
        WearNavigationDataMapCodec.decode(DataMapItem.fromDataItem(dataItem).dataMap)
    } catch (exception: IllegalStateException) {
        Log.w(TAG, "Failed to decode Wear navigation state", exception)
        null
    }

    /**
     * Releases [dataItems], read from one node. A node owns at most one item at a path, so any other
     * result is treated as no current state.
     */
    fun readMode(dataItems: DataItemBuffer): WearNavigationMode? = try {
        if (dataItems.count == 1) decodeMode(dataItems[0]) else null
    } finally {
        dataItems.release()
    }
}
