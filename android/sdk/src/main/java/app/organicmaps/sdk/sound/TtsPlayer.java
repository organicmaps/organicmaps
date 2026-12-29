package app.organicmaps.sdk.sound;

import android.content.Context;
import android.database.ContentObserver;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.provider.Settings;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.text.TextUtils;
import android.util.Pair;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import app.organicmaps.sdk.util.Assert;
import app.organicmaps.sdk.util.Config;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.sdk.util.log.Logger;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.concurrent.CopyOnWriteArrayList;

/**
 * Plays voice instructions and previews, sharing audio focus across consecutive phrases.
 * <p>
 * Uses a downloaded voice supported by both the engine and {@code libs/platform/languages.hpp}.
 * Tries the selected language, the device language and English before disabling speech.
 */
public enum TtsPlayer
{
  INSTANCE;

  private static final String TAG = TtsPlayer.class.getSimpleName();
  private static final Locale DEFAULT_LOCALE = Locale.US;
  private static final float SPEECH_RATE = 1.0f;
  private static final int TTS_SPEAK_DELAY_MILLIS = 50;
  private static final long PLAYBACK_CHECK_INTERVAL_MILLIS = 30_000;

  @Nullable
  private static List<Pair<String, String>> sSupportedLanguages = null;

  public static Runnable sOnReloadCallback = null;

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

  private boolean mInitializing;
  // An engine can finish initializing after the user switches to another one.
  private int mInitGeneration;
  private AudioFocusManager mAudioFocusManager;

  private final Bundle mParams = new Bundle();

  // Failed initialization or language discovery disables speech until the engine changes.
  private boolean mUnavailable;
  // Engine is ready and a downloaded, OM-supported voice language is selected.
  // Reflects the result of the latest refreshLanguages() pass.
  private boolean mHasUsableLanguage;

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

  TtsPlayer() {}

  private static @Nullable LanguageData findSupportedLanguage(String internalCode, List<LanguageData> langs)
  {
    if (TextUtils.isEmpty(internalCode))
      return null;

    for (LanguageData lang : langs)
      if (lang.matchesInternalCode(internalCode))
        return lang;

    return null;
  }

  private static @Nullable LanguageData findSupportedLanguage(Locale locale, List<LanguageData> langs)
  {
    if (locale == null)
      return null;

    for (LanguageData lang : langs)
      if (lang.matchesLocale(locale))
        return lang;

    return null;
  }

  public boolean setLanguage(@Nullable LanguageData lang)
  {
    if (lang == null)
      return false;

    mTts.setLanguage(lang.locale);
    nativeSetTurnNotificationsLocale(lang.internalCode);
    Config.TTS.setLanguage(lang.internalCode);
    return true;
  }

  private static @Nullable LanguageData getDefaultLanguage(List<LanguageData> langs)
  {
    LanguageData res;

    Locale defLocale = Locale.getDefault();
    if (defLocale != null)
    {
      res = findSupportedLanguage(defLocale, langs);
      if (res != null && res.downloaded)
        return res;
    }

    res = findSupportedLanguage(DEFAULT_LOCALE, langs);
    if (res != null && res.downloaded)
      return res;

    return null;
  }

  public static @Nullable LanguageData getSelectedLanguage(List<LanguageData> langs)
  {
    return findSupportedLanguage(Config.TTS.getLanguage(), langs);
  }

  private void lockDown()
  {
    mUnavailable = true;
    setEnabled(false);
  }

  @androidx.annotation.UiThread
  public void initialize(@NonNull Context context)
  {
    Assert.debug(UiThread.isUiThread(), "TTS initialization must run on the main thread");
    if (mTts != null)
      return;

    final Context appContext = context.getApplicationContext();
    mAudioFocusManager = new AudioFocusManager(appContext, this::stop);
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
    final boolean reloading = mTts != null;
    if (reloading)
    {
      // Disconnection can suppress terminal callbacks, so release focus explicitly.
      releasePlayback();
      mTts.shutdown();
    }

    mUnavailable = false;
    mInitializing = true;
    final int generation = ++mInitGeneration;
    // The callback can run on a binder thread or before the constructor returns.
    mTts = new TextToSpeech(context, status -> UiThread.runLater(() -> {
      if (generation != mInitGeneration)
        return;
      if (status == TextToSpeech.ERROR)
      {
        Logger.e(TAG, "Failed to initialize TextToSpeech");
        lockDown();
        mInitializing = false;
        notifyStateChanged();
        return;
      }
      refreshLanguages();
      mTts.setSpeechRate(SPEECH_RATE);
      mTts.setAudioAttributes(AudioFocusManager.AUDIO_ATTRIBUTES);
      mTts.setOnUtteranceProgressListener(mUtteranceProgressListener);
      mParams.putFloat(TextToSpeech.Engine.KEY_PARAM_VOLUME, Config.TTS.getVolume());
      mInitializing = false;
      if (reloading && sOnReloadCallback != null)
        sOnReloadCallback.run();
      notifyStateChanged();
    }));
  }

  private static boolean isReady()
  {
    return INSTANCE.mTts != null && !INSTANCE.mUnavailable && !INSTANCE.mInitializing;
  }

  /**
   * Registers a listener invoked on the UI thread whenever the TTS lifecycle state may have
   * changed (init success / init failure / lockdown / enable toggle). Callers must remove
   * the listener (via {@link #removeStateChangedListener}) when their host Activity is
   * destroyed to avoid leaking its context.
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
    if (INSTANCE.mUnavailable)
      return State.UNAVAILABLE;
    if (INSTANCE.mTts == null || INSTANCE.mInitializing)
      return State.INITIALIZING;
    if (!INSTANCE.mHasUsableLanguage)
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
    if (turnNotifications.length == 0 || !isReady() || !Config.TTS.isEnabled())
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
    return (isReady() && nativeAreTurnNotificationsEnabled());
  }

  @androidx.annotation.UiThread
  public static void setEnabled(boolean enabled)
  {
    if (!enabled)
      INSTANCE.stop();

    final boolean wasEnabled = Config.TTS.isEnabled();
    Config.TTS.setEnabled(enabled);
    nativeEnableTurnNotifications(enabled);
    if (wasEnabled != enabled)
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

  private boolean getUsableLanguages(List<LanguageData> outList)
  {
    for (final Pair<String, String> langNamePair : getSupportedLanguages())
    {
      try
      {
        outList.add(new LanguageData(langNamePair.first, langNamePair.second, mTts));
      }
      catch (LanguageData.NotAvailableException ex)
      {
        Logger.w(TAG, "Failed to get usable languages " + ex.getMessage());
      }
      catch (IllegalArgumentException e)
      {
        Logger.e(TAG, "Failed to get usable languages", e);
        lockDown();
        return false;
      }
    }

    return true;
  }

  private @Nullable LanguageData refreshLanguagesInternal(List<LanguageData> outList)
  {
    if (!getUsableLanguages(outList))
      return null;

    if (outList.isEmpty())
    {
      // No supported languages found, lock down TTS :(
      lockDown();
      return null;
    }

    LanguageData res = getSelectedLanguage(outList);
    if (res == null || !res.downloaded)
      // Selected locale is not available or not downloaded
      res = getDefaultLanguage(outList);

    if (res == null || !res.downloaded)
    {
      // Default locale can not be used too
      Config.TTS.setEnabled(false);
      return null;
    }

    return res;
  }

  public @NonNull List<LanguageData> refreshLanguages()
  {
    List<LanguageData> res = new ArrayList<>();
    if (mUnavailable || mTts == null)
      return res;

    LanguageData lang = refreshLanguagesInternal(res);
    mHasUsableLanguage = lang != null;
    setLanguage(lang);

    setEnabled(Config.TTS.isEnabled());
    notifyStateChanged();
    return res;
  }

  @NonNull
  private List<Pair<String, String>> getSupportedLanguages()
  {
    if (sSupportedLanguages == null)
    {
      sSupportedLanguages = nativeGetSupportedLanguages();
    }
    return sSupportedLanguages;
  }

  private native static void nativeEnableTurnNotifications(boolean enable);
  private native static boolean nativeAreTurnNotificationsEnabled();
  private native static void nativeSetTurnNotificationsLocale(String code);
  private native static String nativeGetTurnNotificationsLocale();
  @NonNull
  private native static List<Pair<String, String>> nativeGetSupportedLanguages();
}
