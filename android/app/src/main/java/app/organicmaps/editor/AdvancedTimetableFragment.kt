package app.organicmaps.editor

import android.os.Bundle
import android.view.LayoutInflater
import android.view.View
import android.view.ViewGroup
import android.webkit.WebView
import android.widget.TextView
import androidx.core.view.isVisible
import androidx.core.widget.doAfterTextChanged
import app.organicmaps.R
import app.organicmaps.base.BaseMwmFragment
import app.organicmaps.sdk.editor.OpeningHours
import app.organicmaps.sdk.util.Constants
import app.organicmaps.util.InputUtils
import app.organicmaps.util.tint
import com.google.android.material.textfield.TextInputEditText

class AdvancedTimetableFragment :
    BaseMwmFragment(),
    TimetableProvider {
    private var draft: String? = null
    private var saveButton: View? = null

    override fun onCreateView(inflater: LayoutInflater, container: ViewGroup?, savedInstanceState: Bundle?): View =
        inflater.inflate(R.layout.fragment_timetable_advanced, container, false)

    override fun onViewCreated(view: View, savedInstanceState: Bundle?) {
        super.onViewCreated(view, savedInstanceState)
        val container = requireParentFragment() as TimetableContainerFragment
        val save = container.requireParentFragment().requireView().findViewById<View>(R.id.save)
        saveButton = save
        val input = view.findViewById<TextInputEditText>(R.id.et__timetable)
        input.doAfterTextChanged {
            val text = it.toString()
            draft = text
            save.isEnabled = OpeningHours.nativeIsTimetableStringValid(text)
            container.onTimetableChanged(text)
        }
        input.setText(draft)
        input.requestFocus()
        InputUtils.showKeyboard(input)

        val example = view.findViewById<WebView>(R.id.wv__examples)
        example.settings.javaScriptEnabled = true
        example.loadUrl(Constants.Url.OPENING_HOURS_MANUAL)
        val title = view.findViewById<TextView>(R.id.tv__examples_title)

        fun showExample(show: Boolean) {
            example.isVisible = show
            val arrow = if (show) R.drawable.ic_expand_less else R.drawable.ic_expand_more
            val accent = androidx.appcompat.R.attr.colorAccent
            title.setCompoundDrawablesRelativeWithIntrinsicBounds(
                view.context.tint(R.drawable.ic_type_text, accent),
                null,
                view.context.tint(arrow, accent),
                null,
            )
        }
        showExample(false)
        view.findViewById<View>(R.id.examples).setOnClickListener { showExample(!example.isVisible) }
    }

    override fun getTimetables(): String? = draft

    override fun setTimetables(timetables: String?) {
        draft = timetables
    }

    override fun onDestroyView() {
        // The toolbar outlives this draft and its validation.
        saveButton?.isEnabled = true
        saveButton = null
        super.onDestroyView()
    }
}
