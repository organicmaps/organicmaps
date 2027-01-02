package app.organicmaps.settings

import android.content.Context
import android.graphics.Canvas
import android.graphics.Outline
import android.graphics.Paint
import android.graphics.Rect
import android.view.View
import android.view.ViewOutlineProvider
import androidx.core.graphics.withClip
import androidx.core.view.children
import androidx.preference.PreferenceCategory
import androidx.preference.PreferenceGroup
import androidx.preference.PreferenceViewHolder
import androidx.recyclerview.widget.RecyclerView
import app.organicmaps.R
import com.google.android.material.color.MaterialColors
import kotlin.math.roundToInt

/** Draws every run of rows between preference category headers as one rounded card. */
class SettingsCardDecoration @JvmOverloads constructor(context: Context, private val screen: PreferenceGroup? = null) :
    RecyclerView.ItemDecoration() {
    private val margin = context.resources.getDimensionPixelSize(R.dimen.margin_base)
    private val rowPadding = getRowPadding(context)
    private val radius = context.resources.getDimension(R.dimen.settings_card_corner_radius)
    private val dividerHeight = context.resources.getDimensionPixelSize(R.dimen.divider_height)
    private val cardPaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
        color = MaterialColors.getColor(context, R.attr.cardBackground, TAG)
    }
    private val dividerPaint = Paint().apply {
        color = MaterialColors.getColor(context, androidx.appcompat.R.attr.dividerHorizontal, TAG)
    }
    private val cardAlpha = cardPaint.alpha
    private val dividerAlpha = dividerPaint.alpha

    private val middleOutline = CardOutline(isFirst = false, isLast = false)
    private val firstOutline = CardOutline(isFirst = true, isLast = false)
    private val lastOutline = CardOutline(isFirst = false, isLast = true)
    private val singleOutline = CardOutline(isFirst = true, isLast = true)

    // All headers share one layout and thus one view type, which also identifies the off-screen ones.
    private var headerViewType = RecyclerView.INVALID_TYPE

    override fun getItemOffsets(outRect: Rect, view: View, parent: RecyclerView, state: RecyclerView.State) {
        if (parent.isHeader(view)) return
        val position = parent.getChildAdapterPosition(view)
        outRect.left = margin
        outRect.right = margin
        if (position == 0) outRect.top = margin
        if (position == state.itemCount - 1) outRect.bottom = margin
    }

    override fun onDraw(canvas: Canvas, parent: RecyclerView, state: RecyclerView.State) {
        for (child in parent.children) {
            if (parent.isHeader(child)) continue
            val position = parent.getChildAdapterPosition(child)
            // Rows which are being removed have no position and fade out as the middle of a card.
            val isAttached = position != RecyclerView.NO_POSITION
            drawRow(
                canvas = canvas,
                row = child,
                isFirst = isAttached && parent.isCardEdge(position - 1),
                isLast = isAttached && parent.isCardEdge(position + 1),
            )
        }
    }

    // Only categories allow a divider above. The view id is unusable: Preference resets it on binding.
    private fun RecyclerView.isHeader(view: View): Boolean = getChildViewHolder(view).isHeader

    private val RecyclerView.ViewHolder.isHeader: Boolean
        get() = (this as? PreferenceViewHolder)?.isDividerAllowedAbove == true

    private fun RecyclerView.isCardEdge(neighbor: Int): Boolean {
        val adapter = adapter ?: return true
        if (neighbor !in 0 until adapter.itemCount) return true
        // The adapter allocates on every view type request, so it is asked only about the off-screen rows.
        layoutManager?.findViewByPosition(neighbor)?.let { return isHeader(it) }
        if (headerViewType == RecyclerView.INVALID_TYPE) headerViewType = findHeaderViewType(adapter)
        return adapter.getItemViewType(neighbor) == headerViewType
    }

    // A list restored at its scroll position may have no header on screen to take the type from.
    private fun findHeaderViewType(adapter: RecyclerView.Adapter<*>): Int {
        val screen = screen ?: return RecyclerView.INVALID_TYPE
        val positions = adapter as PreferenceGroup.PreferencePositionCallback
        for (i in 0 until screen.preferenceCount) {
            val category = screen.getPreference(i) as? PreferenceCategory ?: continue
            val position = positions.getPreferenceAdapterPosition(category)
            if (position != RecyclerView.NO_POSITION) return adapter.getItemViewType(position)
        }
        return RecyclerView.INVALID_TYPE
    }

    private fun drawRow(canvas: Canvas, row: View, isFirst: Boolean, isLast: Boolean) {
        val outline = when {
            isFirst && isLast -> singleOutline
            isFirst -> firstOutline
            isLast -> lastOutline
            else -> middleOutline
        }
        // Clips the row's ripple by the card corners.
        if (row.outlineProvider !== outline) {
            row.outlineProvider = outline
            row.clipToOutline = true
        }

        cardPaint.alpha = (cardAlpha * row.alpha).roundToInt()
        dividerPaint.alpha = (dividerAlpha * row.alpha).roundToInt()

        val left = row.x
        val top = row.y
        val right = left + row.width
        val bottom = top + row.height
        canvas.withClip(left, top, right, bottom) {
            drawRoundRect(
                left,
                if (isFirst) top else top - radius,
                right,
                if (isLast) bottom else bottom + radius,
                radius,
                radius,
                cardPaint,
            )
            if (!isFirst) drawRect(left + rowPadding, top, right - rowPadding, top + dividerHeight, dividerPaint)
        }
    }

    // Square corners are the rounded ones moved outside of the row: an arbitrary path can't clip a view.
    private inner class CardOutline(private val isFirst: Boolean, private val isLast: Boolean) : ViewOutlineProvider() {
        override fun getOutline(view: View, outline: Outline) {
            val overflow = radius.roundToInt()
            outline.setRoundRect(
                0,
                if (isFirst) 0 else -overflow,
                view.width,
                if (isLast) view.height else view.height + overflow,
                radius,
            )
        }
    }

    private companion object {
        const val TAG = "SettingsCardDecoration"

        // The rows take their side padding from the theme, where it is wider on tablets.
        fun getRowPadding(context: Context): Int {
            val attrs = context.obtainStyledAttributes(intArrayOf(android.R.attr.listPreferredItemPaddingStart))
            val padding = attrs.getDimensionPixelSize(0, 0)
            attrs.recycle()
            return padding
        }
    }
}
