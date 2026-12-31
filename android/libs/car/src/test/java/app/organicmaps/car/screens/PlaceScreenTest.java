package app.organicmaps.car.screens;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.clearInvocations;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import androidx.car.app.AppManager;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Template;
import androidx.car.app.testing.TestCarContext;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.screens.settings.DrivingOptionsScreen;
import app.organicmaps.car.util.UiHelpers;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.log.Logger;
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
@Config(shadows = PlaceScreenTest.Sdk.class)
public class PlaceScreenTest
{
  private final RoutingController mRouting = mock(RoutingController.class);
  private final MapObject mDestination = mock(MapObject.class);
  private final List<MockedStatic<?>> mStatics = new ArrayList<>();
  private TestCarContext mContext;
  private ScreenManager mScreens;
  private PlaceScreen mPlace;

  @Before
  public void showPlace()
  {
    final MockedStatic<RoutingController> controller = mockStatic(RoutingController.class);
    controller.when(RoutingController::get).thenReturn(mRouting);
    mStatics.add(controller);
    mStatics.add(mockStatic(Logger.class));

    mContext = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    mContext.overrideCarService(AppManager.class, mock(AppManager.class));
    mContext.getLifecycleOwner().mRegistry.setCurrentState(Lifecycle.State.RESUMED);
    mScreens = mContext.getCarService(ScreenManager.class);
    mScreens.push(screen());
    when(mRouting.getEndPoint()).thenReturn(mDestination);
    mPlace = new PlaceScreen.Builder(mContext, mock(OrganicMaps.class), mock(Renderer.class)).build();
    mScreens.push(mPlace);
  }

  @After
  public void closeMocks()
  {
    for (final MockedStatic<?> mocked : mStatics)
      mocked.close();
  }

  @Test
  public void planWithoutADestinationIsClosed()
  {
    when(mRouting.getEndPoint()).thenReturn(null);
    final Screen top = mScreens.getTop();
    final PlaceScreen place = new PlaceScreen.Builder(mContext, mock(OrganicMaps.class), mock(Renderer.class)).build();
    mScreens.push(place);
    assertSame(top, mScreens.getTop());
    verify(mRouting).detach(place);
    verify(mRouting, never()).cancel();
  }

  @Test
  public void changedDrivingOptionsRebuildTheRoute()
  {
    final Screen options = openDrivingOptions();
    options.finish();
    verify(mRouting).rebuildLastRoute();
  }

  @Test
  public void drivingOptionsLeftAboveAClosedPlanDoNotRebuildTheRoute()
  {
    final Screen options = openDrivingOptions();
    // The session closes the plan below the options, e.g. when the phone navigates on foot.
    mPlace.finish();
    options.finish();
    verify(mRouting, never()).rebuildLastRoute();
  }

  @Test
  public void downloadedMapsRebuildTheRoute()
  {
    final Screen download = openMapsDownload();
    download.finish();
    verify(mRouting).checkAndBuildRoute();
  }

  @Test
  public void mapsDownloadLeftAboveAClosedPlanDoesNotRebuildTheRoute()
  {
    final Screen download = openMapsDownload();
    mPlace.finish();
    download.finish();
    verify(mRouting, never()).checkAndBuildRoute();
  }

  @Test
  public void drivingOptionsRemovedTogetherWithThePlanDoNotRebuildTheRoute()
  {
    openDrivingOptions();
    // The session shows the phone's navigation: the options report their result while the plan is stopped.
    mScreens.popToRoot();
    verify(mRouting, never()).rebuildLastRoute();
  }

  @Test
  public void mapsDownloadRemovedTogetherWithThePlanDoesNotRebuildTheRoute()
  {
    openMapsDownload();
    mScreens.popToRoot();
    verify(mRouting, never()).checkAndBuildRoute();
  }

  @Test
  public void cancelledBuildRefreshesThePlan()
  {
    final AppManager app = mContext.getCarService(AppManager.class);
    clearInvocations(app);
    when(mRouting.getBuildState()).thenReturn(RoutingController.BuildState.BUILDING);
    mPlace.updateMenu();
    verify(app, never()).invalidate();
    when(mRouting.getBuildState()).thenReturn(RoutingController.BuildState.NONE);
    mPlace.updateMenu();
    verify(app).invalidate();
  }

  @Test
  public void onlyABuildInProgressShowsLoading()
  {
    when(mDestination.getTitle()).thenReturn("Place");
    when(mDestination.getPreviewSubtitle()).thenReturn("");
    when(mDestination.getAddress()).thenReturn("Address");
    when(mDestination.getMetadata(any())).thenReturn("");
    mStatics.add(mockStatic(UiHelpers.class));

    assertFalse("A cancelled build has nothing to wait for", mPlace.createPane().isLoading());
    when(mRouting.isBuilding()).thenReturn(true);
    assertTrue(mPlace.createPane().isLoading());
  }

  private Screen openDrivingOptions()
  {
    final Screen options = screen();
    options.setResult(DrivingOptionsScreen.DRIVING_OPTIONS_RESULT_CHANGED);
    mScreens.pushForResult(options, mPlace::onDrivingOptionsResult);
    return options;
  }

  private Screen openMapsDownload()
  {
    final Screen download = screen();
    download.setResult(true);
    mScreens.pushForResult(download, mPlace::onDownloadMapsResult);
    return download;
  }

  private Screen screen()
  {
    return new Screen(mContext) {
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
