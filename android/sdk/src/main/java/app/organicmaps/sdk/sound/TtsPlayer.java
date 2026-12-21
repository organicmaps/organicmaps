package app.organicmaps.sdk.sound;

import android.content.Context;
import android.database.ContentObserver;
import android.media.AudioAttributes;
import android.media.AudioManager;
import android.os.Build;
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
import java.util.HashSet;
import java.util.List;
import java.util.Locale;
import java.util.Set;
import java.util.concurrent.CopyOnWriteArrayList;

/**
 * {@code TtsPlayer} class manages available TTS voice languages.
 * Single TTS language is described by {@link LanguageData} item.
 * <p>
 * We support a set of languages listed in {@code libs/platform/languages.hpp} and passed to Java by
 * {@link #nativeGetSupportedLanguages()}.
 * During loading each item in this list is marked as {@code downloaded} or {@code not downloaded},
 * unsupported voices are excluded.
 * <p>
 * At startup we check whether currently selected language is in our list of supported voices and its data is
 * downloaded. If not, we check system default locale. If failed, the same check is made for English language. Finally,
 * if mentioned checks fail we manually disable TTS, so the user must go to the settings and select preferred voice
 * language by hand. <p> If no core supported languages can be used by the system, TTS is locked down and can not be
 * enabled and used.
 */
public enum TtsPlayer
{
  INSTANCE;

  private static final String TAG = TtsPlayer.class.getSimpleName();
  private static final Locale DEFAULT_LOCALE = Locale.US;
  private static final float SPEECH_RATE = 1.0f;
  private static final int TTS_SPEAK_DELAY_MILLIS = 50;
  private static final int HANDSFREE_SPEAK_DELAY_MILLIS = 1500;
  private static final long ARRIVAL_PROMPT_TIMEOUT_MILLIS = 10000;
  private static final long PLAYBACK_TIMEOUT_MILLIS = 30000;

  @Nullable
  private static List<Pair<String, String>> sSupportedLanguages = null;

  public static Runnable sOnReloadCallback = null;

  private static final CopyOnWriteArrayList<Runnable> sStateChangedListeners = new CopyOnWriteArrayList<>();

  private ContentObserver mTtsEngineObserver;
  private TextToSpeech mTts;
  private final Set<String> mPendingUtterances = new HashSet<>();
  @Nullable
  private String mHandsfreeLeadInId;
  private long mNextUtteranceId;
  @Nullable
  private BluetoothVoiceRoute mBluetoothRoute;
  private boolean mNavigationSpeechPending;
  private final Runnable mArrivalPromptTimeout = this::stopPlayback;
  private final Runnable mPlaybackTimeout = this::stopPlayback;
  @Nullable
  private Runnable mOnPlaybackFinished;
  private final UtteranceProgressListener mUtteranceProgressListener = new UtteranceProgressListener() {
    @Override
    public void onStart(@NonNull String utteranceId)
    {
      Logger.d(TAG, "TTS Utterance started: " + utteranceId);
    }

    @Override
    public void onDone(@NonNull String utteranceId)
    {
      handleStop(utteranceId);
    }

    @Override
    @SuppressWarnings("deprecated") // abstract method must be implemented
    public void onError(@NonNull String utteranceId)
    {
      handleError(utteranceId, -1);
    }

    @Override
    public void onError(@NonNull String utteranceId, int errorCode)
    {
      handleError(utteranceId, errorCode);
    }

    @Override
    public void onStop(@NonNull String utteranceId, boolean interrupted)
    {
      handleStop(utteranceId);
    }

    private void handleError(@NonNull String utteranceId, int errorCode)
    {
      Logger.w(TAG, "TTS Utterance error: " + utteranceId + ", code: " + errorCode);
      handleStop(utteranceId);
    }

    private void handleStop(@NonNull String utteranceId)
    {
      Logger.d(TAG, "TTS Utterance stopped: " + utteranceId);
      // Process completion after the entire batch has been queued.
      UiThread.runLater(() -> {
        if (mPendingUtterances.remove(utteranceId) && mPendingUtterances.isEmpty())
          releasePlayback();
      });
    }
  };

  private boolean mInitializing;
  // Bumped on every initialize() start; the captured value lets the init callback
  // detect that it belongs to a TextToSpeech we've already shutdown and bail out.
  private int mInitGeneration;
  private boolean mReloadTriggered = false;
  private AudioFocusManager mAudioFocusManager;

  private final Bundle mParams = new Bundle();

  @SuppressWarnings("NotNullFieldNotInitialized")
  @NonNull
  private Context mContext;

  // Lockdown reasons: init ERROR, no OM-supported languages, engine IllegalArgumentException.
  // Reset on ContentObserver.onChange so a switched engine can re-initialize.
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

  private boolean setLanguageInternal(@NonNull LanguageData lang)
  {
    mTts.setLanguage(lang.locale);
    nativeSetTurnNotificationsLocale(lang.internalCode);
    Config.TTS.setLanguage(lang.internalCode);

    return true;
  }

  public boolean setLanguage(LanguageData lang)
  {
    return (lang != null && setLanguageInternal(lang));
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

  public void initialize(@NonNull Context context)
  {
    mContext = context;

    if (mTts != null || mInitializing || mUnavailable)
      return;

    mInitializing = true;
    final int generation = ++mInitGeneration;
    // TextToSpeech.OnInitListener() can be called from a non-main thread
    // on LineageOS '20.0-20231127-RELEASE-thyme' 'Xiaomi/thyme/thyme'.
    // https://github.com/organicmaps/organicmaps/issues/6903
    mTts = new TextToSpeech(context, status -> UiThread.run(() -> {
      // Stale callback from a TextToSpeech we've already shut down via onChange();
      // mTts now points to the new engine, so running this body would clobber its
      // in-flight initialization.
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
      mTts.setOnUtteranceProgressListener(mUtteranceProgressListener);
      mAudioFocusManager = new AudioFocusManager(context, this::stop);
      mParams.putFloat(TextToSpeech.Engine.KEY_PARAM_VOLUME, Config.TTS.getVolume());
      mInitializing = false;
      if (mReloadTriggered && sOnReloadCallback != null)
      {
        sOnReloadCallback.run();
        mReloadTriggered = false;
      }
      notifyStateChanged();
    }));

    if (mTtsEngineObserver == null)
    {
      mTtsEngineObserver = new ContentObserver(new Handler(Looper.getMainLooper())) {
        @Override
        public void onChange(boolean selfChange)
        {
          Logger.d(TAG, "System TTS engine changed – reloading TTS engine");
          mReloadTriggered = true;
          if (mTts != null)
          {
            stopPlayback();
            mTts.shutdown();
            mTts = null;
          }
          // Clear lockdown for the new engine; clear mInitializing because a pending
          // old-engine callback will detect its stale generation and bail without resetting it.
          mUnavailable = false;
          mInitializing = false;
          initialize(mContext);
        }
      };
      mContext.getContentResolver().registerContentObserver(Settings.Secure.getUriFor("tts_default_synth"), false,
                                                            mTtsEngineObserver);
    }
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
    preparePlayback(new String[] {textToSpeak}, false /* navigationSpeech */);
  }

  @androidx.annotation.UiThread
  public void playTurnNotifications(@NonNull String[] turnNotifications)
  {
    preparePlayback(turnNotifications, true /* navigationSpeech */);
  }

  /** Returns whether route teardown should wait for pending navigation speech and its completion callback. */
  @androidx.annotation.UiThread
  public boolean finishNavigationSpeech(@NonNull Runnable onFinished)
  {
    Assert.debug(UiThread.isUiThread(), "Finishing navigation speech must run on the main thread");
    if (!mNavigationSpeechPending)
      return false;

    mOnPlaybackFinished = onFinished;
    UiThread.runLater(mArrivalPromptTimeout, ARRIVAL_PROMPT_TIMEOUT_MILLIS);
    return true;
  }

  private void preparePlayback(@NonNull String[] turnNotifications, boolean navigationSpeech)
  {
    Assert.debug(UiThread.isUiThread(), "TTS playback must run on the main thread");
    if (turnNotifications.length == 0 || !isReady() || !Config.TTS.isEnabled())
      return;

    final boolean useHandsfree =
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && Config.TTS.isBluetoothHandsfreeEnabled();
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && useHandsfree && mBluetoothRoute != null
        && mBluetoothRoute.isReady() && mOnPlaybackFinished == null)
    {
      UiThread.cancelDelayedTasks(mPlaybackTimeout);
      mNavigationSpeechPending = navigationSpeech;
      final int queueMode = mPendingUtterances.contains(mHandsfreeLeadInId)
                              ? queueLeadIn(HANDSFREE_SPEAK_DELAY_MILLIS, true)
                              : TextToSpeech.QUEUE_FLUSH;
      queueUtterances(turnNotifications, queueMode);
      return;
    }

    stopPlayback();
    mNavigationSpeechPending = navigationSpeech;
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && useHandsfree)
    {
      final AudioManager audioManager = mContext.getSystemService(AudioManager.class);
      if (audioManager != null)
      {
        final String[] bluetoothBatch = turnNotifications.clone();
        mBluetoothRoute = BluetoothVoiceRoute.create(audioManager, handsfree -> {
          if (!handsfree)
            mBluetoothRoute = null;
          playBatch(bluetoothBatch, handsfree);
        }, this::stopPlayback);
        if (mBluetoothRoute != null)
        {
          mBluetoothRoute.start();
          return;
        }
      }
    }
    playBatch(turnNotifications, false);
  }

  private void playBatch(@NonNull String[] turnNotifications, boolean handsfree)
  {
    final AudioAttributes attributes =
        handsfree ? AudioFocusManager.HANDSFREE_AUDIO_ATTRIBUTES : AudioFocusManager.AUDIO_ATTRIBUTES;
    if (mTts.setAudioAttributes(attributes) != TextToSpeech.SUCCESS
        || !mAudioFocusManager.requestAudioFocus(attributes))
    {
      releasePlayback();
      return;
    }

    int queueMode = TextToSpeech.QUEUE_FLUSH;
    // Android can confirm the route before the car starts playing its audio.
    if (handsfree)
      queueMode = queueLeadIn(HANDSFREE_SPEAK_DELAY_MILLIS, true);
    else if (mAudioFocusManager.isMusicActive())
    {
      queueMode = queueLeadIn(TTS_SPEAK_DELAY_MILLIS, false);
      if (queueMode == TextToSpeech.QUEUE_FLUSH)
      {
        releasePlayback();
        return;
      }
    }

    queueUtterances(turnNotifications, queueMode);
  }

  private int queueLeadIn(int durationMillis, boolean handsfree)
  {
    final String id = Long.toString(++mNextUtteranceId);
    if (mTts.playSilentUtterance(durationMillis, TextToSpeech.QUEUE_FLUSH, id) != TextToSpeech.SUCCESS)
      return TextToSpeech.QUEUE_FLUSH;

    mPendingUtterances.clear();
    mPendingUtterances.add(id);
    if (handsfree)
      mHandsfreeLeadInId = id;
    return TextToSpeech.QUEUE_ADD;
  }

  private void queueUtterances(@NonNull String[] turnNotifications, int queueMode)
  {
    for (String text : turnNotifications)
    {
      final String id = Long.toString(++mNextUtteranceId);
      if (mTts.speak(text, queueMode, mParams, id) != TextToSpeech.SUCCESS)
      {
        Logger.d(TAG, "Failed to queue TTS utterance");
        stopPlayback();
        return;
      }
      // Retire flushed IDs only after the engine accepts the replacement.
      if (queueMode == TextToSpeech.QUEUE_FLUSH)
        mPendingUtterances.clear();
      mPendingUtterances.add(id);
      queueMode = TextToSpeech.QUEUE_ADD;
    }

    // A disconnected TTS engine can leave accepted utterances without terminal callbacks.
    UiThread.runLater(mPlaybackTimeout, PLAYBACK_TIMEOUT_MILLIS);
  }

  @androidx.annotation.UiThread
  public void stop()
  {
    Assert.debug(UiThread.isUiThread(), "Stopping TTS must run on the main thread");
    stopPlayback();
  }

  private void stopPlayback()
  {
    if (!mPendingUtterances.isEmpty())
    {
      mPendingUtterances.clear();
      mTts.stop();
    }
    releasePlayback();
  }

  private void releasePlayback()
  {
    UiThread.cancelDelayedTasks(mPlaybackTimeout);
    mHandsfreeLeadInId = null;
    mNavigationSpeechPending = false;
    if (mAudioFocusManager != null)
      mAudioFocusManager.releaseAudioFocus();
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && mBluetoothRoute != null)
    {
      mBluetoothRoute.close();
      mBluetoothRoute = null;
    }
    if (mOnPlaybackFinished != null)
    {
      UiThread.cancelDelayedTasks(mArrivalPromptTimeout);
      UiThread.runLater(mOnPlaybackFinished);
      mOnPlaybackFinished = null;
    }
  }

  public static boolean isEnabled()
  {
    return (isReady() && nativeAreTurnNotificationsEnabled());
  }

  public static void setEnabled(boolean enabled)
  {
    final boolean wasEnabled = Config.TTS.isEnabled();
    Config.TTS.setEnabled(enabled);
    nativeEnableTurnNotifications(enabled);
    if (!enabled)
      UiThread.run(INSTANCE::stop);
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
