package app.organicmaps.routing

import android.content.Context
import android.graphics.drawable.GradientDrawable
import android.text.TextUtils
import android.util.AttributeSet
import android.view.LayoutInflater
import android.view.View
import android.widget.ImageView
import android.widget.LinearLayout
import android.widget.TextView
import androidx.core.content.ContextCompat
import androidx.core.view.ViewCompat
import app.organicmaps.R
import app.organicmaps.sdk.routing.RoutingInfo
import app.organicmaps.sdk.widget.roadshield.RoadShieldUtils
import app.organicmaps.sdk.widgets.lanes.LanesView
import app.organicmaps.util.UiUtils

/**
 * Navigation maneuver card: the turn arrow with the distance and the street beside it, the lane
 * strip below, and a tab hanging below the card with the maneuver after this one
 * (see [RoutingInfo.hasNextNextTurn]).
 */
class ManeuverView(context: Context, attrs: AttributeSet?) :
    LinearLayout(context, attrs),
    ManeuverPanel {

    init {
        orientation = VERTICAL
        // The children cast the shadows, and they fall outside this view.
        clipChildren = false
        clipToPadding = false
        LayoutInflater.from(context).inflate(R.layout.view_maneuver, this, true)
    }

    private val cornerRadius = resources.getDimension(R.dimen.corner_radius_large)

    // Dark in both themes: the on_nav_card foreground colors are white regardless of the theme.
    private val cardBackground = GradientDrawable().apply {
        setColor(ContextCompat.getColor(context, R.color.nav_card_bg))
    }
    private val turnImage: ImageView = ViewCompat.requireViewById(this, R.id.maneuver_turn)
    private val distance: TextView = ViewCompat.requireViewById(this, R.id.maneuver_distance)
    private val street: TextView = ViewCompat.requireViewById(this, R.id.maneuver_street)
    private val lanes: LanesView = ViewCompat.requireViewById(this, R.id.maneuver_lanes)
    private val nextNextTurnFrame: View = ViewCompat.requireViewById(this, R.id.maneuver_next_next_turn_frame)
    private val nextNextTurnImage: ImageView =
        ViewCompat.requireViewById(nextNextTurnFrame, R.id.maneuver_next_next_turn)
    private val nextNextTurnStreet: TextView =
        ViewCompat.requireViewById(nextNextTurnFrame, R.id.maneuver_next_next_turn_street)
    private val streetMaxLines = street.maxLines
    private val nextNextTurnStreetMaxLines = nextNextTurnStreet.maxLines
    private var streetLinesContent: List<Any?>? = null

    init {
        ViewCompat.requireViewById<View>(this, R.id.maneuver_card).background = cardBackground
        updateCardShape()
    }

    override fun onRtlPropertiesChanged(layoutDirection: Int) {
        super.onRtlPropertiesChanged(layoutDirection)
        updateCardShape()
    }

    /** Square bottom-start corner above the tab. */
    private fun updateCardShape() {
        val bottomStart = if (UiUtils.isVisible(nextNextTurnFrame)) 0f else cornerRadius
        val isRtl = layoutDirection == LAYOUT_DIRECTION_RTL
        val bottomLeft = if (isRtl) cornerRadius else bottomStart
        val bottomRight = if (isRtl) bottomStart else cornerRadius
        cardBackground.cornerRadii = floatArrayOf(
            cornerRadius,
            cornerRadius,
            cornerRadius,
            cornerRadius,
            bottomRight,
            bottomRight,
            bottomLeft,
            bottomLeft,
        )
    }

    override fun showManeuver(show: Boolean) = UiUtils.visibleIf(show, this)

    fun dropStreetLine(): Boolean {
        val textView = listOf(nextNextTurnStreet, street).firstOrNull { it.isShown && it.lineCount > 1 }
            ?: return false
        textView.maxLines = textView.lineCount - 1
        return true
    }

    fun resetStreetLines() {
        street.maxLines = streetMaxLines
        nextNextTurnStreet.maxLines = nextNextTurnStreetMaxLines
    }

    // Lines dropped for a crowded maneuver come back with new content; the next layout drops them again if needed.
    private fun resetStreetLinesOnChange(content: List<Any?>) {
        if (content != streetLinesContent) {
            streetLinesContent = content
            resetStreetLines()
        }
    }

    override fun updateVehicle(info: RoutingInfo) {
        lanes.setLanes(info.lanes, info.lanesTrimmedLeft, info.lanesTrimmedRight)
        turnImage.setImageResource(info.carDirection.getTurnRes(info.exitNum))

        val showNextNextTurn = info.hasNextNextTurn()
        showNextNextTurnFrame(showNextNextTurn)
        if (showNextNextTurn) {
            nextNextTurnImage.setImageResource(info.nextCarDirection.turnRes)
            // A second maneuver that stays on the same street still needs its arrow, just not the name again.
            val showStreet = !TextUtils.isEmpty(info.nextNextStreet) && info.nextNextStreet != info.nextStreet
            UiUtils.showIf(showStreet, nextNextTurnStreet)
            if (showStreet) {
                nextNextTurnStreet.text = RoadShieldUtils.createStreetTextWithShields(
                    info.nextNextStreet,
                    info.nextNextStreetRoadShields,
                    nextNextTurnStreet.textSize,
                )
            }
        }

        updateDistanceAndStreet(info)
        resetStreetLinesOnChange(listOf(info.nextStreet, showNextNextTurn, info.nextNextStreet, info.lanes != null))
    }

    override fun updatePedestrian(info: RoutingInfo) {
        lanes.setLanes(null)
        turnImage.setImageResource(info.pedestrianDirection.turnRes)
        showNextNextTurnFrame(false)
        updateDistanceAndStreet(info)
        resetStreetLinesOnChange(listOf(info.nextStreet))
    }

    private fun updateDistanceAndStreet(info: RoutingInfo) {
        showDistanceAndStreet(info, distance, street)
        if (TextUtils.isEmpty(info.nextStreet)) {
            street.text = null
        }
    }

    /** The card's corner above the tab follows the tab, so reshape only when it appears or goes. */
    private fun showNextNextTurnFrame(show: Boolean) {
        if (UiUtils.isVisible(nextNextTurnFrame) == show) {
            return
        }
        UiUtils.showIf(show, nextNextTurnFrame)
        updateCardShape()
    }
}
