package app.organicmaps.sdk.sound;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;
import static org.junit.Assume.assumeTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.anyLong;
import static org.mockito.ArgumentMatchers.anyString;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.ArgumentMatchers.same;
import static org.mockito.Mockito.clearInvocations;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockConstruction;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.spy;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.content.ContentResolver;
import android.content.Context;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Bundle;
import android.os.Looper;
import android.provider.Settings;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.util.Pair;
import app.organicmaps.sdk.BuildConfig;
import app.organicmaps.sdk.util.Config.TTS;
import java.time.Duration;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.FutureTask;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.MockedConstruction;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;
import org.robolectric.shadows.ShadowLooper;
import org.robolectric.util.ReflectionHelpers;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 28, shadows = TtsPlayerTest.TtsPlayerShadow.class)
public class TtsPlayerTest
{
  @Implements(value = TtsPlayer.class, isInAndroidSdk = false)
  public static class TtsPlayerShadow
  {
    @Implementation
    protected static List<Pair<String, String>> nativeGetSupportedLanguages()
    {
      return List.of(new Pair<>("en", "English"), new Pair<>("pt-PT:pt", "Português"),
                     new Pair<>("pt-BR:pt-BR", "Português (Brasil)"));
    }

    @Implementation
    protected static void nativeEnableTurnNotifications(boolean enabled)
    {}

    @Implementation
    protected static void nativeSetTurnNotificationsLocale(String code)
    {}
  }

  private final TtsPlayer mPlayer = TtsPlayer.INSTANCE;
  private final ShadowLooper mMainLooper = shadowOf(Looper.getMainLooper());
  private final ContentResolver mResolver = RuntimeEnvironment.getApplication().getContentResolver();
  private final AudioManager mAudio =
      spy((AudioManager) RuntimeEnvironment.getApplication().getSystemService(Context.AUDIO_SERVICE));
  private MockedConstruction<TextToSpeech> mEngines;
  private TextToSpeech.OnInitListener mInit;
  private TextToSpeech mTts;
  private UtteranceProgressListener mProgress;
  private MockedStatic<TTS> mConfig;
  private boolean mEnabled = true;
  private String mLanguage = "";

  @Before
  public void setUp()
  {
    mConfig = mockStatic(TTS.class);
    mConfig.when(TTS::isEnabled).thenAnswer(call -> mEnabled);
    mConfig.when(() -> TTS.setEnabled(anyBoolean())).thenAnswer(call -> {
      mEnabled = call.getArgument(0);
      return null;
    });
    mConfig.when(TTS::getLanguage).thenAnswer(call -> mLanguage);
    mConfig.when(() -> TTS.setLanguage(anyString())).thenAnswer(call -> {
      mLanguage = call.getArgument(0);
      return null;
    });
    final Context context = mock(Context.class);
    when(context.getApplicationContext()).thenReturn(context);
    when(context.getSystemService(Context.AUDIO_SERVICE)).thenReturn(mAudio);
    when(context.getContentResolver()).thenReturn(mResolver);
    mEngines = mockConstruction(TextToSpeech.class, (engine, construction) -> {
      mTts = engine;
      mInit = (TextToSpeech.OnInitListener) construction.arguments().get(1);
    });
    mPlayer.initialize(context);
    finishInit();
  }

  private void finishInit()
  {
    mInit.onInit(TextToSpeech.SUCCESS);
    mMainLooper.idle();
    final var listener = ArgumentCaptor.forClass(UtteranceProgressListener.class);
    verify(mTts).setOnUtteranceProgressListener(listener.capture());
    mProgress = listener.getValue();
  }

  @After
  public void tearDown()
  {
    mPlayer.stop();
    ReflectionHelpers.setField(mPlayer, "mTts", null);
    ReflectionHelpers.setField(mPlayer, "mAudioFocusManager", null);
    ReflectionHelpers.setField(mPlayer, "mLanguages", null);
    ReflectionHelpers.setField(mPlayer, "mSelectedLanguage", null);
    mEngines.close();
    mConfig.close();
  }

  private String speechId(String text, int mode)
  {
    final var id = ArgumentCaptor.forClass(String.class);
    verify(mTts).speak(eq(text), eq(mode), any(Bundle.class), id.capture());
    return id.getValue();
  }

  private void verifyFocusReleased()
  {
    verify(mAudio).requestAudioFocus(any(AudioFocusRequest.class));
    final var request = shadowOf(mAudio).getLastAudioFocusRequest().audioFocusRequest;
    verify(mAudio).abandonAudioFocusRequest(same(request));
  }

  private void finish(String text, int mode)
  {
    mProgress.onDone(speechId(text, mode));
    mMainLooper.idle();
  }

  @Test
  public void carRadioRegainsFocusAfterOnePhraseWithoutLocalMusic()
  {
    mPlayer.playTurnNotifications(new String[] {"Exit"});
    verify(mTts, never()).playSilentUtterance(anyLong(), anyInt(), anyString());
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish("Exit", TextToSpeech.QUEUE_FLUSH);
    verifyFocusReleased();
    verify(mAudio, never()).setMode(anyInt());
    mMainLooper.idleFor(Duration.ofMinutes(1));
    verify(mTts, never()).stop();
  }

  @Test
  @Config(sdk = 23)
  @SuppressWarnings("deprecation")
  public void preOreoAbandonsTheSameListener()
  {
    mPlayer.speak("Exit");
    final var listener = shadowOf(mAudio).getLastAudioFocusRequest().listener;
    finish("Exit", TextToSpeech.QUEUE_FLUSH);
    verify(mAudio).abandonAudioFocus(same(listener));
  }

  @Test
  public void earlyCompletionWaitsForRemainingSpeech()
  {
    shadowOf(mAudio).setIsMusicActive(true);
    when(mTts.playSilentUtterance(anyLong(), eq(TextToSpeech.QUEUE_FLUSH), anyString())).thenAnswer(call -> {
      mProgress.onDone(call.getArgument(2));
      return TextToSpeech.SUCCESS;
    });
    mPlayer.speak("Exit");
    mMainLooper.idle();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish("Exit", TextToSpeech.QUEUE_ADD);
    verifyFocusReleased();
  }

  @Test
  public void lastPhraseCanFailWhileFirstIsPlaying()
  {
    mPlayer.playTurnNotifications(new String[] {"Left", "Then right"});
    mProgress.onError(speechId("Then right", TextToSpeech.QUEUE_ADD), TextToSpeech.ERROR_SYNTHESIS);
    mMainLooper.idle();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish("Left", TextToSpeech.QUEUE_FLUSH);
    verifyFocusReleased();
  }

  @Test
  public void lateStopOfIdenticalPhraseDoesNotReleaseReplacementFocus()
  {
    mPlayer.speak("Exit");
    final String first = speechId("Exit", TextToSpeech.QUEUE_FLUSH);
    clearInvocations(mTts);
    mPlayer.speak("Exit");
    mProgress.onStop(first, true);
    mMainLooper.idle();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish("Exit", TextToSpeech.QUEUE_FLUSH);
    verifyFocusReleased();
  }

  @Test
  public void rejectedSilenceFallsBackToImmediateSpeech()
  {
    shadowOf(mAudio).setIsMusicActive(true);
    when(mTts.playSilentUtterance(anyLong(), anyInt(), anyString())).thenReturn(TextToSpeech.ERROR);
    mPlayer.speak("Exit");
    finish("Exit", TextToSpeech.QUEUE_FLUSH);
    verifyFocusReleased();
  }

  @Test
  public void rejectedReplacementStopsOldSpeechAndReleasesFocusOnce()
  {
    mPlayer.speak("Left");
    when(mTts.speak(eq("Right"), anyInt(), any(), anyString())).thenReturn(TextToSpeech.ERROR);
    mPlayer.speak("Right");
    verify(mTts).stop();
    verifyFocusReleased();

    // Rejection can also deliver a late error.
    mProgress.onError(speechId("Right", TextToSpeech.QUEUE_FLUSH), TextToSpeech.ERROR_INVALID_REQUEST);
    mMainLooper.idle();
    verifyFocusReleased();
  }

  @Test
  public void deniedRequestIsUnregisteredWithoutChangingAudioMode()
  {
    shadowOf(mAudio).setNextFocusRequestResponse(AudioManager.AUDIOFOCUS_REQUEST_FAILED);
    mPlayer.speak("Exit");
    verifyFocusReleased();
    verify(mAudio, never()).setMode(anyInt());
    verify(mTts, never()).stop();
    verify(mTts, never()).speak(any(CharSequence.class), anyInt(), any(), anyString());
  }

  @Test
  public void transientLossStopsSpeechButDuckingDoesNot()
  {
    mPlayer.speak("Exit");
    final var listener = shadowOf(mAudio).getLastAudioFocusRequest().listener;
    listener.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK);
    verify(mTts, never()).stop();
    listener.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT);
    verify(mTts).stop();
    verifyFocusReleased();
  }

  @Test
  public void muteStopsThePreviewImmediately()
  {
    mPlayer.speak("Preview");
    TtsPlayer.setEnabled(false);
    verifyFocusReleased();
    verify(mTts).stop();
    mPlayer.playTurnNotifications(new String[] {"Recalculating"});
    verify(mTts, never()).speak(eq("Recalculating"), anyInt(), any(), anyString());
  }

  @Test
  @Config(qualifiers = "pt-rBR")
  public void preferDeviceRegionUnlessTheUserSelectedAnotherVoice()
  {
    assertEquals("pt-BR", mLanguage);
    mLanguage = "pt";
    mPlayer.refreshLanguages();
    verify(mTts).setLanguage(Locale.forLanguageTag("pt-PT"));
  }

  @Test
  @Config(qualifiers = "pt-rPT")
  public void tryAnotherDownloadedRegionBeforeEnglish()
  {
    when(mTts.isLanguageAvailable(Locale.forLanguageTag("pt-PT"))).thenReturn(TextToSpeech.LANG_MISSING_DATA);
    mPlayer.refreshLanguages();
    assertEquals("pt-BR", mLanguage);
    when(mTts.isLanguageAvailable(Locale.forLanguageTag("pt-BR"))).thenReturn(TextToSpeech.LANG_MISSING_DATA);
    mPlayer.refreshLanguages();
    assertEquals("en", mLanguage);
  }

  @Test
  public void rejectedVoiceDoesNotReplaceTheCurrentLanguage()
  {
    final LanguageData voice = mPlayer.getLanguages().get("pt-BR");
    when(mTts.setLanguage(voice.locale)).thenReturn(TextToSpeech.LANG_NOT_SUPPORTED);
    assertFalse(mPlayer.selectLanguage(voice));
    assertEquals("en", mPlayer.getSelectedLanguage().internalCode);
    assertEquals("en", mLanguage);
  }

  @Test
  public void installedVoiceEnablesGuidanceAfterReturningFromTheInstaller()
  {
    when(mTts.isLanguageAvailable(any())).thenReturn(TextToSpeech.LANG_MISSING_DATA);
    mPlayer.refreshLanguages();
    mConfig.when(TTS::takeLanguageToInstall).thenReturn("pt-BR");
    when(mTts.isLanguageAvailable(Locale.forLanguageTag("pt-BR"))).thenReturn(TextToSpeech.LANG_COUNTRY_AVAILABLE);
    mPlayer.refreshLanguages();
    assertEquals("pt-BR", mLanguage);
    assertTrue(TtsPlayer.isEnabled());
  }

  @Test
  public void unmuteWithoutDownloadedVoiceDoesNotTakeFocus()
  {
    when(mTts.isLanguageAvailable(any())).thenReturn(TextToSpeech.LANG_MISSING_DATA);
    mPlayer.refreshLanguages();
    // Assistant can unmute directly, without going through voice settings.
    TtsPlayer.setEnabled(true);
    assertFalse(mEnabled);
    mPlayer.playTurnNotifications(new String[] {"Left"});
    verify(mAudio, never()).requestAudioFocus(any(AudioFocusRequest.class));
  }

  @Test
  public void languageCheckFailureStopsCurrentSpeech()
  {
    mPlayer.speak("Left");
    when(mTts.isLanguageAvailable(Locale.forLanguageTag("pt-PT"))).thenThrow(new IllegalArgumentException());
    mPlayer.refreshLanguages();
    assertTrue(mPlayer.getLanguages().isEmpty());
    assertEquals(TtsPlayer.State.UNAVAILABLE, TtsPlayer.getState());
    verify(mTts).stop();
    verifyFocusReleased();
  }

  @Test
  public void lossFromAbandonedRequestCannotStopNewSpeech()
  {
    mPlayer.speak("Left");
    final var old = shadowOf(mAudio).getLastAudioFocusRequest().listener;
    mPlayer.stop();
    clearInvocations(mTts, mAudio);
    mPlayer.speak("Right");
    old.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS);
    verify(mTts, never()).stop();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish("Right", TextToSpeech.QUEUE_FLUSH);
    verifyFocusReleased();
  }

  @Test
  public void engineSwitchReleasesOldFocusAndIgnoresLateCompletion()
  {
    mPlayer.speak("Left");
    final TextToSpeech oldEngine = mTts;
    final UtteranceProgressListener oldProgress = mProgress;
    final String oldId = speechId("Left", TextToSpeech.QUEUE_FLUSH);
    mResolver.notifyChange(Settings.Secure.getUriFor("tts_default_synth"), null);
    mMainLooper.idle();
    verify(oldEngine).shutdown();
    verifyFocusReleased();

    // Settings can open or navigation can end while the replacement engine is still starting.
    mPlayer.refreshLanguages();
    assertEquals(TtsPlayer.State.INITIALIZING, TtsPlayer.getState());
    verify(mTts, never()).isLanguageAvailable(any());
    mPlayer.stop();
    verify(mTts, never()).stop();
    clearInvocations(mAudio);
    finishInit();
    mPlayer.speak("Right");
    oldProgress.onDone(oldId);
    mMainLooper.idle();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish("Right", TextToSpeech.QUEUE_FLUSH);
    verifyFocusReleased();
  }

  @Test
  public void stalledReplacementTimesOutEvenWhenTheEngineReportsBusy()
  {
    when(mTts.isSpeaking()).thenReturn(true);
    mPlayer.speak("Left");
    final String first = speechId("Left", TextToSpeech.QUEUE_FLUSH);
    mMainLooper.idleFor(Duration.ofSeconds(20));
    mPlayer.speak("Right");
    mProgress.onStart(first);
    mMainLooper.idleFor(Duration.ofSeconds(11));
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    mMainLooper.idleFor(Duration.ofSeconds(20));
    verify(mTts).stop();
    verifyFocusReleased();
  }

  @Test
  public void longSpeechReleasesFocusWhenItGoesIdleWithoutACallback()
  {
    when(mTts.isSpeaking()).thenReturn(true, false);
    mPlayer.speak("Long instruction");
    mProgress.onStart(speechId("Long instruction", TextToSpeech.QUEUE_FLUSH));
    mMainLooper.idleFor(Duration.ofSeconds(45));
    verify(mTts, never()).stop();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    mMainLooper.idleFor(Duration.ofSeconds(30));
    verifyFocusReleased();
  }

  @Test
  public void wrongThreadFailsBeforeSubmittingSpeech() throws Exception
  {
    assumeTrue(BuildConfig.DEBUG);
    final FutureTask<AssertionError> task =
        new FutureTask<>(() -> assertThrows(AssertionError.class, () -> mPlayer.speak("Exit")));
    new Thread(task).start();
    task.get();
    mMainLooper.idle();
    verify(mAudio, never()).requestAudioFocus(any(AudioFocusRequest.class));
  }
}
