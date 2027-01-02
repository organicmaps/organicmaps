package app.organicmaps.settings

import app.organicmaps.editor.LanguagesFragment
import app.organicmaps.sdk.editor.data.Language
import app.organicmaps.sdk.settings.MapLanguageCode

class MapLanguageFragment : LanguagesFragment() {

    override fun onLanguageSelected(language: Language) {
        MapLanguageCode.setMapLanguageCode(language.code)
        // The activity restores the previous toolbar title in onBackPressed().
        @Suppress("DEPRECATION")
        requireActivity().onBackPressed()
    }
}
