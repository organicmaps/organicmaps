package app.organicmaps.routing

import android.text.TextUtils
import android.view.View
import android.widget.TextView
import app.organicmaps.sdk.routing.RoutingInfo
import app.organicmaps.sdk.widget.roadshield.RoadShieldUtils
import app.organicmaps.util.UiUtils
import app.organicmaps.util.Utils

/** The top part of the navigation screen that shows the upcoming maneuver. */
interface ManeuverPanel {
    /** Off a followed track the core reports no maneuver; the panel then goes INVISIBLE and keeps its geometry. */
    fun showManeuver(show: Boolean)

    fun updateVehicle(info: RoutingInfo)

    fun updatePedestrian(info: RoutingInfo)
}

/**
 * An unnamed target street is not replaced by the current road, which would read as the road to turn onto;
 * [streetFrame] goes INVISIBLE, not GONE, so the panel keeps its geometry.
 */
internal fun showDistanceAndStreet(
    info: RoutingInfo,
    distance: TextView,
    street: TextView,
    streetFrame: View = street,
) {
    distance.text = Utils.formatDistance(distance.context, info.distToTurn)

    val hasStreet = !TextUtils.isEmpty(info.nextStreet)
    UiUtils.visibleIf(hasStreet, streetFrame)
    if (hasStreet) {
        street.text = RoadShieldUtils.createStreetTextWithShields(
            info.nextStreet,
            info.nextStreetRoadShields,
            street.textSize,
        )
    }
}
