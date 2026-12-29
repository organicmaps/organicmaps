package app.organicmaps.sdk.sound;

import static org.junit.Assert.assertThrows;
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
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.content.ContentResolver;
import android.content.Context;
import android.database.ContentObserver;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import android.os.Build;
import android.os.Bundle;
import android.os.Looper;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import android.util.Pair;
import app.organicmaps.sdk.BuildConfig;
import app.organicmaps.sdk.util.Config.TTS;
import java.time.Duration;
import java.util.List;
import java.util.concurrent.FutureTask;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.MockedConstruction;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;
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
      return List.of(new Pair<>("en-US", "English"));
    }

    @Implementation
    protected static void nativeEnableTurnNotifications(boolean enabled)
    {}

    @Implementation
    protected static void nativeSetTurnNotificationsLocale(String code)
    {}
  }

  private final TtsPlayer mPlayer = TtsPlayer.INSTANCE;
  private final AudioManager mAudio = mock(AudioManager.class);
  private final ContentResolver mResolver = mock(ContentResolver.class);
  private MockedConstruction<TextToSpeech> mEngines;
  private TextToSpeech.OnInitListener mInit;
  private TextToSpeech mTts;
  private UtteranceProgressListener mProgress;
  private MockedStatic<TTS> mConfig;
  private boolean mEnabled = true;

  @Before
  public void setUp()
  {
    mConfig = mockStatic(TTS.class);
    mConfig.when(TTS::isEnabled).thenAnswer(call -> mEnabled);
    mConfig.when(() -> TTS.setEnabled(anyBoolean())).thenAnswer(call -> {
      mEnabled = call.getArgument(0);
      return null;
    });
    final Context context = mock(Context.class);
    when(context.getApplicationContext()).thenReturn(context);
    when(context.getSystemService(Context.AUDIO_SERVICE)).thenReturn(mAudio);
    when(context.getContentResolver()).thenReturn(mResolver);
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O)
      when(mAudio.requestAudioFocus(any(AudioFocusRequest.class))).thenReturn(AudioManager.AUDIOFOCUS_REQUEST_GRANTED);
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
    shadowOf(Looper.getMainLooper()).idle();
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
    ReflectionHelpers.setField(mPlayer, "mUnavailable", false);
    ReflectionHelpers.setField(mPlayer, "mInitializing", false);
    ReflectionHelpers.setField(mPlayer, "mHasUsableLanguage", false);
    ReflectionHelpers.setStaticField(TtsPlayer.class, "sSupportedLanguages", null);
    mEngines.close();
    mConfig.close();
  }

  private String speechId(String text, int mode)
  {
    final var id = ArgumentCaptor.forClass(String.class);
    verify(mTts).speak(eq(text), eq(mode), any(Bundle.class), id.capture());
    return id.getValue();
  }

  private AudioFocusRequest focusRequest()
  {
    final var request = ArgumentCaptor.forClass(AudioFocusRequest.class);
    verify(mAudio).requestAudioFocus(request.capture());
    return request.getValue();
  }

  private void verifyFocusReleased()
  {
    final AudioFocusRequest request = focusRequest();
    verify(mAudio).abandonAudioFocusRequest(same(request));
  }

  private static AudioManager.OnAudioFocusChangeListener listener(AudioFocusRequest request)
  {
    return ReflectionHelpers.callInstanceMethod(request, "getOnAudioFocusChangeListener");
  }

  private void finish(String id)
  {
    mProgress.onDone(id);
    shadowOf(Looper.getMainLooper()).idle();
  }

  @Test
  public void carRadioRegainsFocusAfterOnePhraseWithoutLocalMusic()
  {
    mPlayer.playTurnNotifications(new String[] {"Exit"});
    verify(mTts, never()).playSilentUtterance(anyLong(), anyInt(), anyString());
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish(speechId("Exit", TextToSpeech.QUEUE_FLUSH));
    verifyFocusReleased();
    verify(mAudio, never()).setMode(anyInt());
    shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMinutes(1));
    verify(mTts, never()).stop();
  }

  @Test
  @Config(sdk = 23)
  @SuppressWarnings("deprecation")
  public void preOreoAbandonsTheSameListener()
  {
    when(mAudio.requestAudioFocus(any(), anyInt(), anyInt())).thenReturn(AudioManager.AUDIOFOCUS_REQUEST_GRANTED);
    mPlayer.speak("Exit");
    final var listener = ArgumentCaptor.forClass(AudioManager.OnAudioFocusChangeListener.class);
    verify(mAudio).requestAudioFocus(listener.capture(), anyInt(), anyInt());
    finish(speechId("Exit", TextToSpeech.QUEUE_FLUSH));
    verify(mAudio).abandonAudioFocus(same(listener.getValue()));
  }

  @Test
  public void earlyCompletionWaitsForRemainingSpeech()
  {
    when(mAudio.isMusicActive()).thenReturn(true);
    when(mTts.playSilentUtterance(anyLong(), eq(TextToSpeech.QUEUE_FLUSH), anyString())).thenAnswer(call -> {
      mProgress.onDone(call.getArgument(2));
      return TextToSpeech.SUCCESS;
    });
    mPlayer.speak("Exit");
    shadowOf(Looper.getMainLooper()).idle();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish(speechId("Exit", TextToSpeech.QUEUE_ADD));
    verifyFocusReleased();
  }

  @Test
  public void lastPhraseCanFailWhileFirstIsPlaying()
  {
    mPlayer.playTurnNotifications(new String[] {"Left", "Then right"});
    mProgress.onError(speechId("Then right", TextToSpeech.QUEUE_ADD), TextToSpeech.ERROR_SYNTHESIS);
    shadowOf(Looper.getMainLooper()).idle();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish(speechId("Left", TextToSpeech.QUEUE_FLUSH));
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
    shadowOf(Looper.getMainLooper()).idle();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish(speechId("Exit", TextToSpeech.QUEUE_FLUSH));
    verifyFocusReleased();
  }

  @Test
  public void rejectedSilenceFallsBackToImmediateSpeech()
  {
    when(mAudio.isMusicActive()).thenReturn(true);
    when(mTts.playSilentUtterance(anyLong(), anyInt(), anyString())).thenReturn(TextToSpeech.ERROR);
    mPlayer.speak("Exit");
    finish(speechId("Exit", TextToSpeech.QUEUE_FLUSH));
    verifyFocusReleased();
  }

  @Test
  public void rejectedReplacementStopsOldSpeechEvenWithoutACallback()
  {
    mPlayer.speak("Left");
    when(mTts.speak(eq("Right"), anyInt(), any(), anyString())).thenReturn(TextToSpeech.ERROR);
    mPlayer.speak("Right");
    verify(mTts).stop();
    verify(mAudio).abandonAudioFocusRequest(any());
  }

  @Test
  public void deniedRequestIsUnregisteredWithoutChangingAudioMode()
  {
    when(mAudio.requestAudioFocus(any(AudioFocusRequest.class))).thenReturn(AudioManager.AUDIOFOCUS_REQUEST_FAILED);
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
    final AudioFocusRequest request = focusRequest();
    final var listener = listener(request);
    listener.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK);
    verify(mTts, never()).stop();
    listener.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT);
    verify(mTts).stop();
    verify(mAudio).abandonAudioFocusRequest(same(request));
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
  public void languageCheckFailureStopsCurrentSpeech()
  {
    mPlayer.speak("Left");
    when(mTts.isLanguageAvailable(any())).thenThrow(new IllegalArgumentException());
    mPlayer.refreshLanguages();
    verify(mTts).stop();
    verifyFocusReleased();
  }

  @Test
  public void lossFromAbandonedRequestCannotStopNewSpeech()
  {
    mPlayer.speak("Left");
    final var old = listener(focusRequest());
    mPlayer.stop();
    clearInvocations(mTts, mAudio);
    mPlayer.speak("Right");
    old.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS);
    verify(mTts, never()).stop();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish(speechId("Right", TextToSpeech.QUEUE_FLUSH));
    verifyFocusReleased();
  }

  @Test
  public void rejectionAndErrorCallbackReleaseFocusOnlyOnce()
  {
    when(mTts.speak(eq("Left"), anyInt(), any(), anyString())).thenAnswer(call -> {
      mProgress.onError(call.getArgument(3), TextToSpeech.ERROR_INVALID_REQUEST);
      return TextToSpeech.ERROR;
    });
    mPlayer.speak("Left");
    shadowOf(Looper.getMainLooper()).idle();
    verifyFocusReleased();
  }

  @Test
  public void engineSwitchReleasesOldFocusAndIgnoresLateCompletion()
  {
    final var observer = ArgumentCaptor.forClass(ContentObserver.class);
    verify(mResolver).registerContentObserver(any(), eq(false), observer.capture());
    mPlayer.speak("Left");
    final TextToSpeech oldEngine = mTts;
    final UtteranceProgressListener oldProgress = mProgress;
    final String oldId = speechId("Left", TextToSpeech.QUEUE_FLUSH);
    observer.getValue().onChange(false);
    verify(oldEngine).shutdown();
    verifyFocusReleased();

    // Navigation can end while the replacement engine is still starting.
    mPlayer.stop();
    verify(mTts, never()).stop();
    clearInvocations(mAudio);
    finishInit();
    mPlayer.speak("Right");
    oldProgress.onDone(oldId);
    shadowOf(Looper.getMainLooper()).idle();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    finish(speechId("Right", TextToSpeech.QUEUE_FLUSH));
    verifyFocusReleased();
  }

  @Test
  public void stalledReplacementTimesOutEvenWhenTheEngineReportsBusy()
  {
    when(mTts.isSpeaking()).thenReturn(true);
    mPlayer.speak("Left");
    final String first = speechId("Left", TextToSpeech.QUEUE_FLUSH);
    shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(20));
    mPlayer.speak("Right");
    mProgress.onStart(first);
    shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(11));
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(20));
    verify(mTts).stop();
    verifyFocusReleased();
  }

  @Test
  public void longSpeechReleasesFocusWhenItGoesIdleWithoutACallback()
  {
    when(mTts.isSpeaking()).thenReturn(true, false);
    mPlayer.speak("Long instruction");
    mProgress.onStart(speechId("Long instruction", TextToSpeech.QUEUE_FLUSH));
    shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(45));
    verify(mTts, never()).stop();
    verify(mAudio, never()).abandonAudioFocusRequest(any());
    shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(30));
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
    shadowOf(Looper.getMainLooper()).idle();
    verify(mAudio, never()).requestAudioFocus(any(AudioFocusRequest.class));
  }
}
