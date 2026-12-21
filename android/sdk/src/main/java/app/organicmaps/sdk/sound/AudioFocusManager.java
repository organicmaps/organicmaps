package app.organicmaps.sdk.sound;

import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioManager;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.media.AudioAttributesCompat;
import androidx.media.AudioFocusRequestCompat;
import androidx.media.AudioManagerCompat;
import app.organicmaps.sdk.util.log.Logger;

final class AudioFocusManager
{
  public interface OnAudioFocusLost
  {
    void onAudioFocusLost();
  }

  public static final AudioAttributes AUDIO_ATTRIBUTES =
      new AudioAttributes.Builder()
          .setUsage(AudioAttributes.USAGE_ASSISTANCE_NAVIGATION_GUIDANCE)
          .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
          .build();
  public static final AudioAttributes HANDSFREE_AUDIO_ATTRIBUTES =
      new AudioAttributes.Builder()
          .setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
          .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
          .build();

  private static final String TAG = AudioFocusManager.class.getSimpleName();

  @NonNull
  private final AudioManager mAudioManager;
  @NonNull
  private final OnAudioFocusLost mOnAudioFocusLost;
  @Nullable
  private AudioFocusRequestCompat mAudioFocusRequest;
  private long mFocusGeneration;

  public AudioFocusManager(@NonNull Context context, @NonNull OnAudioFocusLost onAudioFocusLost)
  {
    mAudioManager = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
    mOnAudioFocusLost = onAudioFocusLost;
  }

  public boolean requestAudioFocus(@NonNull AudioAttributes attributes)
  {
    final long generation = ++mFocusGeneration;
    final AudioAttributesCompat audioAttributesCompat = new AudioAttributesCompat.Builder()
                                                            .setUsage(attributes.getUsage())
                                                            .setContentType(attributes.getContentType())
                                                            .build();
    final AudioFocusRequestCompat request =
        new AudioFocusRequestCompat.Builder(AudioManagerCompat.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK)
            .setAudioAttributes(audioAttributesCompat)
            .setOnAudioFocusChangeListener(change -> {
              if (generation == mFocusGeneration)
                onAudioFocusChange(change);
            })
            .build();
    if (AudioManagerCompat.requestAudioFocus(mAudioManager, request) != AudioManager.AUDIOFOCUS_REQUEST_GRANTED)
    {
      // Android registers the listener before deciding whether to grant focus.
      AudioManagerCompat.abandonAudioFocusRequest(mAudioManager, request);
      Logger.w(TAG, "Audio focus request failed");
      return false;
    }
    mAudioFocusRequest = request;
    return true;
  }

  public void releaseAudioFocus()
  {
    if (mAudioFocusRequest != null)
    {
      ++mFocusGeneration;
      AudioManagerCompat.abandonAudioFocusRequest(mAudioManager, mAudioFocusRequest);
      mAudioFocusRequest = null;
    }
  }

  public boolean isMusicActive()
  {
    return mAudioManager.isMusicActive();
  }

  private void onAudioFocusChange(int focusChange)
  {
    Logger.i(TAG, "Audio focus change: " + focusChange);
    if (mAudioFocusRequest != null
        && (focusChange == AudioManager.AUDIOFOCUS_LOSS || focusChange == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT))
      mOnAudioFocusLost.onAudioFocusLost();
    // Continue playing (potentially important) voice command on AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK.
  }
}
