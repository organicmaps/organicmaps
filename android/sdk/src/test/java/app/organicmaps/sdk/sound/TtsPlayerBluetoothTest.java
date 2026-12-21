package app.organicmaps.sdk.sound;

import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.anyString;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.content.Context;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.os.Bundle;
import android.os.Looper;
import android.speech.tts.TextToSpeech;
import android.speech.tts.UtteranceProgressListener;
import app.organicmaps.sdk.util.log.Logger;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.util.ReflectionHelpers;

@RunWith(RobolectricTestRunner.class)
@Config(manifest = Config.NONE, sdk = 31)
public class TtsPlayerBluetoothTest
{
  @Test
  public void waitsForBluetoothAndReleasesItAfterBothUtterances()
  {
    final TtsPlayer player = TtsPlayer.INSTANCE;
    final Context context = mock(Context.class);
    final AudioManager audioManager = mock(AudioManager.class);
    final AudioFocusManager focusManager = mock(AudioFocusManager.class);
    final TextToSpeech tts = mock(TextToSpeech.class);
    final AudioDeviceInfo car = mock(AudioDeviceInfo.class);
    when(context.getSystemService(AudioManager.class)).thenReturn(audioManager);
    when(car.getId()).thenReturn(42);
    when(car.getType()).thenReturn(AudioDeviceInfo.TYPE_BLUETOOTH_SCO);
    when(audioManager.getAvailableCommunicationDevices()).thenReturn(List.of(car));
    when(audioManager.setCommunicationDevice(car)).thenReturn(true);
    when(focusManager.requestAudioFocus(AudioFocusManager.HANDSFREE_AUDIO_ATTRIBUTES)).thenReturn(true);

    try (var config = mockStatic(app.organicmaps.sdk.util.Config.TTS.class); var logger = mockStatic(Logger.class))
    {
      config.when(app.organicmaps.sdk.util.Config.TTS::isEnabled).thenReturn(true);
      config.when(app.organicmaps.sdk.util.Config.TTS::isBluetoothHandsfreeEnabled).thenReturn(true);
      ReflectionHelpers.setField(player, "mContext", context);
      ReflectionHelpers.setField(player, "mAudioFocusManager", focusManager);
      ReflectionHelpers.setField(player, "mTts", tts);
      final UtteranceProgressListener progress = ReflectionHelpers.getField(player, "mUtteranceProgressListener");

      player.playTurnNotifications(new String[] {"Turn left", "Then turn right"});
      verify(tts, never()).speak(any(CharSequence.class), anyInt(), any(Bundle.class), anyString());

      final var routeListener = ArgumentCaptor.forClass(AudioManager.OnCommunicationDeviceChangedListener.class);
      verify(audioManager).addOnCommunicationDeviceChangedListener(any(), routeListener.capture());
      routeListener.getValue().onCommunicationDeviceChanged(car);
      verify(tts).setAudioAttributes(AudioFocusManager.HANDSFREE_AUDIO_ATTRIBUTES);

      final var firstId = ArgumentCaptor.forClass(String.class);
      final var lastId = ArgumentCaptor.forClass(String.class);
      verify(tts).speak(eq("Turn left"), eq(TextToSpeech.QUEUE_FLUSH), any(Bundle.class), firstId.capture());
      verify(tts).speak(eq("Then turn right"), eq(TextToSpeech.QUEUE_ADD), any(Bundle.class), lastId.capture());

      progress.onDone(firstId.getValue());
      progress.onDone(firstId.getValue());
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      verify(audioManager, never()).clearCommunicationDevice();

      progress.onDone(lastId.getValue());
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      verify(audioManager).clearCommunicationDevice();
    }
    finally
    {
      player.stop();
      ReflectionHelpers.setField(player, "mTts", null);
      ReflectionHelpers.setField(player, "mAudioFocusManager", null);
      ReflectionHelpers.setField(player, "mContext", null);
    }
  }
}
