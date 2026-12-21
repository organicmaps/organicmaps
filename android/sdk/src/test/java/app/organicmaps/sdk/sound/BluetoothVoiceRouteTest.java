package app.organicmaps.sdk.sound;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.verifyNoInteractions;
import static org.mockito.Mockito.when;

import android.media.AudioDeviceInfo;
import android.media.AudioManager;
import android.os.Looper;
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import java.time.Duration;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Deque;
import java.util.List;
import java.util.concurrent.ExecutorService;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(manifest = Config.NONE, sdk = 31)
public class BluetoothVoiceRouteTest
{
  private final AudioManager mAudioManager = mock(AudioManager.class);
  private final AudioDeviceInfo mCar = mock(AudioDeviceInfo.class);
  private final List<Boolean> mPreparationResults = new ArrayList<>();
  private final Runnable mOnLost = mock(Runnable.class);
  private final Deque<Runnable> mWorkerTasks = new ArrayDeque<>();
  private MockedStatic<ThreadPool> mThreadPool;

  @Before
  public void setUp()
  {
    when(mCar.getId()).thenReturn(42);
    when(mCar.getType()).thenReturn(AudioDeviceInfo.TYPE_BLUETOOTH_SCO);
    when(mAudioManager.getAvailableCommunicationDevices()).thenReturn(List.of(mCar));
    when(mAudioManager.setCommunicationDevice(mCar)).thenReturn(true);
    final ExecutorService worker = mock(ExecutorService.class);
    doAnswer(invocation -> {
      mWorkerTasks.add(invocation.getArgument(0));
      return null;
    })
        .when(worker)
        .execute(any(Runnable.class));
    mThreadPool = mockStatic(ThreadPool.class);
    mThreadPool.when(ThreadPool::getWorker).thenReturn(worker);
  }

  @After
  public void tearDown()
  {
    mThreadPool.close();
  }

  @Test
  public void waitsForTheSelectedDeviceAndReportsRouteLoss()
  {
    final BluetoothVoiceRoute route = startRoute();
    final AudioManager.OnCommunicationDeviceChangedListener listener = getListener();
    listener.onCommunicationDeviceChanged(mock(AudioDeviceInfo.class));
    assertTrue(mPreparationResults.isEmpty());

    listener.onCommunicationDeviceChanged(mCar);
    listener.onCommunicationDeviceChanged(mCar);
    mWorkerTasks.remove().run(); // An older snapshot without a device must not undo the listener's confirmation.
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(4));
    assertEquals(List.of(true), mPreparationResults);
    verifyNoInteractions(mOnLost);

    listener.onCommunicationDeviceChanged(null);
    verify(mOnLost).run();
    route.close();
    verify(mAudioManager).clearCommunicationDevice();
    verify(mAudioManager).setMode(AudioManager.MODE_NORMAL);
  }

  @Test
  public void timeoutFallsBackOnceAndIgnoresLateConfirmation()
  {
    when(mAudioManager.getCommunicationDevice()).thenReturn(mCar);
    startRoute();
    final AudioManager.OnCommunicationDeviceChangedListener listener = getListener();
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(4));
    listener.onCommunicationDeviceChanged(mCar);
    mWorkerTasks.remove().run();
    Shadows.shadowOf(Looper.getMainLooper()).idle();

    assertEquals(List.of(false), mPreparationResults);
    verify(mAudioManager).clearCommunicationDevice();
    verify(mAudioManager).removeOnCommunicationDeviceChangedListener(listener);
  }

  @Test
  public void confirmsAnAlreadyActiveDeviceFromTheWorkerSnapshot()
  {
    when(mAudioManager.getCommunicationDevice()).thenReturn(mCar);
    final BluetoothVoiceRoute route = startRoute();
    verify(mAudioManager, never()).getCommunicationDevice();
    assertTrue(mPreparationResults.isEmpty());

    mWorkerTasks.remove().run();
    assertTrue(mPreparationResults.isEmpty());
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    assertEquals(List.of(true), mPreparationResults);
    route.close();
  }

  @Test
  public void usesTheActiveDeviceWhenMultipleScoDevicesAreAvailable()
  {
    final AudioDeviceInfo headset = mock(AudioDeviceInfo.class);
    when(headset.getId()).thenReturn(43);
    when(headset.getType()).thenReturn(AudioDeviceInfo.TYPE_BLUETOOTH_SCO);
    when(mAudioManager.getAvailableCommunicationDevices()).thenReturn(List.of(headset, mCar));
    when(mAudioManager.getCommunicationDevice()).thenReturn(mCar);

    final BluetoothVoiceRoute route = startRoute();
    verify(mAudioManager, never()).getCommunicationDevice();
    verify(mAudioManager, never()).setCommunicationDevice(any());

    mWorkerTasks.remove().run();
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    verify(mAudioManager).setCommunicationDevice(mCar);
    route.close();
  }

  @Test
  public void cancellationIgnoresLateConfirmationAndTimeout()
  {
    final BluetoothVoiceRoute route = startRoute();
    final AudioManager.OnCommunicationDeviceChangedListener listener = getListener();
    route.close();
    listener.onCommunicationDeviceChanged(mCar);
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(4));

    assertTrue(mPreparationResults.isEmpty());
    verifyNoInteractions(mOnLost);
    verify(mAudioManager).clearCommunicationDevice();
  }

  @Test
  public void leavesTheCommunicationDeviceAloneDuringACall()
  {
    when(mAudioManager.getMode()).thenReturn(AudioManager.MODE_IN_CALL);
    assertNull(BluetoothVoiceRoute.create(mAudioManager, mPreparationResults::add, mOnLost));
    assertTrue(mPreparationResults.isEmpty());
    verifyNoInteractions(mOnLost);
  }

  private BluetoothVoiceRoute startRoute()
  {
    final BluetoothVoiceRoute route = BluetoothVoiceRoute.create(mAudioManager, mPreparationResults::add, mOnLost);
    assertNotNull(route);
    route.start();
    return route;
  }

  private AudioManager.OnCommunicationDeviceChangedListener getListener()
  {
    final var captor = ArgumentCaptor.forClass(AudioManager.OnCommunicationDeviceChangedListener.class);
    verify(mAudioManager).addOnCommunicationDeviceChangedListener(any(), captor.capture());
    return captor.getValue();
  }
}
