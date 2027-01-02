package app.organicmaps.settings

import android.content.Context
import android.util.AttributeSet
import android.view.KeyEvent
import android.widget.TextView
import androidx.preference.Preference
import androidx.preference.PreferenceViewHolder
import app.organicmaps.R
import app.organicmaps.sdk.util.StringUtils
import com.google.android.material.slider.Slider

/** Picks a percentage with a slider and shows it next to the title. */
class SliderPreference(context: Context, attrs: AttributeSet?) : Preference(context, attrs) {
    var value = 0
        set(value) {
            if (field == value) return
            field = value
            notifyChanged()
        }

    init {
        layoutResource = R.layout.preference_settings_slider
        isPersistent = false
    }

    override fun onBindViewHolder(holder: PreferenceViewHolder) {
        super.onBindViewHolder(holder)

        (holder.findViewById(R.id.slider_value) as TextView).text = StringUtils.formatUsingSystemLocale("%d", value)

        val slider = holder.findViewById(R.id.slider) as Slider
        slider.contentDescription = title
        // Arrows adjust the value from the focused row too, as the stock SeekBarPreference does.
        holder.itemView.setOnKeyListener { _, key, event ->
            (key == KeyEvent.KEYCODE_DPAD_LEFT || key == KeyEvent.KEYCODE_DPAD_RIGHT) && slider.dispatchKeyEvent(event)
        }
        slider.clearOnChangeListeners()
        slider.value = value.toFloat()
        slider.addOnChangeListener { _, newValue, fromUser ->
            if (fromUser && callChangeListener(newValue.toInt())) value = newValue.toInt()
        }
    }
}
