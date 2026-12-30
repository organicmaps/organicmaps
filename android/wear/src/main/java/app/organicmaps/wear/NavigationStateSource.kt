package app.organicmaps.wear

import android.net.Uri
import android.util.Log
import app.organicmaps.wear.protocol.WearNavigationData
import app.organicmaps.wear.protocol.WearNavigationMode
import app.organicmaps.wear.protocol.gms.WearNavigationDataMapCodec
import com.google.android.gms.wearable.DataItem
import com.google.android.gms.wearable.DataMapItem
import com.google.android.gms.wearable.Node
import com.google.android.gms.wearable.PutDataRequest

internal object NavigationStateSource {
    // State items of every node, for listeners. Lazy keeps plain JVM tests of this object free of android.net.Uri.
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

    /** Decodes the state item of one node: a missing or undecodable item means no navigation. */
    fun readMode(dataItem: DataItem?): WearNavigationMode = try {
        dataItem?.let { WearNavigationDataMapCodec.decode(DataMapItem.fromDataItem(it).dataMap) }
            ?: WearNavigationMode.NORMAL
    } catch (exception: IllegalStateException) {
        Log.w(TAG, "Failed to decode Wear navigation state", exception)
        WearNavigationMode.NORMAL
    }
}
