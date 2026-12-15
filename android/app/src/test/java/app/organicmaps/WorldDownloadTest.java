package app.organicmaps;

import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.ERR_FILE_IN_PROGRESS;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.app.Application;
import app.organicmaps.sdk.DownloadResourcesLegacyActivity.Listener;
import app.organicmaps.sdk.MapsReadiness;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.util.log.Logger;
import com.google.android.material.progressindicator.LinearProgressIndicator;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.MockedStatic;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.android.controller.ActivityController;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, shadows = WorldDownloadTest.Downloads.class)
public class WorldDownloadTest
{
  @Implements(app.organicmaps.sdk.DownloadResourcesLegacyActivity.class)
  public static class Downloads
  {
    private static Listener sOwner;
    private static int sBytes;

    @Implementation
    public static String[] nativeGetMissingWorldFiles()
    {
      return new String[] {"World.mwm"};
    }

    @Implementation
    public static int nativeGetBytesToDownload(boolean checkSpace)
    {
      return sOwner == null ? sBytes : ERR_FILE_IN_PROGRESS;
    }

    @Implementation
    public static int nativeStartNextFileDownload(Listener listener)
    {
      assertNull(sOwner);
      sOwner = listener;
      return ERR_FILE_IN_PROGRESS;
    }

    @Implementation
    public static void nativeCancelCurrentFile()
    {
      sOwner = null;
    }
  }

  private final LocationHelper mLocation = mock(LocationHelper.class);
  private MockedStatic<MwmApplication> mApplication;
  private MockedStatic<app.organicmaps.sdk.util.Config> mConfig;
  private MockedStatic<Logger> mLogger;

  @Before
  public void setUp()
  {
    Downloads.sOwner = null;
    Downloads.sBytes = 100;
    mLogger = mockStatic(Logger.class);
    mConfig = mockStatic(app.organicmaps.sdk.util.Config.class);
    final var host = mock(MwmApplication.class);
    final var ready = mock(MapsReadiness.class);
    when(ready.isReady()).thenReturn(true);
    when(host.getMapsReadiness()).thenReturn(ready);
    when(host.getLocationHelper()).thenReturn(mLocation);
    mApplication = mockStatic(MwmApplication.class);
    mApplication.when(() -> MwmApplication.from(any())).thenReturn(host);
  }

  @After
  public void tearDown()
  {
    mApplication.close();
    mConfig.close();
    mLogger.close();
  }

  private static ActivityController<DownloadResourcesLegacyActivity> openSetup()
  {
    final var setup = Robolectric.buildActivity(DownloadResourcesLegacyActivity.class);
    setup.get().setTheme(R.style.MwmTheme_DownloadResourcesLegacy);
    return setup.create().start().resume();
  }

  @Test
  public void secondTaskLeavesTheFirstDownloadControllable()
  {
    try (var first = openSetup())
    {
      final var button = first.get().findViewById(R.id.btn_download_resources);
      button.performClick();
      first.pause();
      try (var second = openSetup())
      {
        assertTrue(second.get().isFinishing());
      }
      first.resume();
      assertFalse(first.get().isFinishing());
      assertNotNull(Downloads.sOwner);

      button.performClick();
      assertNull(Downloads.sOwner);
      button.performClick();
      assertNotNull(Downloads.sOwner);
    }
    assertNull(Downloads.sOwner);
  }

  @Test
  public void staleDownloadButtonCannotReplaceAnotherTasksRequest()
  {
    try (var first = openSetup(); var second = openSetup())
    {
      first.get().findViewById(R.id.btn_download_resources).performClick();
      second.get().findViewById(R.id.btn_download_resources).performClick();
      assertTrue(second.get().isFinishing());
      assertNotNull(Downloads.sOwner);
    }
  }

  @Test
  public void storageErrorOnResumeKeepsLocationUpdatesForRetry()
  {
    try (var setup = openSetup())
    {
      setup.pause();
      Downloads.sBytes = app.organicmaps.sdk.DownloadResourcesLegacyActivity.ERR_DISK_ERROR;
      setup.resume();
      assertFalse(setup.get().isFinishing());
      verify(mLocation, times(2)).addListener(any());
    }
  }

  @Test
  public void pausedSetupSeesFilesCompletedInAnotherTask()
  {
    try (var setup = openSetup())
    {
      setup.pause();
      Downloads.sBytes = 0;
      setup.resume();
      assertTrue(setup.get().isFinishing());
    }
  }

  @Test
  public void pausedProgressSurvivesReturnAndContinue()
  {
    try (var setup = openSetup())
    {
      final var button = setup.get().findViewById(R.id.btn_download_resources);
      final LinearProgressIndicator progress = setup.get().findViewById(R.id.progressbar);
      button.performClick();
      Downloads.sOwner.onProgress(30);
      button.performClick();

      // A 20-byte file was completed before the pause, native progress restarts from the remaining 80.
      Downloads.sBytes = 80;
      setup.pause().resume();
      assertEquals(30, progress.getProgress());
      button.performClick();
      assertEquals(100, progress.getMax());
      assertEquals(30, progress.getProgress());
      Downloads.sOwner.onProgress(15);
      assertEquals(35, progress.getProgress());
    }
  }
}
