package app.organicmaps.car.intent

import app.organicmaps.car.R
import app.organicmaps.intent.geo.handlers.DefaultVoiceActionHandler
import app.organicmaps.intent.geo.handlers.VoiceActionHandler
import app.organicmaps.sdk.sound.TtsPlayer

/** Mutes the voice guidance. Spoken answers need phrases in the voice language, which aren't available. */
internal class CarVoiceActionHandler(private val context: CarIntentContext) :
    VoiceActionHandler by DefaultVoiceActionHandler() {
    override fun processVoiceGuidanceAction(enable: Boolean) {
        // Like the voice button of the guidance: without a usable voice there is nothing to unmute.
        val state = TtsPlayer.getState()
        if (enable && (state == TtsPlayer.State.UNAVAILABLE || state == TtsPlayer.State.NEEDS_LANGUAGE)) {
            context.showToast(R.string.pref_tts_unavailable)
            return
        }
        TtsPlayer.setEnabled(enable)
    }
}
