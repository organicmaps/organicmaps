package app.organicmaps.widget

import android.content.Context
import android.util.AttributeSet
import android.view.View
import android.view.ViewGroup
import android.view.ViewTreeObserver
import androidx.appcompat.widget.Toolbar
import androidx.core.view.children
import app.organicmaps.R

/** A flat toolbar which gets a shadow while its next sibling, or anything inside it, is scrolled down. */
class LiftOnScrollToolbar(context: Context, attrs: AttributeSet?) :
    Toolbar(context, attrs),
    ViewTreeObserver.OnScrollChangedListener,
    ViewTreeObserver.OnGlobalLayoutListener {
    private val liftedElevation = resources.getDimension(R.dimen.appbar_elevation)
    private var isLifted = false

    override fun onAttachedToWindow() {
        super.onAttachedToWindow()
        viewTreeObserver.addOnScrollChangedListener(this)
        viewTreeObserver.addOnGlobalLayoutListener(this)
    }

    override fun onDetachedFromWindow() {
        viewTreeObserver.removeOnScrollChangedListener(this)
        viewTreeObserver.removeOnGlobalLayoutListener(this)
        super.onDetachedFromWindow()
    }

    override fun onScrollChanged() = update()

    override fun onGlobalLayout() = update()

    private fun update() {
        val siblings = parent as ViewGroup
        val content = siblings.getChildAt(siblings.indexOfChild(this) + 1)
        val isScrolled = content.isScrolledDown()
        if (isScrolled == isLifted) return
        isLifted = isScrolled
        animate().translationZ(if (isScrolled) liftedElevation else 0f).setDuration(LIFT_MS)
    }

    private fun View.isScrolledDown(): Boolean = when {
        canScrollVertically(-1) -> true
        canScrollVertically(1) -> false
        this is ViewGroup -> children.any { it.isScrolledDown() }
        else -> false
    }

    private companion object {
        const val LIFT_MS = 150L
    }
}
