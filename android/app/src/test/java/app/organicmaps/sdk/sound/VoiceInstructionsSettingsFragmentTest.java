package app.organicmaps.sdk.sound;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.app.Application;
import android.speech.tts.TextToSpeech;
import androidx.appcompat.app.AppCompatActivity;
import androidx.preference.ListPreference;
import androidx.preference.TwoStatePreference;
import app.organicmaps.R;
import app.organicmaps.sdk.util.Config.TTS;
import app.organicmaps.settings.VoiceInstructionsSettingsFragment;
import java.util.Map;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 28, application = Application.class, shadows = VoiceInstructionsSettingsFragmentTest.MissingVoice.class)
public class VoiceInstructionsSettingsFragmentTest
{
  @Implements(value = TtsPlayer.class, isInAndroidSdk = false)
  public static class MissingVoice
  {
    @Implementation
    protected static TtsPlayer.State getState()
    {
      return TtsPlayer.State.NEEDS_LANGUAGE;
    }

    @Implementation
    protected void refreshLanguages()
    {}

    @Implementation
    protected Map<String, LanguageData> getLanguages()
    {
      final TextToSpeech engine = mock(TextToSpeech.class);
      when(engine.isLanguageAvailable(any())).thenReturn(TextToSpeech.LANG_MISSING_DATA);
      return Map.of("en", new LanguageData("en", "English", engine));
    }
  }

  @Test
  public void enablingWithoutAVoiceOffersLanguageSelectionOnly()
  {
    try (var config = mockStatic(TTS.class); var controller = Robolectric.buildActivity(AppCompatActivity.class))
    {
      final var activity = controller.get();
      activity.setTheme(R.style.MwmTheme);
      controller.setup();
      final var screen = new VoiceInstructionsSettingsFragment();
      activity.getSupportFragmentManager().beginTransaction().replace(android.R.id.content, screen).commitNow();

      final TwoStatePreference voice = screen.getPreference(activity.getString(R.string.pref_tts_enabled));
      voice.performClick();
      assertFalse(voice.isChecked());
      final ListPreference languages = screen.getPreference(activity.getString(R.string.pref_tts_language));
      assertTrue(languages.isVisible());
      assertFalse(screen.getPreference(activity.getString(R.string.pref_tts_test_voice)).isVisible());
      assertFalse(screen.getPreference(activity.getString(R.string.pref_tts_volume)).isVisible());
      assertFalse(screen.getPreference(activity.getString(R.string.pref_tts_street_names)).isVisible());

      final CharSequence code = languages.getEntryValues()[0];
      shadowOf(activity.getApplication()).checkActivities(true);
      assertFalse(languages.callChangeListener(code));
      config.verify(() -> TTS.setLanguageToInstall("en"), never());

      shadowOf(activity.getApplication()).checkActivities(false);
      assertFalse(languages.callChangeListener(code));
      assertEquals(TextToSpeech.Engine.ACTION_INSTALL_TTS_DATA,
                   shadowOf(activity).getNextStartedActivity().getAction());
      config.verify(() -> TTS.setLanguageToInstall("en"));
    }
  }
}
