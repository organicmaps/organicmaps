package app.organicmaps.sdk.sound;

import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.RequiresApi;
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.sdk.util.log.Logger;
import java.util.ArrayList;
import java.util.List;
import java.util.function.Consumer;

@RequiresApi(31)
final class BluetoothVoiceRoute
{
  private static final String TAG = BluetoothVoiceRoute.class.getSimpleName();
  private static final long CONNECTION_TIMEOUT_MILLIS = 3000;

  @NonNull
  private final AudioManager mAudioManager;
  @NonNull
  private final List<AudioDeviceInfo> mScoDevices;
  @NonNull
  private final Consumer<Boolean> mOnPrepared;
  @NonNull
  private final Runnable mOnLost;
  private final AudioManager.OnCommunicationDeviceChangedListener mListener = this::onDeviceChanged;
  private final Runnable mTimeout = this::fail;
  private int mSelectedDeviceId;
  private boolean mListenerRegistered;
  private boolean mModeChanged;
  private boolean mRequested;
  private boolean mReady;
  private boolean mClosed;

  private BluetoothVoiceRoute(@NonNull AudioManager audioManager, @NonNull List<AudioDeviceInfo> scoDevices,
                              @NonNull Consumer<Boolean> onPrepared, @NonNull Runnable onLost)
  {
    mAudioManager = audioManager;
    mScoDevices = scoDevices;
    mOnPrepared = onPrepared;
    mOnLost = onLost;
  }

  @Nullable
  static BluetoothVoiceRoute create(@NonNull AudioManager audioManager, @NonNull Consumer<Boolean> onPrepared,
                                    @NonNull Runnable onLost)
  {
    if (audioManager.getMode() != AudioManager.MODE_NORMAL)
      return null;

    final List<AudioDeviceInfo> scoDevices = new ArrayList<>();
    for (AudioDeviceInfo device : audioManager.getAvailableCommunicationDevices())
    {
      if (device.getType() == AudioDeviceInfo.TYPE_BLUETOOTH_SCO)
        scoDevices.add(device);
    }
    return scoDevices.isEmpty() ? null : new BluetoothVoiceRoute(audioManager, scoDevices, onPrepared, onLost);
  }

  void start()
  {
    UiThread.runLater(mTimeout, CONNECTION_TIMEOUT_MILLIS);
    if (mScoDevices.size() == 1)
    {
      requestRoute(mScoDevices.get(0));
      return;
    }

    // With multiple headsets, use the device Android has already selected.
    readCommunicationDevice(current -> {
      if (current != null)
      {
        for (AudioDeviceInfo candidate : mScoDevices)
        {
          if (candidate.getId() == current.getId())
          {
            requestRoute(candidate);
            return;
          }
        }
      }
      fail();
    });
  }

  private void requestRoute(@NonNull AudioDeviceInfo device)
  {
    if (mAudioManager.getMode() != AudioManager.MODE_NORMAL)
    {
      fail();
      return;
    }

    mSelectedDeviceId = device.getId();
    try
    {
      mAudioManager.addOnCommunicationDeviceChangedListener(UiThread::runLater, mListener);
      mListenerRegistered = true;
      mAudioManager.setMode(AudioManager.MODE_IN_COMMUNICATION);
      mModeChanged = true;
      mRequested = mAudioManager.setCommunicationDevice(device);
    }
    catch (IllegalArgumentException | SecurityException e)
    {
      // The selected device can disappear between enumeration and selection.
      Logger.w(TAG, "Could not select the Bluetooth hands-free audio device", e);
    }

    if (!mRequested)
    {
      fail();
      return;
    }

    readCommunicationDevice(this::onDeviceChanged);
  }

  private void readCommunicationDevice(@NonNull Consumer<AudioDeviceInfo> callback)
  {
    // Android can block while it applies a pending device change.
    ThreadPool.getWorker().execute(() -> {
      final AudioDeviceInfo current = mAudioManager.getCommunicationDevice();
      UiThread.runLater(() -> {
        if (!mClosed && !mReady)
          callback.accept(current);
      });
    });
  }

  void close()
  {
    if (mClosed)
      return;
    mClosed = true;
    UiThread.cancelDelayedTasks(mTimeout);
    if (mListenerRegistered)
      mAudioManager.removeOnCommunicationDeviceChangedListener(mListener);
    if (mRequested)
      mAudioManager.clearCommunicationDevice();
    if (mModeChanged)
      mAudioManager.setMode(AudioManager.MODE_NORMAL);
  }

  boolean isReady()
  {
    return mReady && !mClosed;
  }

  private void onDeviceChanged(@Nullable AudioDeviceInfo device)
  {
    if (mClosed)
      return;

    if (device != null && device.getId() == mSelectedDeviceId)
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

  private void fail()
  {
    close();
    mOnPrepared.accept(false);
  }
}
