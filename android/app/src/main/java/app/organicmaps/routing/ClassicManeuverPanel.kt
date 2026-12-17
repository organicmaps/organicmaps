package app.organicmaps.routing

import android.view.View
import android.widget.ImageView
import android.widget.TextView
import androidx.core.graphics.Insets
import androidx.core.view.ViewCompat
import app.organicmaps.R
import app.organicmaps.sdk.routing.RoutingInfo
import app.organicmaps.sdk.widgets.lanes.LanesView
import app.organicmaps.util.UiUtils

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

    override fun showManeuver(show: Boolean) = UiUtils.visibleIf(show, turnContainer)

    override fun updateVehicle(info: RoutingInfo) {
        turnImage.setImageResource(info.carDirection.getTurnRes(info.exitNum))
        val showNextNextTurn = info.hasNextNextTurn()
        showNextNextTurnFrame(showNextNextTurn)
        if (showNextNextTurn) {
            nextNextTurnImage.setImageResource(info.nextCarDirection.turnRes)
        }
        lanes.setLanes(info.lanes, info.lanesTrimmedLeft, info.lanesTrimmedRight)
        showDistanceAndStreet(info, distance, street, streetFrame)
    }

    override fun updatePedestrian(info: RoutingInfo) {
        turnImage.setImageResource(info.pedestrianDirection.turnRes)
        showNextNextTurnFrame(false)
        lanes.setLanes(null)
        showDistanceAndStreet(info, distance, street, streetFrame)
    }

    // The tab hangs from the turn box, so the box drops its bottom corners while the tab is shown.
    private fun showNextNextTurnFrame(show: Boolean) {
        if (UiUtils.isVisible(nextNextTurnFrame) == show) {
            return
        }
        UiUtils.showIf(show, nextNextTurnFrame)
        turnFrame.setBackgroundResource(if (show) R.drawable.bg_nav_next_turn_top else R.drawable.bg_nav_next_turn)
    }
}
