package app.organicmaps.settings;

import android.app.Activity;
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
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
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
import java.util.HashMap;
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

  @NonNull
  private final Map<String, LanguageData> mLanguages = new HashMap<>();
  @Nullable
  private LanguageData mCurrentLanguage;
  private String mSelectedLanguage;

  private final ActivityResultLauncher<Intent> startInstallDataIntentForResult =
      registerForActivityResult(new ActivityResultContracts.StartActivityForResult(), activityResult -> {
        if (activityResult.getResultCode() == Activity.RESULT_OK)
        {
          onInstallDataResult();
        }
      });

  private final Preference.OnPreferenceChangeListener mEnabledListener = (preference, newValue) ->
  {
    final boolean enabled = (Boolean) newValue;
    if (enabled && mCurrentLanguage == null)
    {
      // Let the user install a voice before enabling playback.
      mTtsPrefLanguages.setVisible(true);
      return false;
    }

    TtsPlayer.setEnabled(enabled);
    updateVoiceOptions(enabled);
    return true;
  };

  private final Preference.OnPreferenceChangeListener mLangListener = (preference, newValue) ->
  {
    if (newValue == null)
      return false;

    mSelectedLanguage = (String) newValue;
    final LanguageData lang = mLanguages.get(mSelectedLanguage);
    if (lang == null)
      return false;

    if (lang.downloaded)
      setLanguage(lang);
    else
      UiUtils.startActivityForResult(startInstallDataIntentForResult,
                                     new Intent(TextToSpeech.Engine.ACTION_INSTALL_TTS_DATA));

    return false;
  };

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

    Preference mTtsOpenSystemSettings = getPreference(getString(R.string.pref_tts_open_system_settings));
    mTtsOpenSystemSettings.setOnPreferenceClickListener(pref -> {
      try
      {
        final Intent intent =
            new Intent().setAction("com.android.settings.TTS_SETTINGS").setFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        startActivity(intent);
        return true;
      }
      catch (ActivityNotFoundException e)
      {
        CharSequence noTtsSettingString = getString(R.string.pref_tts_no_system_tts);
        Toast.makeText(super.getSettingsActivity(), noTtsSettingString, Toast.LENGTH_LONG).show();
        return false;
      }
    });

    mTtsVoiceTest = getPreference(getString(R.string.pref_tts_test_voice));
    mTtsVoiceTest.setOnPreferenceClickListener(pref -> {
      if (mTestPhrases == null)
      {
        // Preview text follows the selected voice language, which can differ from the UI language.
        final Configuration config = new Configuration(getResources().getConfiguration());
        config.setLocale(mCurrentLanguage.locale);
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

    TtsPlayer.sOnReloadCallback = this::updateTts;

    initVolume();
    initTtsLangInfoLink();
    initSpeedCamerasPrefs();
  }

  @Override
  public void onResume()
  {
    super.onResume();

    updateTts();
  }

  @Override
  public void onDestroyView()
  {
    TtsPlayer.sOnReloadCallback = null;
    super.onDestroyView();
  }

  private void onInstallDataResult()
  {
    updateTts();

    LanguageData lang = mLanguages.get(mSelectedLanguage);
    if (lang != null && lang.downloaded)
      setLanguage(lang);
  }

  private void setLanguage(@NonNull LanguageData lang)
  {
    TtsPlayer.setEnabled(true);
    TtsPlayer.INSTANCE.setLanguage(lang);

    updateTts();
  }

  private void updateVoiceOptions(boolean enabled)
  {
    mTtsPrefLanguages.setVisible(enabled);
    mTtsPrefStreetNames.setVisible(enabled);
    mTtsVolume.setVisible(enabled);
    mTtsVoiceTest.setVisible(enabled);
    updateGoogleTtsInfoSummary(enabled);
  }

  private void updateTts()
  {
    final List<LanguageData> languages = TtsPlayer.INSTANCE.refreshLanguages();
    final TtsPlayer.State state = TtsPlayer.getState();
    final boolean canSelectVoice = state.isReady() || state == TtsPlayer.State.NEEDS_LANGUAGE;
    mTtsPrefEnabled.setEnabled(canSelectVoice);
    mTtsPrefEnabled.setSummary(canSelectVoice ? null : getText(R.string.pref_tts_unavailable));

    mLanguages.clear();

    final CharSequence[] entries = new CharSequence[languages.size()];
    final CharSequence[] values = new CharSequence[languages.size()];
    for (int i = 0; i < languages.size(); i++)
    {
      final LanguageData lang = languages.get(i);
      entries[i] = lang.name;
      values[i] = lang.internalCode;

      mLanguages.put(lang.internalCode, lang);
    }

    mTtsPrefLanguages.setEntries(entries);
    mTtsPrefLanguages.setEntryValues(values);

    mCurrentLanguage = state.isReady() ? TtsPlayer.getSelectedLanguage(languages) : null;
    mTestPhrases = null;
    mTtsPrefLanguages.setSummary(mCurrentLanguage == null ? null : mCurrentLanguage.name);
    mTtsPrefLanguages.setValue(mCurrentLanguage == null ? null : mCurrentLanguage.internalCode);
    final boolean enabled = mCurrentLanguage != null && state == TtsPlayer.State.READY_ON;
    mTtsPrefEnabled.setChecked(enabled);
    updateVoiceOptions(enabled);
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
