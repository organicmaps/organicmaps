package app.organicmaps.routing

import android.content.Context
import android.text.TextUtils
import android.util.AttributeSet
import android.view.LayoutInflater
import android.view.View
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.view.ViewCompat
import app.organicmaps.R
import app.organicmaps.sdk.routing.RoutingInfo
import app.organicmaps.sdk.widget.roadshield.RoadShieldUtils
import app.organicmaps.sdk.widgets.lanes.LanesView
import app.organicmaps.util.UiUtils
import app.organicmaps.util.Utils

/**
 * Self-contained navigation maneuver card.
 *
 * Top to bottom: a header row (distance on the left, turn arrow or lane strip on the right), the
 * street name, and a full-width bottom band with the maneuver after this one (see
 * [RoutingInfo.hasNextNextTurn]). Children are clipped to the rounded background so the
 * band follows the card's bottom corners.
 *
 * Call [updateVehicle] or [updatePedestrian] each navigation tick.
 */
class ManeuverView(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs) {

    init {
        orientation = VERTICAL
        // clipToOutline makes the shadow and the full-width bottom band follow the rounded corners.
        setBackgroundResource(R.drawable.bg_nav_maneuver_card)
        clipToOutline = true
        LayoutInflater.from(context).inflate(R.layout.view_maneuver, this, true)
    }

    private val turnImage: ImageView = ViewCompat.requireViewById(this, R.id.maneuver_turn)
    private val distance: TextView = ViewCompat.requireViewById(this, R.id.maneuver_distance)
    private val streetFrame: View = ViewCompat.requireViewById(this, R.id.maneuver_street_frame)
    private val street: TextView = ViewCompat.requireViewById(streetFrame, R.id.maneuver_street)
    private val lanes: LanesView = ViewCompat.requireViewById(this, R.id.maneuver_lanes)
    private val nextNextTurnFrame: View = ViewCompat.requireViewById(this, R.id.maneuver_next_next_turn_frame)
    private val nextNextTurnImage: ImageView =
        ViewCompat.requireViewById(nextNextTurnFrame, R.id.maneuver_next_next_turn)
    private val nextNextTurnStreet: TextView =
        ViewCompat.requireViewById(nextNextTurnFrame, R.id.maneuver_next_next_turn_street)
    private var fillToTop: Boolean? = null

    /** Fills the card to the screen top, behind the status bar, with the content padded by [topInset]. */
    fun setFillToTop(enabled: Boolean, topInset: Int) {
        if (fillToTop != enabled) {
            fillToTop = enabled
            setBackgroundResource(
                if (enabled) R.drawable.bg_nav_maneuver_card_top_square else R.drawable.bg_nav_maneuver_card,
            )
            // Square-top corners aren't uniform, so clipToOutline can't round the bottom — the drawables do.
            clipToOutline = !enabled
        }
        setPaddingRelative(0, if (enabled) topInset else 0, 0, 0)
    }

    fun updateVehicle(info: RoutingInfo) {
        lanes.setLanes(info.lanes, info.lanesTrimmedLeft, info.lanesTrimmedRight)
        val lanesVisible = !info.lanes.isNullOrEmpty()
        UiUtils.showIf(!lanesVisible, turnImage)
        if (!lanesVisible) {
            turnImage.setImageResource(info.carDirection.getTurnRes(info.exitNum))
        }

        val showNextNextTurn = info.hasNextNextTurn()
        UiUtils.showIf(showNextNextTurn, nextNextTurnFrame)
        if (showNextNextTurn) {
            nextNextTurnImage.setImageResource(info.nextCarDirection.turnRes)
            // A second maneuver that stays on the same street still needs its arrow, just not the name again.
            if (info.nextNextStreet == info.nextStreet) {
                nextNextTurnStreet.text = null
            } else {
                nextNextTurnStreet.text = RoadShieldUtils.createStreetTextWithShields(
                    info.nextNextStreet,
                    info.nextNextStreetRoadShields,
                    nextNextTurnStreet.textSize,
                )
            }
        }

        updateCommon(info)
    }

    fun updatePedestrian(info: RoutingInfo) {
        lanes.setLanes(null)
        UiUtils.show(turnImage)
        turnImage.setImageResource(info.pedestrianDirection.turnRes)
        UiUtils.hide(nextNextTurnFrame)
        updateCommon(info)
    }

    private fun updateCommon(info: RoutingInfo) {
        // No imminent turn (long straight / just recalculated): fall back to distance-to-destination.
        val hasTurn = info.distToTurn.isValid
        distance.text = Utils.formatDistance(context, if (hasTurn) info.distToTurn else info.distToTarget)

        // The turn's target street, left blank when it is unnamed: the current road under a turn arrow
        // would read as the road to turn onto. With no turn ahead, name the road being driven instead.
        var streetName = if (hasTurn) info.nextStreet else info.currentStreet
        var shields = if (hasTurn) info.nextStreetRoadShields else null
        if (!hasTurn && TextUtils.isEmpty(streetName)) {
            streetName = info.nextStreet
            shields = info.nextStreetRoadShields
        }

        val hasStreet = !TextUtils.isEmpty(streetName)
        // INVISIBLE, not GONE: keeps the row height so the card doesn't jump between maneuvers.
        UiUtils.visibleIf(hasStreet, streetFrame)
        if (hasStreet) {
            street.text = RoadShieldUtils.createStreetTextWithShields(streetName, shields, street.textSize)
        }
    }
}
