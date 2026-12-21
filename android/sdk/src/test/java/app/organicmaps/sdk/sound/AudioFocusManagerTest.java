package app.organicmaps.sdk.sound;

import static org.junit.Assert.assertFalse;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.same;
import static org.mockito.Mockito.inOrder;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.when;

import android.content.Context;
import android.media.AudioFocusRequest;
import android.media.AudioManager;
import app.organicmaps.sdk.util.log.Logger;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(manifest = Config.NONE, sdk = 31)
public class AudioFocusManagerTest
{
  @Test
  public void abandonsDeniedAudioFocusRequest()
  {
    final Context context = mock(Context.class);
    final AudioManager audioManager = mock(AudioManager.class);
    when(context.getSystemService(Context.AUDIO_SERVICE)).thenReturn(audioManager);
    when(audioManager.requestAudioFocus(any(AudioFocusRequest.class)))
        .thenReturn(AudioManager.AUDIOFOCUS_REQUEST_FAILED);

    try (var logger = mockStatic(Logger.class))
    {
      final AudioFocusManager manager = new AudioFocusManager(context, () -> {});
      assertFalse(manager.requestAudioFocus(AudioFocusManager.AUDIO_ATTRIBUTES));

      final var calls = inOrder(audioManager);
      final var request = ArgumentCaptor.forClass(AudioFocusRequest.class);
      calls.verify(audioManager).requestAudioFocus(request.capture());
      calls.verify(audioManager).abandonAudioFocusRequest(same(request.getValue()));
    }
  }
}
