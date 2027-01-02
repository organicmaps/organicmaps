package app.organicmaps.car.screens.maps.download;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.clearInvocations;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.robolectric.Shadows.shadowOf;

import android.os.Looper;
import androidx.annotation.NonNull;
import androidx.car.app.AppManager;
import androidx.car.app.OnDoneCallback;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarText;
import androidx.car.app.model.Header;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.PaneTemplate;
import androidx.car.app.model.Row;
import androidx.car.app.model.Template;
import androidx.car.app.testing.TestCarContext;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.R;
import app.organicmaps.car.screens.ErrorScreen;
import app.organicmaps.car.screens.maps.FakeStorage;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.sdk.util.log.Logger;
import java.time.Duration;
import java.util.ArrayList;
import java.util.List;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(shadows = {DownloaderScreenTest.Sdk.class, FakeStorage.class})
public class DownloaderScreenTest
{
  private static final long MB = 1024 * 1024;
  private static final Duration PROGRESS_DELAY = Duration.ofMillis(500);

  private final List<MockedStatic<?>> mStatics = new ArrayList<>();
  private final AppManager mAppManager = mock(AppManager.class);
  private TestCarContext mContext;
  private ScreenManager mScreens;
  private Screen mRoot;
  private boolean mCanDownload = true;

  @Before
  public void setUp()
  {
    FakeStorage.reset();
    mStatics.add(mockStatic(Logger.class));
    FakeStorage.add("Outdated", FakeStorage.ROOT, CountryItem.STATUS_UPDATABLE, true);
    FakeStorage.add("Missing", FakeStorage.ROOT, CountryItem.STATUS_DOWNLOADABLE, false);
    FakeStorage.add("Failed", FakeStorage.ROOT, CountryItem.STATUS_FAILED, false);
    FakeStorage.add("Queued", FakeStorage.ROOT, CountryItem.STATUS_ENQUEUED, false);

    mContext = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    mContext.overrideCarService(AppManager.class, mAppManager);
    mContext.getLifecycleOwner().mRegistry.setCurrentState(Lifecycle.State.RESUMED);
    mScreens = mContext.getCarService(ScreenManager.class);
    mRoot = new Screen(mContext) {
      @NonNull
      @Override
      public Template onGetTemplate()
      {
        return new MessageTemplate.Builder("Screen").build();
      }
    };
    mScreens.push(mRoot);
  }

  @After
  public void tearDown()
  {
    for (final MockedStatic<?> mocked : mStatics)
      mocked.close();
  }

  @Test
  public void mapsAreQueuedByTheirStatus()
  {
    final Screen downloader = open(true, "Outdated", "Missing", "Failed", "Queued");
    assertEquals("The update downloads the diff", List.of("Outdated"), FakeStorage.updated);
    assertEquals(List.of("Missing"), FakeStorage.downloaded);
    assertEquals("The retry keeps the downloaded files", List.of("Failed"), FakeStorage.retried);
    assertEquals(1, FakeStorage.callbacks.size());
    assertSame(downloader, mScreens.getTop());
  }

  @Test
  public void routeMapsAreDownloadedWithoutTerrain()
  {
    // The update would also queue the missing terrain.
    open(false, "Outdated", "Missing");
    assertTrue(FakeStorage.updated.isEmpty());
    assertEquals(List.of("Outdated", "Missing"), FakeStorage.downloaded);
  }

  @Test
  public void storageNotifiesWhileQueueing()
  {
    // E.g. a downloaded map is registered or there is no space for another one.
    FakeStorage.onQueue = id ->
    {
      if (id.equals("Missing"))
      {
        FakeStorage.latest.add(id);
        FakeStorage.notify(id, CountryItem.STATUS_DONE);
      }
      else
        FakeStorage.notify(id, CountryItem.STATUS_FAILED, CountryItem.ERROR_NO_INTERNET);
    };
    open(true, "Missing", "Failed");
    idle();
    assertTrue(mScreens.getTop() instanceof ErrorScreen);
  }

  @Test
  public void outdatedTerrainIsUpdatedInTheBackground()
  {
    // The map itself is latest, only its terrain needs an update.
    FakeStorage.latest.add("Outdated");
    final Screen downloader = open(true, "Outdated");
    assertEquals(List.of("Outdated"), FakeStorage.updated);
    assertTrue(FakeStorage.downloaded.isEmpty());
    idle();
    assertFalse(mScreens.getScreenStack().contains(downloader));
    assertSame(mRoot, mScreens.getTop());
    assertTrue("Terrain is not cancelled", FakeStorage.cancelled.isEmpty());
  }

  @Test
  public void finishesWhenAllMapsAreDownloaded()
  {
    final Screen downloader = open(true, "Missing");
    FakeStorage.latest.add("Missing");
    FakeStorage.notify("Missing", CountryItem.STATUS_DONE);
    idle();
    assertFalse(mScreens.getScreenStack().contains(downloader));
  }

  @Test
  public void leavingCancelsTheDownloads()
  {
    final Screen downloader = open(true, "Missing");
    downloader.finish();
    assertEquals(List.of("Missing"), FakeStorage.cancelled);
    assertNull(FakeStorage.callbacks.get(0));
    assertTrue(mScreens.getScreenStack().contains(mRoot));
    assertEquals(1, mScreens.getStackSize());
  }

  @Test
  public void leavingDoesNotCancelATransferStartedElsewhere()
  {
    FakeStorage.setStatus("Missing", CountryItem.STATUS_PROGRESS, false);
    final Screen downloader = open(true, "Missing");

    downloader.finish();

    assertTrue(FakeStorage.cancelled.isEmpty());
    assertTrue(FakeStorage.downloaded.isEmpty());
  }

  @Test
  public void paneShowsTheProgress()
  {
    final Screen downloader = open(true, "Missing");
    PaneTemplate template = (PaneTemplate) downloader.onGetTemplate();
    assertEquals("Map downloader", getTitle(template));
    Row row = template.getPane().getRows().get(0);
    assertEquals("Missing", text(row.getTitle()));
    assertEquals(List.of("Downloading…"), texts(row));
    assertEquals(1, template.getPane().getActions().size());

    FakeStorage.progress = new long[] {0, 40 * MB};
    template = (PaneTemplate) downloader.onGetTemplate();
    row = template.getPane().getRows().get(0);
    assertEquals("Show the total without rounding zero downloaded bytes up to 1 MB",
                 List.of("Downloading 0%", size(40 * MB)), texts(row));

    FakeStorage.progress = new long[] {10 * MB, 40 * MB};
    template = (PaneTemplate) downloader.onGetTemplate();
    row = template.getPane().getRows().get(0);
    assertEquals("The title stays the same, so the host refreshes the pane", "Missing", text(row.getTitle()));
    assertEquals(
        List.of("Downloading " + StringUtils.formatPercent(0.25, false), size(10 * MB) + " / " + size(40 * MB)),
        texts(row));
  }

  @Test
  public void paneTitleCountsTheMaps()
  {
    final Screen downloader = open(true, "Missing", "Failed");
    final PaneTemplate template = (PaneTemplate) downloader.onGetTemplate();
    assertEquals(mContext.getString(R.string.downloader_status_maps) + " (2)",
                 text(template.getPane().getRows().get(0).getTitle()));
  }

  @Test
  public void progressCountsOnlyTheQueuedMaps()
  {
    // A map with outdated terrain would show as transferred.
    FakeStorage.latest.add("Outdated");
    final Screen downloader = open(true, "Outdated", "Missing");
    downloader.onGetTemplate();
    assertEquals(List.of("Missing"), FakeStorage.progressMaps);

    FakeStorage.latest.add("Missing");
    FakeStorage.notify("Missing", CountryItem.STATUS_DONE);
    idle();
    assertSame(mRoot, mScreens.getTop());
  }

  @Test
  public void progressIsThrottled()
  {
    final Screen downloader = open(true, "Missing", "Failed");
    downloader.onGetTemplate();
    final MapManager.StorageCallback callback = FakeStorage.callbacks.get(0);
    final MapManager.Progress progress = new MapManager.Progress(1, 1, 0, 0);
    clearInvocations(mAppManager);

    FakeStorage.progress = new long[] {MB, 100 * MB};
    callback.onProgress("Missing", progress);
    callback.onProgress("Failed", progress);
    verify(mAppManager, never()).invalidate();
    idleFor(PROGRESS_DELAY);
    verify(mAppManager, times(1)).invalidate();
    downloader.onGetTemplate();

    FakeStorage.progress = new long[] {MB + 1, 100 * MB};
    callback.onProgress("Missing", progress);
    idleFor(PROGRESS_DELAY);
    // The percent is the same.
    verify(mAppManager, times(1)).invalidate();

    FakeStorage.progress = new long[] {2 * MB, 100 * MB};
    callback.onProgress("Other", progress);
    callback.onProgress("Missing", new MapManager.Progress(0, 0, 0, 0));
    idleFor(PROGRESS_DELAY);
    verify(mAppManager, times(1)).invalidate();

    callback.onProgress("Missing", progress);
    idleFor(PROGRESS_DELAY);
    verify(mAppManager, times(2)).invalidate();
    assertSame(downloader, mScreens.getTop());
  }

  @Test
  public void errorIsShownAfterTheStorageCallback()
  {
    final Screen downloader = open(true, "Missing", "Failed");
    FakeStorage.setStatus("Missing", CountryItem.STATUS_FAILED, false);
    FakeStorage.notify("Missing", CountryItem.STATUS_FAILED, CountryItem.ERROR_NO_INTERNET);
    FakeStorage.notify("Failed", CountryItem.STATUS_FAILED, CountryItem.ERROR_NO_INTERNET);
    assertSame("The screens can't change while the storage notifies", downloader, mScreens.getTop());

    idle();
    final Screen error = mScreens.getTop();
    assertTrue(error instanceof ErrorScreen);
    assertEquals("Only one error is shown", 3, mScreens.getStackSize());
    assertTrue("The other maps keep downloading", FakeStorage.cancelled.isEmpty());

    FakeStorage.retried.clear();
    click(errorActions(error).get(0));
    assertSame(downloader, mScreens.getTop());
    assertEquals(List.of("Missing", "Failed"), FakeStorage.retried);
  }

  @Test
  public void cancelOnTheErrorCancelsAllDownloads()
  {
    final Screen downloader = open(true, "Missing", "Failed");
    FakeStorage.notify("Failed", CountryItem.STATUS_FAILED, CountryItem.ERROR_NO_INTERNET);
    idle();
    final Screen error = mScreens.getTop();
    click(errorActions(error).get(1));
    assertEquals(List.of("Missing", "Failed"), FakeStorage.cancelled);
    assertFalse(mScreens.getScreenStack().contains(downloader));
    assertSame(mRoot, mScreens.getTop());
  }

  @Test
  public void errorIsNotShownAfterLeaving()
  {
    final Screen downloader = open(true, "Missing");
    FakeStorage.notify("Missing", CountryItem.STATUS_FAILED, CountryItem.ERROR_NO_INTERNET);
    downloader.finish();
    idle();
    assertSame(mRoot, mScreens.getTop());
  }

  @Test
  public void navigationStopsTheDownloader()
  {
    final Screen downloader = open(true, "Missing");
    FakeStorage.notify("Missing", CountryItem.STATUS_FAILED, CountryItem.ERROR_NO_INTERNET);
    idle();
    final Screen error = mScreens.getTop();
    FakeStorage.downloaded.clear();
    FakeStorage.retried.clear();

    mCanDownload = false;
    click(errorActions(error).get(0));
    idle();
    assertTrue(FakeStorage.downloaded.isEmpty());
    assertTrue(FakeStorage.retried.isEmpty());
    assertFalse(mScreens.getScreenStack().contains(downloader));
  }

  @NonNull
  private static String getTitle(@NonNull PaneTemplate template)
  {
    final Header header = template.getHeader();
    assertNotNull(header);
    return text(header.getTitle());
  }

  @NonNull
  private static List<String> texts(@NonNull Row row)
  {
    final List<String> texts = new ArrayList<>();
    for (final CarText text : row.getTexts())
      texts.add(text(text));
    return texts;
  }

  @NonNull
  private static String text(CarText text)
  {
    return String.valueOf(text);
  }

  @NonNull
  private String size(long bytes)
  {
    return StringUtils.getFileSizeString(mContext, bytes);
  }

  @NonNull
  private static List<Action> errorActions(@NonNull Screen error)
  {
    return ((MessageTemplate) error.onGetTemplate()).getActions();
  }

  private static void click(@NonNull Action action)
  {
    action.getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
  }

  private static void idle()
  {
    shadowOf(Looper.getMainLooper()).idle();
  }

  private static void idleFor(@NonNull Duration duration)
  {
    shadowOf(Looper.getMainLooper()).idleFor(duration);
  }

  @NonNull
  private Screen newDownloader(boolean withTerrain, @NonNull String... ids)
  {
    final List<CountryItem> maps = new ArrayList<>();
    for (final String id : ids)
      maps.add(CountryItem.fill(id));
    return new DownloaderScreen(mContext, mock(OrganicMaps.class), maps, false, withTerrain, () -> mCanDownload);
  }

  @NonNull
  private Screen open(boolean withTerrain, @NonNull String... ids)
  {
    final Screen downloader = newDownloader(withTerrain, ids);
    mScreens.push(downloader);
    return downloader;
  }

  @Implements(OrganicMaps.class)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }
}
