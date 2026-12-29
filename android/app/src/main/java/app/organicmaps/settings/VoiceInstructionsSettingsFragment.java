package app.organicmaps.settings;

import android.content.ActivityNotFoundException;
import android.content.Intent;
import android.content.res.Configuration;
import android.os.Bundle;
import android.speech.tts.TextToSpeech;
import android.text.Spannable;
import android.text.SpannableString;
import android.text.style.ClickableSpan;
import android.text.style.ForegroundColorSpan;
import android.view.View;
import android.widget.Toast;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.StringRes;
import androidx.core.content.ContextCompat;
import androidx.preference.ListPreference;
import androidx.preference.Preference;
import androidx.preference.SeekBarPreference;
import androidx.preference.TwoStatePreference;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.settings.SpeedCameraMode;
import app.organicmaps.sdk.sound.LanguageData;
import app.organicmaps.sdk.sound.TtsPlayer;
import app.organicmaps.sdk.util.Config;
import app.organicmaps.util.UiUtils;
import app.organicmaps.util.Utils;
import java.util.Arrays;
import java.util.Collections;
import java.util.List;
import java.util.Map;

public class VoiceInstructionsSettingsFragment extends BaseXmlSettingsFragment
{
  @NonNull
  @SuppressWarnings("NotNullFieldNotInitialized")
  private TwoStatePreference mTtsPrefEnabled;
  @NonNull
  @SuppressWarnings("NotNullFieldNotInitialized")
  private ListPreference mTtsPrefLanguages;
  @NonNull
  @SuppressWarnings("NotNullFieldNotInitialized")
  private SeekBarPreference mTtsVolume;
  @NonNull
  @SuppressWarnings("NotNullFieldNotInitialized")
  private TwoStatePreference mTtsPrefStreetNames;
  @NonNull
  @SuppressWarnings("NotNullFieldNotInitialized")
  private Preference mTtsLangInfo;
  @NonNull
  @SuppressWarnings("NotNullFieldNotInitialized")
  private Preference mTtsVoiceTest;

  @Nullable
  private List<String> mTestPhrases;
  private int mTestPhraseIndex;

  private final Runnable mTtsStateListener = this::updateTts;

  private final Preference.OnPreferenceChangeListener mEnabledListener = (preference, newValue) ->
  {
    final boolean enabled = (Boolean) newValue;
    if (enabled && !TtsPlayer.getState().isReady())
    {
      // Let the user install a voice before enabling playback.
      mTtsPrefLanguages.setVisible(true);
      return false;
    }

    TtsPlayer.setEnabled(enabled);
    return true;
  };

  private final Preference.OnPreferenceChangeListener mLangListener = (preference, newValue) ->
  {
    // The engine can change while the picker is open.
    final LanguageData lang = TtsPlayer.INSTANCE.getLanguages().get(newValue);
    if (lang == null)
      return false;

    if (lang.isDownloaded())
    {
      if (!TtsPlayer.INSTANCE.selectLanguage(lang))
        Toast.makeText(requireContext(), R.string.pref_tts_unavailable, Toast.LENGTH_LONG).show();
    }
    else if (startTtsActivity(new Intent(TextToSpeech.Engine.ACTION_INSTALL_TTS_DATA), R.string.pref_tts_unavailable))
      Config.TTS.setLanguageToInstall(lang.internalCode);

    // Only the engine can confirm the selection.
    return false;
  };

  private boolean startTtsActivity(@NonNull Intent intent, @StringRes int error)
  {
    try
    {
      startActivity(intent);
      return true;
    }
    catch (ActivityNotFoundException e)
    {
      Toast.makeText(requireContext(), error, Toast.LENGTH_LONG).show();
      return false;
    }
  }

  @Override
  protected int getXmlResources()
  {
    return R.xml.prefs_voice_instructions;
  }

  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);

    mTtsPrefEnabled = getPreference(getString(R.string.pref_tts_enabled));
    mTtsPrefLanguages = getPreference(getString(R.string.pref_tts_language));
    mTtsPrefStreetNames = getPreference(getString(R.string.pref_tts_street_names));
    mTtsLangInfo = getPreference(getString(R.string.pref_tts_info));
    mTtsPrefEnabled.setOnPreferenceChangeListener(mEnabledListener);
    mTtsPrefLanguages.setOnPreferenceChangeListener(mLangListener);
    mTtsPrefStreetNames.setOnPreferenceChangeListener((preference, newValue) -> {
      Config.TTS.setAnnounceStreets((Boolean) newValue);
      return true;
    });
    mTtsLangInfo.setOnPreferenceClickListener(preference -> {
      Utils.openUrl(requireContext(), getString(R.string.google_play_tts_link));
      return false;
    });

    getPreference(getString(R.string.pref_tts_open_system_settings)).setOnPreferenceClickListener(pref -> {
      final Intent intent = new Intent("com.android.settings.TTS_SETTINGS").setFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
      return startTtsActivity(intent, R.string.pref_tts_no_system_tts);
    });

    mTtsVoiceTest = getPreference(getString(R.string.pref_tts_test_voice));
    mTtsVoiceTest.setOnPreferenceClickListener(pref -> {
      if (mTestPhrases == null)
      {
        // Preview text follows the selected voice language, which can differ from the UI language.
        final Configuration config = new Configuration(getResources().getConfiguration());
        config.setLocale(TtsPlayer.INSTANCE.getSelectedLanguage().locale);
        mTestPhrases = Arrays.asList(
            requireContext().createConfigurationContext(config).getResources().getStringArray(R.array.app_tips));
        Collections.shuffle(mTestPhrases);
        mTestPhraseIndex = 0;
      }
      Utils.showSnackbar(view, getString(R.string.pref_tts_playing_test_voice));
      TtsPlayer.INSTANCE.speak(mTestPhrases.get(mTestPhraseIndex));
      mTestPhraseIndex = (mTestPhraseIndex + 1) % mTestPhrases.size();
      return true;
    });

    initVolume();
    initTtsLangInfoLink();
    initSpeedCamerasPrefs();
  }

  @Override
  public void onResume()
  {
    super.onResume();
    TtsPlayer.INSTANCE.refreshLanguages();
    updateTts();
    TtsPlayer.addStateChangedListener(mTtsStateListener);
  }

  @Override
  public void onPause()
  {
    TtsPlayer.removeStateChangedListener(mTtsStateListener);
    super.onPause();
  }

  private void updateTts()
  {
    final Map<String, LanguageData> languages = TtsPlayer.INSTANCE.getLanguages();
    mTtsPrefEnabled.setEnabled(!languages.isEmpty());
    mTtsPrefEnabled.setSummary(languages.isEmpty() ? getText(R.string.pref_tts_unavailable) : null);

    final CharSequence[] entries = new CharSequence[languages.size()];
    int i = 0;
    for (LanguageData lang : languages.values())
      entries[i++] = lang.name;
    mTtsPrefLanguages.setEntries(entries);
    mTtsPrefLanguages.setEntryValues(languages.keySet().toArray(new String[0]));

    final LanguageData lang = TtsPlayer.INSTANCE.getSelectedLanguage();
    mTestPhrases = null;
    mTtsPrefLanguages.setSummary(lang == null ? null : lang.name);
    mTtsPrefLanguages.setValue(lang == null ? null : lang.internalCode);
    final boolean enabled = TtsPlayer.isEnabled();
    mTtsPrefEnabled.setChecked(enabled);
    mTtsPrefLanguages.setVisible(enabled);
    mTtsPrefStreetNames.setVisible(enabled);
    mTtsVolume.setVisible(enabled);
    mTtsVoiceTest.setVisible(enabled);
    updateGoogleTtsInfoSummary(enabled);
  }

  @SuppressWarnings("ConstantConditions")
  private void initVolume()
  {
    mTtsVolume = getPreference(getString(R.string.pref_tts_volume));
    mTtsVolume.setMin((int) (Config.TTS.Defaults.VOLUME_MIN * 100));
    mTtsVolume.setMax((int) (Config.TTS.Defaults.VOLUME_MAX * 100));
    mTtsVolume.setUpdatesContinuously(true);
    mTtsVolume.setOnPreferenceClickListener(preference -> {
      setTtsVolume(Config.TTS.Defaults.VOLUME);
      return true;
    });
    mTtsVolume.setOnPreferenceChangeListener((preference, newValue) -> {
      setTtsVolume(((float) ((int) newValue)) / 100);
      return true;
    });
    setTtsVolume(TtsPlayer.INSTANCE.getVolume());
  }

  private void setTtsVolume(final float volume)
  {
    final int volumeInt = (int) (volume * 100);
    mTtsVolume.setValue(volumeInt);
    mTtsVolume.setSummary(Integer.toString(volumeInt));
    TtsPlayer.INSTANCE.setVolume(volume);
  }

  private void updateGoogleTtsInfoSummary(boolean enabled)
  {
    final String gpText = "Google Play";
    final String text =
        getString(enabled ? R.string.prefs_languages_information : R.string.prefs_languages_information_off);
    final int gpTextStart = text.indexOf(gpText);
    final int gpTextEnd = gpTextStart + gpText.length();
    final Spannable link = new SpannableString(text);
    if (gpTextStart != -1)
    {
      link.setSpan(new ClickableSpan() {
        @Override
        public void onClick(@NonNull View widget)
        {
          // Do nothing. We just want to highlight the text.
        }
      }, gpTextStart, gpTextEnd, 0);
    }
    mTtsLangInfo.setSummary(link);
  }

  private void initTtsLangInfoLink()
  {
    final Preference ttsLangInfoLink = getPreference(getString(R.string.pref_tts_info_link));
    final String ttsLinkText = getString(R.string.prefs_languages_information_off_link);
    final Spannable link = new SpannableString(ttsLinkText + "↗");
    // Set link color.
    link.setSpan(
        new ForegroundColorSpan(ContextCompat.getColor(
            requireContext(), UiUtils.getStyledResourceId(requireContext(), androidx.appcompat.R.attr.colorAccent))),
        0, ttsLinkText.length(), 0);
    ttsLangInfoLink.setSummary(link);

    final String ttsInfoUrl = requireActivity().getString(R.string.tts_info_link);
    ttsLangInfoLink.setOnPreferenceClickListener(preference -> {
      Utils.openUrl(requireContext(), ttsInfoUrl);
      return false;
    });
  }

  private void initSpeedCamerasPrefs()
  {
    final ListPreference pref = getPreference(getString(R.string.pref_tts_speed_cameras));
    pref.setSummary(pref.getEntry());
    pref.setOnPreferenceChangeListener((preference, newValue) -> {
      final String speedCamModeValue = (String) newValue;
      final SpeedCameraMode newCamMode = SpeedCameraMode.valueOf(speedCamModeValue);
      final CharSequence summary = pref.getEntries()[newCamMode.ordinal()];
      pref.setSummary(summary);
      if (pref.getValue().equals(newValue))
        return true;

      onSpeedCamerasPrefChanged(newCamMode);
      return true;
    });
  }

  private void onSpeedCamerasPrefChanged(@NonNull SpeedCameraMode newCamMode)
  {
    Framework.setSpeedCamerasMode(newCamMode);
  }
}
