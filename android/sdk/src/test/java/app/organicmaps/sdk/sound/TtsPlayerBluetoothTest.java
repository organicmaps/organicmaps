package app.organicmaps.sdk.sound;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.anyLong;
import static org.mockito.ArgumentMatchers.anyString;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.clearInvocations;
import static org.mockito.Mockito.inOrder;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.verifyNoInteractions;
import static org.mockito.Mockito.when;

import android.content.Context;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.os.Bundle;
import android.os.Looper;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import app.organicmaps.sdk.util.log.Logger;
import java.time.Duration;
import java.util.List;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.util.ReflectionHelpers;

@RunWith(RobolectricTestRunner.class)
@Config(manifest = Config.NONE, sdk = 31)
public class TtsPlayerBluetoothTest
{
  private final TtsPlayer mPlayer = TtsPlayer.INSTANCE;
  private final AudioManager mAudioManager = mock(AudioManager.class);
  private final AudioFocusManager mFocusManager = mock(AudioFocusManager.class);
  private final TextToSpeech mTts = mock(TextToSpeech.class);
  private final AudioDeviceInfo mCar = mock(AudioDeviceInfo.class);
  private MockedStatic<app.organicmaps.sdk.util.Config.TTS> mConfig;
  private MockedStatic<Logger> mLogger;
  private UtteranceProgressListener mProgress;

  @Before
  public void setUp()
  {
    final Context context = mock(Context.class);
    when(context.getSystemService(AudioManager.class)).thenReturn(mAudioManager);
    when(mCar.getId()).thenReturn(42);
    when(mCar.getType()).thenReturn(AudioDeviceInfo.TYPE_BLUETOOTH_SCO);
    when(mAudioManager.getAvailableCommunicationDevices()).thenReturn(List.of(mCar));
    when(mAudioManager.setCommunicationDevice(mCar)).thenReturn(true);
    when(mFocusManager.requestAudioFocus(AudioFocusManager.HANDSFREE_AUDIO_ATTRIBUTES)).thenReturn(true);

    mConfig = mockStatic(app.organicmaps.sdk.util.Config.TTS.class);
    mLogger = mockStatic(Logger.class);
    mConfig.when(app.organicmaps.sdk.util.Config.TTS::isEnabled).thenReturn(true);
    mConfig.when(app.organicmaps.sdk.util.Config.TTS::isBluetoothHandsfreeEnabled).thenReturn(true);
    ReflectionHelpers.setField(mPlayer, "mContext", context);
    ReflectionHelpers.setField(mPlayer, "mAudioFocusManager", mFocusManager);
    ReflectionHelpers.setField(mPlayer, "mTts", mTts);
    mProgress = ReflectionHelpers.getField(mPlayer, "mUtteranceProgressListener");
  }

  @After
  public void tearDown()
  {
    mPlayer.stop();
    ReflectionHelpers.setField(mPlayer, "mTts", null);
    ReflectionHelpers.setField(mPlayer, "mAudioFocusManager", null);
    ReflectionHelpers.setField(mPlayer, "mContext", null);
    mLogger.close();
    mConfig.close();
  }

  @Test
  public void waitsForBluetoothAndReleasesItAfterBothUtterances()
  {
    final String[] notifications = {"Turn left", "Then turn right"};
    mPlayer.playTurnNotifications(notifications);
    notifications[0] = "Turn around";
    verify(mTts, never()).speak(any(CharSequence.class), anyInt(), any(Bundle.class), anyString());
    confirmBluetoothRoute();
    verify(mTts).setAudioAttributes(AudioFocusManager.HANDSFREE_AUDIO_ATTRIBUTES);

    final var leadInId = ArgumentCaptor.forClass(String.class);
    final var firstId = ArgumentCaptor.forClass(String.class);
    final var lastId = ArgumentCaptor.forClass(String.class);
    final var playback = inOrder(mTts);
    playback.verify(mTts).playSilentUtterance(eq(1500L), eq(TextToSpeech.QUEUE_FLUSH), leadInId.capture());
    playback.verify(mTts).speak(eq("Turn left"), eq(TextToSpeech.QUEUE_ADD), any(Bundle.class), firstId.capture());
    playback.verify(mTts).speak(eq("Then turn right"), eq(TextToSpeech.QUEUE_ADD), any(Bundle.class), lastId.capture());

    mProgress.onDone(leadInId.getValue());
    mProgress.onDone(firstId.getValue());
    mProgress.onDone(firstId.getValue());
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    verify(mAudioManager, never()).clearCommunicationDevice();

    mProgress.onDone(lastId.getValue());
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    verify(mAudioManager).clearCommunicationDevice();
  }

  @Test
  public void routeFinishWithoutNewSpeechWaitsForArrivalFromPreviousUpdate()
  {
    final Runnable onFinished = mock(Runnable.class);
    mPlayer.playTurnNotifications(new String[] {"You have arrived"});
    assertTrue(mPlayer.finishNavigationSpeech(onFinished));
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    verify(mTts, never()).speak(any(CharSequence.class), anyInt(), any(Bundle.class), anyString());
    verifyNoInteractions(onFinished);

    confirmBluetoothRoute();
    completeHandsfreeLeadIn();
    final var arrivalId = ArgumentCaptor.forClass(String.class);
    verify(mTts).speak(eq("You have arrived"), eq(TextToSpeech.QUEUE_ADD), any(Bundle.class), arrivalId.capture());
    verifyNoInteractions(onFinished);

    mProgress.onDone(arrivalId.getValue());
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(11));
    verify(mAudioManager).clearCommunicationDevice();
    verify(mTts, never()).stop();
    verify(onFinished).run();
    assertFalse(mPlayer.finishNavigationSpeech(onFinished));
  }

  @Test
  public void routeFinishTimesOutIfArrivalSpeechDoesNotComplete()
  {
    final Runnable onFinished = mock(Runnable.class);
    mPlayer.playTurnNotifications(new String[] {"You have arrived"});
    confirmBluetoothRoute();
    assertTrue(mPlayer.finishNavigationSpeech(onFinished));

    Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(11));
    verify(mTts).stop();
    verify(mAudioManager).clearCommunicationDevice();
    verify(onFinished).run();
  }

  @Test
  public void routeFinishDoesNotWaitForVoicePreview()
  {
    final Runnable onFinished = mock(Runnable.class);
    mPlayer.speak("Test voice");
    assertFalse(mPlayer.finishNavigationSpeech(onFinished));
    verifyNoInteractions(onFinished);
  }

  @Test
  public void releasesHandsfreeRouteWhenVoicePreviewStopsReportingProgress()
  {
    mPlayer.speak("Test voice");
    confirmBluetoothRoute();
    clearInvocations(mFocusManager);

    Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(29));
    verify(mAudioManager, never()).clearCommunicationDevice();
    verify(mFocusManager, never()).releaseAudioFocus();

    Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(2));
    verify(mTts).stop();
    verify(mAudioManager).clearCommunicationDevice();
    verify(mAudioManager).setMode(AudioManager.MODE_NORMAL);
    verify(mFocusManager).releaseAudioFocus();
  }

  @Test
  public void oldPlaybackTimeoutCannotStopReplacementSpeech()
  {
    mConfig.when(app.organicmaps.sdk.util.Config.TTS::isBluetoothHandsfreeEnabled).thenReturn(false);
    when(mFocusManager.requestAudioFocus(AudioFocusManager.AUDIO_ATTRIBUTES)).thenReturn(true);
    mPlayer.speak("First prompt");
    verify(mTts).setAudioAttributes(AudioFocusManager.AUDIO_ATTRIBUTES);
    verify(mFocusManager).requestAudioFocus(AudioFocusManager.AUDIO_ATTRIBUTES);
    verify(mTts, never()).playSilentUtterance(anyLong(), anyInt(), anyString());
    verify(mTts).speak(eq("First prompt"), eq(TextToSpeech.QUEUE_FLUSH), any(Bundle.class), anyString());
    verifyNoInteractions(mAudioManager);

    Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(20));
    mPlayer.speak("Replacement prompt");
    clearInvocations(mTts, mFocusManager);

    Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(11));
    verify(mTts, never()).stop();
    verify(mFocusManager, never()).releaseAudioFocus();
  }

  @Test
  public void speaksWhenTheSilentLeadInIsRejected()
  {
    mConfig.when(app.organicmaps.sdk.util.Config.TTS::isBluetoothHandsfreeEnabled).thenReturn(false);
    when(mFocusManager.requestAudioFocus(AudioFocusManager.AUDIO_ATTRIBUTES)).thenReturn(true);
    when(mFocusManager.isMusicActive()).thenReturn(true);
    when(mTts.playSilentUtterance(anyLong(), anyInt(), anyString())).thenReturn(TextToSpeech.ERROR);

    mPlayer.playTurnNotifications(new String[] {"Turn left"});

    final var spokenId = ArgumentCaptor.forClass(String.class);
    verify(mTts).playSilentUtterance(anyLong(), eq(TextToSpeech.QUEUE_FLUSH), anyString());
    verify(mTts).speak(eq("Turn left"), eq(TextToSpeech.QUEUE_FLUSH), any(Bundle.class), spokenId.capture());
    clearInvocations(mFocusManager);
    mProgress.onDone(spokenId.getValue());
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    verify(mFocusManager).releaseAudioFocus();
  }

  @Test
  public void replacementSpeechKeepsHandsfreeRouteWhenOldUtteranceStops()
  {
    mPlayer.speak("First prompt");
    confirmBluetoothRoute();
    completeHandsfreeLeadIn();
    final var firstId = ArgumentCaptor.forClass(String.class);
    verify(mTts).speak(eq("First prompt"), eq(TextToSpeech.QUEUE_ADD), any(Bundle.class), firstId.capture());
    clearInvocations(mFocusManager);

    mPlayer.speak("Replacement prompt");
    final var replacementId = ArgumentCaptor.forClass(String.class);
    verify(mTts).speak(eq("Replacement prompt"), eq(TextToSpeech.QUEUE_FLUSH), any(Bundle.class),
                       replacementId.capture());
    verify(mTts).playSilentUtterance(anyLong(), anyInt(), anyString());
    mProgress.onStop(firstId.getValue(), true);
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    verifyNoInteractions(mFocusManager);
    verify(mAudioManager, never()).clearCommunicationDevice();

    mProgress.onDone(replacementId.getValue());
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    verify(mFocusManager).releaseAudioFocus();
    verify(mAudioManager).setCommunicationDevice(mCar);
    verify(mAudioManager).clearCommunicationDevice();
  }

  @Test
  public void rejectedReplacementStopsOldSpeechAndReleasesHandsfreeRoute()
  {
    mPlayer.speak("First prompt");
    confirmBluetoothRoute();
    when(mTts.speak(eq("Replacement prompt"), anyInt(), any(Bundle.class), anyString())).thenReturn(TextToSpeech.ERROR);

    mPlayer.speak("Replacement prompt");

    verify(mTts).stop();
    verify(mAudioManager).clearCommunicationDevice();
  }

  @Test
  public void replacementDuringHandsfreeLeadInKeepsTheDelay()
  {
    mPlayer.speak("First prompt");
    confirmBluetoothRoute();
    clearInvocations(mTts);

    mPlayer.speak("Replacement prompt");

    final var playback = inOrder(mTts);
    playback.verify(mTts).playSilentUtterance(eq(1500L), eq(TextToSpeech.QUEUE_FLUSH), anyString());
    playback.verify(mTts).speak(eq("Replacement prompt"), eq(TextToSpeech.QUEUE_ADD), any(Bundle.class), anyString());
    verify(mAudioManager, never()).clearCommunicationDevice();
  }

  private void completeHandsfreeLeadIn()
  {
    final var leadInId = ArgumentCaptor.forClass(String.class);
    verify(mTts).playSilentUtterance(eq(1500L), eq(TextToSpeech.QUEUE_FLUSH), leadInId.capture());
    mProgress.onDone(leadInId.getValue());
    Shadows.shadowOf(Looper.getMainLooper()).idle();
  }

  private void confirmBluetoothRoute()
  {
    final var routeListener = ArgumentCaptor.forClass(AudioManager.OnCommunicationDeviceChangedListener.class);
    verify(mAudioManager).addOnCommunicationDeviceChangedListener(any(), routeListener.capture());
    routeListener.getValue().onCommunicationDeviceChanged(mCar);
  }
}
