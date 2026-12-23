package app.organicmaps.settings

import android.content.Context
import android.os.Build
import android.util.AttributeSet
import android.view.View
import android.widget.RadioGroup
import androidx.annotation.StringRes
import androidx.appcompat.widget.TooltipCompat
import androidx.core.view.children
import androidx.core.view.isVisible
import androidx.preference.Preference
import androidx.preference.PreferenceViewHolder
import app.organicmaps.R
import app.organicmaps.sdk.util.Config.UiTheme

/** Picks the app theme with an inline segmented control. */
class ThemePreference(context: Context, attrs: AttributeSet?) : Preference(context, attrs) {
    var theme: UiTheme = UiTheme.LIGHT
        set(value) {
            field = value
            setSummary(value.titleRes)
        }

    init {
        layoutResource = R.layout.preference_settings_theme
        isPersistent = false
    }

    override fun onBindViewHolder(holder: PreferenceViewHolder) {
        super.onBindViewHolder(holder)

        // Only the segments are interactive. A non-selectable preference would also get a dimmed title.
        holder.itemView.isClickable = false
        holder.itemView.isFocusable = false

        val segments = holder.itemView.findViewById<RadioGroup>(R.id.theme_segments)
        segments.findViewById<View>(R.id.theme_system).isVisible = Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q
        segments.children.forEach { TooltipCompat.setTooltipText(it, it.contentDescription) }

        segments.setOnCheckedChangeListener(null)
        segments.check(theme.segmentId)
        segments.setOnCheckedChangeListener { _, checkedId ->
            val selected = UiTheme.entries.first { it.segmentId == checkedId }
            if (callChangeListener(selected)) theme = selected
        }
    }

    private val UiTheme.segmentId: Int
        get() = when (this) {
            UiTheme.SYSTEM -> R.id.theme_system
            UiTheme.LIGHT -> R.id.theme_light
            UiTheme.DARK -> R.id.theme_dark
            UiTheme.SCHEDULED -> R.id.theme_scheduled
        }

    @get:StringRes
    private val UiTheme.titleRes: Int
        get() = when (this) {
            UiTheme.SYSTEM -> R.string.follow_system
            UiTheme.LIGHT -> R.string.pref_appearance_light
            UiTheme.DARK -> R.string.pref_appearance_dark
            UiTheme.SCHEDULED -> R.string.pref_appearance_scheduled
        }
}
