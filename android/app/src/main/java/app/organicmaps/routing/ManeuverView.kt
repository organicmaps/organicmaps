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
import app.organicmaps.util.Utils

/**
 * Navigation maneuver card: the turn arrow with the distance and the street beside it, the lane
 * strip below, and a tab hanging below the card with the maneuver after this one
 * (see [RoutingInfo.hasNextNextTurn]).
 */
class ManeuverView(context: Context, attrs: AttributeSet?) : LinearLayout(context, attrs) {

    init {
        orientation = VERTICAL
        // The children cast the shadows, and they fall outside this view.
        clipChildren = false
        clipToPadding = false
        LayoutInflater.from(context).inflate(R.layout.view_maneuver, this, true)
    }

    private val card: View = ViewCompat.requireViewById(this, R.id.maneuver_card)
    private val cardPaddingTop = card.paddingTop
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
    private var fillToTop = false

    init {
        card.background = cardBackground
        updateCardShape()
    }

    override fun onRtlPropertiesChanged(layoutDirection: Int) {
        super.onRtlPropertiesChanged(layoutDirection)
        updateCardShape()
    }

    /** Square top when the card fills to the screen top, square bottom-start corner above the tab. */
    private fun updateCardShape() {
        val top = if (fillToTop) 0f else cornerRadius
        val bottomStart = if (UiUtils.isVisible(nextNextTurnFrame)) 0f else cornerRadius
        val isRtl = layoutDirection == LAYOUT_DIRECTION_RTL
        val bottomLeft = if (isRtl) cornerRadius else bottomStart
        val bottomRight = if (isRtl) bottomStart else cornerRadius
        cardBackground.cornerRadii = floatArrayOf(
            top,
            top,
            top,
            top,
            bottomRight,
            bottomRight,
            bottomLeft,
            bottomLeft,
        )
    }

    /** Fills the card to the screen top, behind the status bar, with the content padded by [topInset]. */
    fun setFillToTop(enabled: Boolean, topInset: Int) {
        if (fillToTop != enabled) {
            fillToTop = enabled
            updateCardShape()
        }
        card.setPadding(
            card.paddingLeft,
            cardPaddingTop + if (enabled) topInset else 0,
            card.paddingRight,
            card.paddingBottom,
        )
    }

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

    fun updateVehicle(info: RoutingInfo) {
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

        updateCommon(info)
        resetStreetLinesOnChange(listOf(info.nextStreet, showNextNextTurn, info.nextNextStreet, info.lanes != null))
    }

    fun updatePedestrian(info: RoutingInfo) {
        lanes.setLanes(null)
        turnImage.setImageResource(info.pedestrianDirection.turnRes)
        showNextNextTurnFrame(false)
        updateCommon(info)
        resetStreetLinesOnChange(listOf(info.nextStreet))
    }

    /** The card's corner above the tab follows the tab, so reshape only when it appears or goes. */
    private fun showNextNextTurnFrame(show: Boolean) {
        if (UiUtils.isVisible(nextNextTurnFrame) == show) {
            return
        }
        UiUtils.showIf(show, nextNextTurnFrame)
        updateCardShape()
    }

    private fun updateCommon(info: RoutingInfo) {
        // Off the route or while it is being rebuilt the core reports neither a turn nor street names,
        // so only the distance to the destination is left to show.
        val distanceToShow = if (info.distToTurn.isValid) info.distToTurn else info.distToTarget
        distance.text = Utils.formatDistance(context, distanceToShow)

        // The turn's target street, left blank when it is unnamed: the current road under a turn arrow
        // would read as the road to turn onto.
        val hasStreet = !TextUtils.isEmpty(info.nextStreet)
        // INVISIBLE, not GONE: keeps the row height so the card doesn't jump between maneuvers.
        UiUtils.visibleIf(hasStreet, street)
        if (hasStreet) {
            street.text = RoadShieldUtils.createStreetTextWithShields(
                info.nextStreet,
                info.nextStreetRoadShields,
                street.textSize,
            )
        }
    }
}
