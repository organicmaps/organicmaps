package app.organicmaps.car.screens.maps.download;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.robolectric.Shadows.shadowOf;

import android.os.Looper;
import androidx.annotation.NonNull;
import androidx.car.app.AppManager;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Template;
import androidx.car.app.testing.TestCarContext;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.screens.maps.FakeStorage;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.util.log.Logger;
import java.util.ArrayList;
import java.util.List;
import java.util.Set;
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
  private final List<MockedStatic<?>> mStatics = new ArrayList<>();
  private TestCarContext mContext;
  private ScreenManager mScreens;
  private Screen mRoot;

  @Before
  public void setUp()
  {
    FakeStorage.reset();
    mStatics.add(mockStatic(Logger.class));
    FakeStorage.add("Outdated", FakeStorage.ROOT, CountryItem.STATUS_UPDATABLE, true);
    FakeStorage.add("Missing", FakeStorage.ROOT, CountryItem.STATUS_DOWNLOADABLE, false);
    FakeStorage.add("Failed", FakeStorage.ROOT, CountryItem.STATUS_FAILED, false);

    mContext = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    mContext.overrideCarService(AppManager.class, mock(AppManager.class));
    mContext.overrideCarService(ConstraintManager.class, mock(ConstraintManager.class));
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
  public void outdatedMapsAreUpdatedAndOthersDownloaded()
  {
    final Screen downloader = open("Outdated", "Missing", "Failed");
    assertEquals(List.of("Outdated"), FakeStorage.updated);
    assertEquals(Set.of("Missing", "Failed"), Set.copyOf(FakeStorage.downloaded));
    assertEquals(1, FakeStorage.callbacks.size());
    assertSame(downloader, mScreens.getTop());
  }

  @Test
  public void outdatedTerrainIsUpdatedInTheBackground()
  {
    // The map itself is latest, only its terrain needs an update.
    FakeStorage.latest.add("Outdated");
    final Screen downloader = open("Outdated");
    assertEquals(List.of("Outdated"), FakeStorage.updated);
    assertTrue(FakeStorage.downloaded.isEmpty());
    assertTrue(FakeStorage.callbacks.isEmpty());
    shadowOf(Looper.getMainLooper()).idle();
    assertFalse(mScreens.getScreenStack().contains(downloader));
    assertSame(mRoot, mScreens.getTop());
  }

  @Test
  public void finishesWhenAllMapsAreDownloaded()
  {
    final Screen downloader = open("Missing");
    FakeStorage.latest.add("Missing");
    FakeStorage.callbacks.get(0).onStatusChanged(
        List.of(new MapManager.StorageCallbackData("Missing", CountryItem.STATUS_DONE, 0, true)));
    shadowOf(Looper.getMainLooper()).idle();
    assertFalse(mScreens.getScreenStack().contains(downloader));
  }

  @Test
  public void leavingCancelsTheDownloads()
  {
    final Screen downloader = open("Missing");
    downloader.finish();
    assertEquals(List.of("Missing"), FakeStorage.cancelled);
    assertNull(FakeStorage.callbacks.get(0));
    assertTrue(mScreens.getScreenStack().contains(mRoot));
    assertEquals(1, mScreens.getStackSize());
  }

  @NonNull
  private Screen open(@NonNull String... ids)
  {
    final List<CountryItem> maps = new ArrayList<>();
    for (final String id : ids)
      maps.add(CountryItem.fill(id));
    final Screen downloader = new DownloaderScreen(mContext, mock(OrganicMaps.class), maps, false, true);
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
