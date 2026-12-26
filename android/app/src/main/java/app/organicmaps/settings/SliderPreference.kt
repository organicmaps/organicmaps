package app.organicmaps.settings

import android.content.Context
import android.util.AttributeSet
import android.widget.TextView
import androidx.preference.Preference
import androidx.preference.PreferenceViewHolder
import app.organicmaps.R
import com.google.android.material.slider.Slider

/** Picks an integer with a slider and shows it next to the title. */
class SliderPreference(context: Context, attrs: AttributeSet?) : Preference(context, attrs) {
    var valueFrom = 0
    var valueTo = 100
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

        (holder.findViewById(R.id.slider_value) as TextView).text = value.toString()

        val slider = holder.findViewById(R.id.slider) as Slider
        slider.contentDescription = title
        slider.clearOnChangeListeners()
        slider.valueFrom = valueFrom.toFloat()
        slider.valueTo = valueTo.toFloat()
        slider.value = value.toFloat()
        slider.addOnChangeListener { _, newValue, fromUser ->
            if (fromUser && callChangeListener(newValue.toInt())) value = newValue.toInt()
        }
    }
}
