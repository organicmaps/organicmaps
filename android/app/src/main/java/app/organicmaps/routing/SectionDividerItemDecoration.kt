package app.organicmaps.routing

import android.content.Context
import android.graphics.Canvas
import android.view.View
import androidx.core.graphics.drawable.toDrawable
import androidx.recyclerview.widget.RecyclerView
import app.organicmaps.R
import app.organicmaps.util.ThemeUtils

class SectionDividerItemDecoration(context: Context, private val sectionAdapter: RecyclerView.Adapter<*>) :
    RecyclerView.ItemDecoration() {
    private val divider = ThemeUtils.getColor(context, androidx.appcompat.R.attr.dividerHorizontal).toDrawable()
    private val heightPx = context.resources.getDimensionPixelSize(R.dimen.divider_height)
    private val insetStartPx = context.resources.getDimensionPixelSize(R.dimen.margin_double_and_half)

    override fun onDraw(canvas: Canvas, parent: RecyclerView, state: RecyclerView.State) {
        val lastPosition = sectionAdapter.itemCount - 1
        val rtl = parent.layoutDirection == View.LAYOUT_DIRECTION_RTL
        val left = parent.paddingLeft + if (rtl) 0 else insetStartPx
        val right = parent.width - parent.paddingRight - if (rtl) insetStartPx else 0
        for (i in 0 until parent.childCount) {
            val child = parent.getChildAt(i)
            val holder = parent.getChildViewHolder(child)
            if (holder?.bindingAdapter === sectionAdapter && holder.bindingAdapterPosition in 0 until lastPosition) {
                val top = child.bottom
                divider.setBounds(left, top, right, top + heightPx)
                divider.draw(canvas)
            }
        }
    }
}
