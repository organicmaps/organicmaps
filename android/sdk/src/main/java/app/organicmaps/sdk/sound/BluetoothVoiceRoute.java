package app.organicmaps.sdk.sound;

import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.RequiresApi;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.sdk.util.log.Logger;
import java.util.function.Consumer;

@RequiresApi(31)
final class BluetoothVoiceRoute
{
  private static final String TAG = BluetoothVoiceRoute.class.getSimpleName();
  private static final long CONNECTION_TIMEOUT_MILLIS = 3000;

  @NonNull
  private final AudioManager mAudioManager;
  @NonNull
  private final AudioDeviceInfo mDevice;
  @NonNull
  private final Consumer<Boolean> mOnPrepared;
  @NonNull
  private final Runnable mOnLost;
  private final AudioManager.OnCommunicationDeviceChangedListener mListener = this::onDeviceChanged;
  private final Runnable mTimeout = this::onTimeout;
  private boolean mModeChanged;
  private boolean mRequested;
  private boolean mReady;
  private boolean mClosed;

  private BluetoothVoiceRoute(@NonNull AudioManager audioManager, @NonNull AudioDeviceInfo device,
                              @NonNull Consumer<Boolean> onPrepared, @NonNull Runnable onLost)
  {
    mAudioManager = audioManager;
    mDevice = device;
    mOnPrepared = onPrepared;
    mOnLost = onLost;
  }

  @Nullable
  static BluetoothVoiceRoute create(@NonNull AudioManager audioManager, @NonNull Consumer<Boolean> onPrepared,
                                    @NonNull Runnable onLost)
  {
    if (audioManager.getMode() != AudioManager.MODE_NORMAL)
      return null;

    final AudioDeviceInfo current = audioManager.getCommunicationDevice();
    AudioDeviceInfo soleScoDevice = null;
    boolean multipleScoDevices = false;
    for (AudioDeviceInfo device : audioManager.getAvailableCommunicationDevices())
    {
      if (device.getType() != AudioDeviceInfo.TYPE_BLUETOOTH_SCO)
        continue;
      if (current != null && device.getId() == current.getId())
        return new BluetoothVoiceRoute(audioManager, device, onPrepared, onLost);
      multipleScoDevices |= soleScoDevice != null;
      soleScoDevice = device;
    }
    return soleScoDevice == null || multipleScoDevices
      ? null
      : new BluetoothVoiceRoute(audioManager, soleScoDevice, onPrepared, onLost);
  }

  void start()
  {
    mAudioManager.addOnCommunicationDeviceChangedListener(UiThread::runLater, mListener);
    try
    {
      mAudioManager.setMode(AudioManager.MODE_IN_COMMUNICATION);
      mModeChanged = true;
      mRequested = mAudioManager.setCommunicationDevice(mDevice);
    }
    catch (IllegalArgumentException | SecurityException e)
    {
      // The selected device can disappear between enumeration and selection.
      Logger.w(TAG, "Could not select the Bluetooth hands-free audio device", e);
    }

    if (!mRequested)
    {
      close();
      mOnPrepared.accept(false);
      return;
    }

    UiThread.runLater(mTimeout, CONNECTION_TIMEOUT_MILLIS);
    onDeviceChanged(mAudioManager.getCommunicationDevice());
  }

  void close()
  {
    if (mClosed)
      return;
    mClosed = true;
    UiThread.cancelDelayedTasks(mTimeout);
    mAudioManager.removeOnCommunicationDeviceChangedListener(mListener);
    if (mRequested)
      mAudioManager.clearCommunicationDevice();
    if (mModeChanged)
      mAudioManager.setMode(AudioManager.MODE_NORMAL);
  }

  private void onDeviceChanged(@Nullable AudioDeviceInfo device)
  {
    if (mClosed)
      return;

    if (device != null && device.getId() == mDevice.getId())
    {
      if (!mReady)
      {
        mReady = true;
        UiThread.cancelDelayedTasks(mTimeout);
        mOnPrepared.accept(true);
      }
    }
    else if (mReady)
    {
      mOnLost.run();
    }
  }

  private void onTimeout()
  {
    close();
    mOnPrepared.accept(false);
  }
}
