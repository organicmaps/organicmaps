package app.organicmaps.car.screens.settings;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import androidx.annotation.NonNull;
import androidx.car.app.AppManager;
import androidx.car.app.OnDoneCallback;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.Item;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Row;
import androidx.car.app.model.Template;
import androidx.car.app.navigation.model.MapController;
import androidx.car.app.navigation.model.MapWithContentTemplate;
import androidx.car.app.testing.TestCarContext;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.R;
import app.organicmaps.car.screens.maps.FakeStorage;
import app.organicmaps.car.screens.maps.view.MapsViewerScreen;
import app.organicmaps.car.util.UiHelpers;
import app.organicmaps.sdk.MapsReadiness;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.util.log.Logger;
import java.util.ArrayList;
import java.util.List;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(shadows = {SettingsScreenTest.Sdk.class, FakeStorage.class})
public class SettingsScreenTest
{
  private final OrganicMaps mOrganicMaps = mock(OrganicMaps.class);
  private final MapsReadiness mReadiness = mock(MapsReadiness.class);
  private final List<MockedStatic<?>> mStatics = new ArrayList<>();
  private TestCarContext mContext;
  private ScreenManager mScreens;
  private SettingsScreen mSettings;

  @Before
  public void setUp()
  {
    FakeStorage.reset();
    mStatics.add(mockStatic(Logger.class));
    final MockedStatic<UiHelpers> helpers = mockStatic(UiHelpers.class);
    helpers.when(() -> UiHelpers.createMapController(any(), any(), any()))
        .thenReturn(new MapController.Builder().build());
    mStatics.add(helpers);
    when(mOrganicMaps.getMapsReadiness()).thenReturn(mReadiness);

    mContext = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    mContext.overrideCarService(AppManager.class, mock(AppManager.class));
    final ConstraintManager constraints = mock(ConstraintManager.class);
    when(constraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(6);
    mContext.overrideCarService(ConstraintManager.class, constraints);
    mContext.getLifecycleOwner().mRegistry.setCurrentState(Lifecycle.State.RESUMED);
    mScreens = mContext.getCarService(ScreenManager.class);
    mScreens.push(screen());
    mSettings = new SettingsScreen(mContext, mOrganicMaps, mock(Renderer.class));
    mScreens.push(mSettings);
  }

  @After
  public void tearDown()
  {
    for (final MockedStatic<?> mocked : mStatics)
      mocked.close();
  }

  @Test
  public void settingsFitTheDefaultListLimit()
  {
    final List<String> titles = new ArrayList<>();
    for (final Item item : list().getSingleList().getItems())
      titles.add(String.valueOf(((Row) item).getTitle()));
    assertTrue(titles.toString(), titles.size() <= 6);
    assertEquals(mContext.getString(R.string.help), titles.get(titles.size() - 1));

    final Row mapRow = row(mContext.getString(R.string.map));
    click(mapRow);
    final Screen mapSettings = mScreens.getTop();
    assertTrue(mapSettings instanceof MapSettingsScreen);
    click(mapRow);
    assertSame("A stale Map tap does not push a second settings screen", mapSettings, mScreens.getTop());
  }

  @Test
  public void mapsViewerWaitsForTheMaps()
  {
    final Runnable open = clickDownloadMaps();
    assertSame(mSettings, mScreens.getTop());
    open.run();
    assertTrue(mScreens.getTop() instanceof MapsViewerScreen);
  }

  @Test
  public void mapsViewerIsNotOpenedAboveOtherScreens()
  {
    final Runnable open = clickDownloadMaps();
    final Screen other = screen();
    mScreens.push(other);
    verify(mReadiness).cancel(open);
    open.run();
    assertSame(other, mScreens.getTop());
  }

  @Test
  public void staleClickIsIgnored()
  {
    final Row row = row(mContext.getString(R.string.download_maps));
    mScreens.push(screen());
    click(row);
    verify(mReadiness, never()).runWhenReady(any());
  }

  @NonNull
  private Runnable clickDownloadMaps()
  {
    click(mContext.getString(R.string.download_maps));
    final ArgumentCaptor<Runnable> task = ArgumentCaptor.forClass(Runnable.class);
    verify(mReadiness).runWhenReady(task.capture());
    return task.getValue();
  }

  @NonNull
  private ListTemplate list()
  {
    return (ListTemplate) ((MapWithContentTemplate) mSettings.onGetTemplate()).getContentTemplate();
  }

  @NonNull
  private Row row(@NonNull String title)
  {
    for (final Item item : list().getSingleList().getItems())
    {
      if (title.equals(String.valueOf(((Row) item).getTitle())))
        return (Row) item;
    }
    throw new AssertionError("No row " + title);
  }

  private void click(@NonNull String title)
  {
    click(row(title));
  }

  private static void click(@NonNull Row row)
  {
    row.getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
  }

  @NonNull
  private Screen screen()
  {
    return new Screen(mContext) {
      @NonNull
      @Override
      public Template onGetTemplate()
      {
        return new MessageTemplate.Builder("Screen").build();
      }
    };
  }

  @Implements(OrganicMaps.class)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }
}
