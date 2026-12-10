package app.organicmaps.routing

import android.text.TextUtils
import android.view.View
import android.widget.ImageView
import android.widget.TextView
import androidx.core.graphics.Insets
import androidx.core.view.ViewCompat
import app.organicmaps.R
import app.organicmaps.sdk.routing.RoutingInfo
import app.organicmaps.sdk.widget.roadshield.RoadShieldUtils
import app.organicmaps.sdk.widgets.lanes.LanesView
import app.organicmaps.util.UiUtils
import app.organicmaps.util.Utils

/**
 * Portrait phone maneuver panel: the street bar across the top, the turn box hanging from it at
 * the start and the lane box beside the turn box. Landscape and tablets use [ManeuverView].
 */
class ClassicManeuverPanel(topFrame: View) : ManeuverPanel {
    private val streetFrame: View = ViewCompat.requireViewById(topFrame, R.id.street_frame)
    private val street: TextView = ViewCompat.requireViewById(streetFrame, R.id.street)
    private val turnContainer: View = ViewCompat.requireViewById(topFrame, R.id.nav_next_turn_container)
    private val turnFrame: View = ViewCompat.requireViewById(turnContainer, R.id.nav_next_turn_frame)
    private val turnImage: ImageView = ViewCompat.requireViewById(turnFrame, R.id.turn)
    private val distance: TextView = ViewCompat.requireViewById(turnFrame, R.id.distance)
    private val nextNextTurnFrame: View = ViewCompat.requireViewById(turnContainer, R.id.nav_next_next_turn_frame)
    private val nextNextTurnImage: ImageView = ViewCompat.requireViewById(nextNextTurnFrame, R.id.turn)
    private val lanes: LanesView = ViewCompat.requireViewById(topFrame, R.id.lanes)

    /** The street bar fills behind the status bar; the turn box clears a start-side cutout. */
    fun applyInsets(insets: Insets, startInset: Int) {
        streetFrame.setPadding(insets.left, insets.top, insets.right, 0)
        turnContainer.setPaddingRelative(startInset, 0, 0, turnContainer.paddingBottom)
    }

    override fun updateVehicle(info: RoutingInfo) {
        turnImage.setImageResource(info.carDirection.getTurnRes(info.exitNum))
        val showNextNextTurn = info.hasNextNextTurn()
        showNextNextTurnFrame(showNextNextTurn)
        if (showNextNextTurn) {
            nextNextTurnImage.setImageResource(info.nextCarDirection.turnRes)
        }
        lanes.setLanes(info.lanes, info.lanesTrimmedLeft, info.lanesTrimmedRight)
        updateCommon(info)
    }

    override fun updatePedestrian(info: RoutingInfo) {
        turnImage.setImageResource(info.pedestrianDirection.turnRes)
        showNextNextTurnFrame(false)
        lanes.setLanes(null)
        updateCommon(info)
    }

    // The tab hangs from the turn box, so the box drops its bottom corners while the tab is shown.
    private fun showNextNextTurnFrame(show: Boolean) {
        if (UiUtils.isVisible(nextNextTurnFrame) == show) {
            return
        }
        UiUtils.showIf(show, nextNextTurnFrame)
        turnFrame.setBackgroundResource(if (show) R.drawable.bg_nav_next_turn_top else R.drawable.bg_nav_next_turn)
    }

    private fun updateCommon(info: RoutingInfo) {
        // Off the route the core reports no turn, so only the distance to the destination is left.
        val distanceToShow = if (info.distToTurn.isValid) info.distToTurn else info.distToTarget
        distance.text = Utils.formatDistance(distance.context, distanceToShow)

        val hasStreet = !TextUtils.isEmpty(info.nextStreet)
        // INVISIBLE, not GONE: the turn box is positioned against the bar.
        UiUtils.visibleIf(hasStreet, streetFrame)
        if (hasStreet) {
            street.text = RoadShieldUtils.createStreetTextWithShields(
                info.nextStreet,
                info.nextStreetRoadShields,
                street.textSize,
            )
        }
    }
}
