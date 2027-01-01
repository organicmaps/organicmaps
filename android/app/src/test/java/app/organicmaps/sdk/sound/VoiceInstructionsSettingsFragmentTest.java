package app.organicmaps.sdk.sound;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.speech.tts.TextToSpeech;
import androidx.appcompat.app.AppCompatActivity;
import androidx.preference.TwoStatePreference;
import app.organicmaps.R;
import app.organicmaps.sdk.util.Config.TTS;
import app.organicmaps.settings.VoiceInstructionsSettingsFragment;
import java.util.List;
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
    protected List<LanguageData> refreshLanguages() throws LanguageData.NotAvailableException
    {
      final TextToSpeech engine = mock(TextToSpeech.class);
      when(engine.isLanguageAvailable(any())).thenReturn(TextToSpeech.LANG_MISSING_DATA);
      return List.of(new LanguageData("en", "English", engine));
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
      assertTrue(screen.getPreference(activity.getString(R.string.pref_tts_language)).isVisible());
      assertFalse(screen.getPreference(activity.getString(R.string.pref_tts_test_voice)).isVisible());
      assertFalse(screen.getPreference(activity.getString(R.string.pref_tts_volume)).isVisible());
      assertFalse(screen.getPreference(activity.getString(R.string.pref_tts_street_names)).isVisible());
    }
  }
}
