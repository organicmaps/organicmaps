package app.organicmaps.sdk.sound;

import android.content.Context;
import android.database.ContentObserver;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.util.Pair;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import app.organicmaps.sdk.util.Assert;
import app.organicmaps.sdk.util.Config;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.sdk.util.log.Logger;
import java.util.Collections;
import java.util.HashMap;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.CopyOnWriteArrayList;

/**
 * Plays voice instructions and previews, sharing audio focus across consecutive phrases.
 * <p>
 * Prefers the saved voice, then the device region, another matching region and finally English.
 */
public enum TtsPlayer
{
  INSTANCE;

  private static final String TAG = TtsPlayer.class.getSimpleName();
  private static final float SPEECH_RATE = 1.0f;
  private static final int TTS_SPEAK_DELAY_MILLIS = 50;
  private static final long PLAYBACK_CHECK_INTERVAL_MILLIS = 30_000;

  private static final CopyOnWriteArrayList<Runnable> sStateChangedListeners = new CopyOnWriteArrayList<>();

  private enum UtteranceState
  {
    QUEUED,
    STARTED
  }

  private TextToSpeech mTts;
  // A queued phrase can fail synthesis while an earlier one is still playing.
  private final Map<String, UtteranceState> mPendingUtterances = new HashMap<>();
  private long mNextUtteranceId;
  private final Runnable mPlaybackCheck = this::checkPlayback;

  private final UtteranceProgressListener mUtteranceProgressListener = new UtteranceProgressListener() {
    @Override
    public void onStart(@NonNull String utteranceId)
    {
      // replace() ignores starts from flushed or stopped utterances.
      UiThread.runLater(() -> mPendingUtterances.replace(utteranceId, UtteranceState.STARTED));
    }

    @Override
    public void onDone(@NonNull String utteranceId)
    {
      Logger.d(TAG, "TTS Utterance done: " + utteranceId);
      onUtteranceFinished(utteranceId);
    }

    @Override
    @SuppressWarnings("deprecation") // Required abstract overload.
    public void onError(@NonNull String utteranceId)
    {
      onError(utteranceId, TextToSpeech.ERROR);
    }

    @Override
    public void onError(@NonNull String utteranceId, int errorCode)
    {
      Logger.w(TAG, "TTS Utterance error: " + utteranceId + ", code: " + errorCode);
      onUtteranceFinished(utteranceId);
    }

    @Override
    public void onStop(@NonNull String utteranceId, boolean interrupted)
    {
      Logger.d(TAG, "TTS Utterance stopped: " + utteranceId);
      onUtteranceFinished(utteranceId);
    }

    private void onUtteranceFinished(@NonNull String utteranceId)
    {
      // Even an inline callback must wait until the entire batch has been submitted.
      UiThread.runLater(() -> {
        if (mPendingUtterances.remove(utteranceId) != null && mPendingUtterances.isEmpty())
          releasePlayback();
      });
    }
  };

  // An engine can finish initializing after the user switches to another one.
  private int mInitGeneration;
  private AudioFocusManager mAudioFocusManager;

  private final Bundle mParams = new Bundle();

  @Nullable
  private List<Pair<String, String>> mSupportedLanguages;
  // Null while initializing. An empty result disables speech until the engine changes.
  @Nullable
  private Map<String, LanguageData> mLanguages;
  @Nullable
  private LanguageData mSelectedLanguage;
  // Read the request on startup or when settings resume. The engine can change while the installer is open.
  @Nullable
  private String mLanguageToInstall;

  public enum State
  {
    INITIALIZING,
    UNAVAILABLE,
    NEEDS_LANGUAGE,
    READY_ON,
    READY_OFF;

    public boolean isReady()
    {
      return this == READY_ON || this == READY_OFF;
    }
  }

  @NonNull
  public Map<String, LanguageData> getLanguages()
  {
    return mLanguages == null ? Map.of() : mLanguages;
  }

  @Nullable
  public LanguageData getSelectedLanguage()
  {
    return mSelectedLanguage;
  }

  @Nullable
  private LanguageData getDownloadedLanguage(@Nullable String code)
  {
    final LanguageData lang = code == null ? null : getLanguages().get(code);
    return lang != null && lang.isDownloaded() ? lang : null;
  }

  @Nullable
  private LanguageData chooseLanguage()
  {
    final LanguageData selected = getDownloadedLanguage(Config.TTS.getLanguage());
    if (selected != null)
      return selected;

    final Locale locale = Locale.getDefault();
    LanguageData fallback = null;
    for (LanguageData lang : getLanguages().values())
    {
      if (!lang.isDownloaded() || !lang.matchesLocale(locale))
        continue;
      if (lang.locale.getCountry().equals(locale.getCountry()))
        return lang;
      if (fallback == null)
        fallback = lang;
    }
    return fallback != null ? fallback : getDownloadedLanguage("en");
  }

  @androidx.annotation.UiThread
  public boolean selectLanguage(@NonNull LanguageData lang)
  {
    Assert.debug(UiThread.isUiThread(), "TTS language selection must run on the main thread");
    Assert.debug(getLanguages().get(lang.internalCode) == lang && lang.isDownloaded(), "Invalid voice selection");
    if (!setLanguage(lang))
      return false;
    setEnabled(true);
    return true;
  }

  private boolean setLanguage(@NonNull LanguageData lang)
  {
    try
    {
      // An engine can fail to load a voice it advertised.
      if (mTts.setLanguage(lang.locale) < TextToSpeech.LANG_AVAILABLE)
        return false;
    }
    catch (IllegalArgumentException e)
    {
      Logger.w(TAG, "Failed to load voice " + lang.locale, e);
      return false;
    }

    mSelectedLanguage = lang;
    nativeSetTurnNotificationsLocale(lang.internalCode);
    Config.TTS.setLanguage(lang.internalCode);
    return true;
  }

  @androidx.annotation.UiThread
  public void initialize(@NonNull Context context)
  {
    Assert.debug(UiThread.isUiThread(), "TTS initialization must run on the main thread");
    if (mTts != null)
      return;

    final Context appContext = context.getApplicationContext();
    mAudioFocusManager = new AudioFocusManager(appContext, this::stop);
    mLanguageToInstall = Config.TTS.takeLanguageToInstall();
    initializeEngine(appContext);

    final ContentObserver observer = new ContentObserver(new Handler(Looper.getMainLooper())) {
      @Override
      public void onChange(boolean selfChange)
      {
        initializeEngine(appContext);
      }
    };
    appContext.getContentResolver().registerContentObserver(Settings.Secure.getUriFor("tts_default_synth"), false,
                                                            observer);
  }

  @androidx.annotation.UiThread
  private void initializeEngine(@NonNull Context context)
  {
    if (mTts != null)
    {
      // Disconnection can suppress terminal callbacks, so release focus explicitly.
      releasePlayback();
      mTts.shutdown();
    }

    mLanguages = null;
    mSelectedLanguage = null;
    final int generation = ++mInitGeneration;
    // The callback can run on a binder thread or before the constructor returns.
    mTts = new TextToSpeech(context, status -> UiThread.runLater(() -> {
      if (generation != mInitGeneration)
        return;
      if (status == TextToSpeech.ERROR)
      {
        Logger.e(TAG, "Failed to initialize TextToSpeech");
        mLanguages = Map.of();
        mLanguageToInstall = null;
        setEnabled(false);
      }
      else
      {
        mTts.setSpeechRate(SPEECH_RATE);
        mTts.setAudioAttributes(AudioFocusManager.AUDIO_ATTRIBUTES);
        mTts.setOnUtteranceProgressListener(mUtteranceProgressListener);
        mParams.putFloat(TextToSpeech.Engine.KEY_PARAM_VOLUME, Config.TTS.getVolume());
        loadLanguages();
      }
    }));
    notifyStateChanged();
  }

  /**
   * Reports engine, language and playback setting changes on the UI thread.
   * Call {@link #removeStateChangedListener} when the UI no longer needs updates.
   */
  public static void addStateChangedListener(@NonNull Runnable listener)
  {
    sStateChangedListeners.add(listener);
  }

  public static void removeStateChangedListener(@NonNull Runnable listener)
  {
    sStateChangedListeners.remove(listener);
  }

  private static void notifyStateChanged()
  {
    // CopyOnWriteArrayList iteration is safe under concurrent add/remove.
    for (Runnable listener : sStateChangedListeners)
      UiThread.run(listener);
  }

  @NonNull
  public static State getState()
  {
    if (INSTANCE.mLanguages == null)
      return State.INITIALIZING;
    if (INSTANCE.mLanguages.isEmpty())
      return State.UNAVAILABLE;
    if (INSTANCE.mSelectedLanguage == null)
      return State.NEEDS_LANGUAGE;
    return Config.TTS.isEnabled() ? State.READY_ON : State.READY_OFF;
  }

  @androidx.annotation.UiThread
  public void speak(@NonNull String textToSpeak)
  {
    playTurnNotifications(new String[] {textToSpeak});
  }

  @androidx.annotation.UiThread
  public void playTurnNotifications(@NonNull String[] turnNotifications)
  {
    Assert.debug(UiThread.isUiThread(), "TTS playback must run on the main thread");
    if (turnNotifications.length == 0 || !isEnabled())
      return;

    if (!mAudioFocusManager.requestAudioFocus())
      return;

    // QUEUE_FLUSH replaces the previous batch. Its callbacks may arrive late or never.
    mPendingUtterances.clear();
    if (mAudioFocusManager.isMusicActive())
    {
      final String id = Long.toString(++mNextUtteranceId);
      if (mTts.playSilentUtterance(TTS_SPEAK_DELAY_MILLIS, TextToSpeech.QUEUE_FLUSH, id) == TextToSpeech.SUCCESS)
        mPendingUtterances.put(id, UtteranceState.QUEUED);
    }

    for (String text : turnNotifications)
    {
      final String id = Long.toString(++mNextUtteranceId);
      final int mode = mPendingUtterances.isEmpty() ? TextToSpeech.QUEUE_FLUSH : TextToSpeech.QUEUE_ADD;
      if (mTts.speak(text, mode, mParams, id) != TextToSpeech.SUCCESS)
      {
        // A rejected flush can leave the old speech playing.
        Logger.w(TAG, "Failed to queue TTS utterance");
        stopPlayback();
        return;
      }
      mPendingUtterances.put(id, UtteranceState.QUEUED);
    }

    UiThread.cancelDelayedTasks(mPlaybackCheck);
    UiThread.runLater(mPlaybackCheck, PLAYBACK_CHECK_INTERVAL_MILLIS);
  }

  private void checkPlayback()
  {
    // isSpeaking() includes stalled synthesis. Only extend the wait for speech that actually started.
    if (mPendingUtterances.containsValue(UtteranceState.STARTED) && mTts.isSpeaking())
      UiThread.runLater(mPlaybackCheck, PLAYBACK_CHECK_INTERVAL_MILLIS);
    else
      stopPlayback();
  }

  @androidx.annotation.UiThread
  public void stop()
  {
    Assert.debug(UiThread.isUiThread(), "Stopping TTS must run on the main thread");
    if (!mPendingUtterances.isEmpty())
      stopPlayback();
  }

  private void stopPlayback()
  {
    mTts.stop();
    releasePlayback();
  }

  private void releasePlayback()
  {
    UiThread.cancelDelayedTasks(mPlaybackCheck);
    mPendingUtterances.clear();
    mAudioFocusManager.releaseAudioFocus();
  }

  public static boolean isEnabled()
  {
    return getState() == State.READY_ON;
  }

  @androidx.annotation.UiThread
  public static void setEnabled(boolean enabled)
  {
    Assert.debug(UiThread.isUiThread(), "TTS controls must run on the main thread");
    // Assistant can request unmute without going through the voice picker.
    if (enabled && INSTANCE.mLanguages != null && INSTANCE.mSelectedLanguage == null)
      return;
    if (!enabled)
      INSTANCE.stop();

    Config.TTS.setEnabled(enabled);
    nativeEnableTurnNotifications(enabled && INSTANCE.mSelectedLanguage != null);
    notifyStateChanged();
  }

  public float getVolume()
  {
    return Config.TTS.getVolume();
  }

  public void setVolume(final float volume)
  {
    mParams.putFloat(TextToSpeech.Engine.KEY_PARAM_VOLUME, volume);
    Config.TTS.setVolume(volume);
  }

  @NonNull
  private Map<String, LanguageData> getUsableLanguages()
  {
    if (mSupportedLanguages == null)
      mSupportedLanguages = nativeGetSupportedLanguages();

    // The picker and regional fallbacks both follow the order in kLanguageList.
    final Map<String, LanguageData> languages = new LinkedHashMap<>();
    try
    {
      for (final Pair<String, String> entry : mSupportedLanguages)
      {
        final LanguageData lang = new LanguageData(entry.first, entry.second, mTts);
        if (lang.isSupported())
          languages.put(lang.internalCode, lang);
      }
    }
    catch (IllegalArgumentException e)
    {
      Logger.w(TAG, "Failed to get usable languages", e);
      return Map.of();
    }
    return Collections.unmodifiableMap(languages);
  }

  private void loadLanguages()
  {
    mLanguages = getUsableLanguages();
    mSelectedLanguage = null;
    // The installer has no reliable result code. Check the engine before switching voices.
    final LanguageData installed = getDownloadedLanguage(mLanguageToInstall);
    mLanguageToInstall = null;
    if (installed != null && selectLanguage(installed))
      return;

    final LanguageData lang = chooseLanguage();
    if (lang != null && lang != installed)
      setLanguage(lang);
    setEnabled(mSelectedLanguage != null && Config.TTS.isEnabled());
  }

  @androidx.annotation.UiThread
  public void refreshLanguages()
  {
    Assert.debug(UiThread.isUiThread(), "TTS language discovery must run on the main thread");
    if (mLanguageToInstall == null)
      mLanguageToInstall = Config.TTS.takeLanguageToInstall();
    if (!getLanguages().isEmpty())
      loadLanguages();
  }

  private native static void nativeEnableTurnNotifications(boolean enable);
  private native static void nativeSetTurnNotificationsLocale(String code);
  @NonNull
  private native static List<Pair<String, String>> nativeGetSupportedLanguages();
}
