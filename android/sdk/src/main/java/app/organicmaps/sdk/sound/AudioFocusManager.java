package app.organicmaps.sdk.sound;

import android.content.Context;
import android.media.AudioAttributes;
import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.RequiresApi;
import androidx.media.AudioAttributesCompat;
import androidx.media.AudioFocusRequestCompat;
import androidx.media.AudioManagerCompat;
import app.organicmaps.sdk.util.log.Logger;

final class AudioFocusManager
{
  public static final AudioAttributes AUDIO_ATTRIBUTES =
      new AudioAttributes.Builder()
          .setUsage(AudioAttributes.USAGE_ASSISTANCE_NAVIGATION_GUIDANCE)
          .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
          .build();

  private static final String TAG = AudioFocusManager.class.getSimpleName();

  @NonNull
  private final AudioManager mAudioManager;
  @NonNull
  private final Runnable mOnAudioFocusLost;
  @Nullable
  private FocusRequest mFocus;

  private final class FocusRequest implements AudioManager.OnAudioFocusChangeListener
  {
    final AudioFocusRequestCompat mRequest =
        new AudioFocusRequestCompat.Builder(AudioManagerCompat.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK)
            .setAudioAttributes(AudioAttributesCompat.wrap(AUDIO_ATTRIBUTES))
            .setOnAudioFocusChangeListener(this)
            .build();

    @Override
    public void onAudioFocusChange(int change)
    {
      // A late loss belongs to the request that registered this listener.
      if (mFocus == this
          && (change == AudioManager.AUDIOFOCUS_LOSS || change == AudioManager.AUDIOFOCUS_LOSS_TRANSIENT))
        mOnAudioFocusLost.run();
    }
  }

  public AudioFocusManager(@NonNull Context context, @NonNull Runnable onAudioFocusLost)
  {
    mAudioManager = (AudioManager) context.getSystemService(Context.AUDIO_SERVICE);
    mOnAudioFocusLost = onAudioFocusLost;
  }

  public boolean requestAudioFocus()
  {
    if (mFocus != null)
      return true;

    final FocusRequest focus = new FocusRequest();
    if (AudioManagerCompat.requestAudioFocus(mAudioManager, focus.mRequest) != AudioManager.AUDIOFOCUS_REQUEST_GRANTED)
    {
      // Android registers the listener before deciding whether to grant focus.
      AudioManagerCompat.abandonAudioFocusRequest(mAudioManager, focus.mRequest);
      Logger.w(TAG, "Audio focus request failed");
      return false;
    }

    mFocus = focus;
    if (isBluetoothScoDeviceUsed())
    {
      Logger.d(TAG, "Bluetooth SCO device is used for audio output");
      mAudioManager.setMode(AudioManager.MODE_IN_COMMUNICATION);
    }
    else
      mAudioManager.setMode(AudioManager.MODE_NORMAL);
    return true;
  }

  public void releaseAudioFocus()
  {
    if (mFocus == null)
      return;

    final FocusRequest focus = mFocus;
    mFocus = null;
    AudioManagerCompat.abandonAudioFocusRequest(mAudioManager, focus.mRequest);
    mAudioManager.setMode(AudioManager.MODE_NORMAL);
  }

  public boolean isMusicActive()
  {
    return mAudioManager.isMusicActive();
  }

  private boolean isBluetoothScoDeviceUsed()
  {
    if (!mAudioManager.isBluetoothScoAvailableOffCall())
      return false;

    return android.os.Build.VERSION.SDK_INT >= 31 ? ImplApi31.isBluetoothScoOn(mAudioManager)
                                                  : mAudioManager.isBluetoothScoOn();
  }

  @RequiresApi(31)
  private static class ImplApi31
  {
    private static boolean isBluetoothScoOn(@NonNull AudioManager audioManager)
    {
      final AudioDeviceInfo device = audioManager.getCommunicationDevice();
      return device != null && device.getType() == AudioDeviceInfo.TYPE_BLUETOOTH_SCO;
    }
  }
}
