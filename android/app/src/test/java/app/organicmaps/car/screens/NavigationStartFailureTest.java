package app.organicmaps.car.screens;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.os.Looper;
import androidx.car.app.CarContext;
import androidx.car.app.CarToast;
import androidx.car.app.OnDoneCallback;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.SessionInfo;
import androidx.car.app.model.Action;
import androidx.car.app.model.Pane;
import androidx.car.app.model.Row;
import androidx.car.app.navigation.NavigationManager;
import androidx.lifecycle.Lifecycle;
import androidx.lifecycle.LifecycleOwner;
import androidx.lifecycle.LifecycleRegistry;
import app.organicmaps.car.CarAppSessionBase;
import app.organicmaps.car.util.ThemeUtils;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.MapsReadiness;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.display.DisplayManager;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.location.LocationState;
import app.organicmaps.sdk.location.LocationUtils;
import app.organicmaps.sdk.routing.ResultCodes;
import app.organicmaps.sdk.routing.RouteMarkData;
import app.organicmaps.sdk.routing.RouteMarkType;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.routing.RoutingListener;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.sdk.util.log.Logger;
import java.lang.reflect.Method;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(
    sdk = 34, manifest = Config.NONE, application = Application.class,
    shadows = {NavigationStartFailureTest.ShadowOrganicMaps.class, NavigationStartFailureTest.ShadowFramework.class,
               NavigationStartFailureTest.ShadowStringUtils.class, NavigationStartFailureTest.ShadowLocationState.class,
               NavigationStartFailureTest.ShadowMapManager.class})
public class NavigationStartFailureTest
{
  @Implements(value = OrganicMaps.class, isInAndroidSdk = false)
  public static class ShadowOrganicMaps
  {
    @Implementation
    protected static void __staticInitializer__()
    {
      // Native routing boundaries are mocked instead of loading JNI.
    }
  }

  @Implements(value = Framework.class, isInAndroidSdk = false)
  public static class ShadowFramework
  {
    @Implementation
    protected static boolean nativeIsFollowingTrack()
    {
      return false;
    }

    private static RouteMarkData[] sPoints;
    private static RoutingListener sResult;
    private static int sBuilds;
    private static int sRestorations;

    @Implementation
    protected static boolean nativeIsRoutingFollowing()
    {
      return true;
    }

    @Implementation
    protected static boolean nativeIsRouteStartMyPosition()
    {
      return sPoints[0].mIsMyPosition;
    }

    @Implementation
    protected static RouteMarkData[] nativeGetRoutePoints()
    {
      return sPoints;
    }

    @Implementation
    protected static void nativeSetRoutingListener(RoutingListener result)
    {
      sResult = result;
    }

    @Implementation
    protected static void nativeBuildRoute()
    {
      ++sBuilds;
    }

    @Implementation
    protected static boolean nativeLoadRoutePoints()
    {
      ++sRestorations;
      return false;
    }
  }

  @Implements(value = StringUtils.class, isInAndroidSdk = false)
  public static class ShadowStringUtils
  {
  }

  @Implements(value = LocationState.class, isInAndroidSdk = false)
  public static class ShadowLocationState
  {
  }

  @Implements(value = MapManager.class, isInAndroidSdk = false)
  public static class ShadowMapManager
  {
  }

  private MockedStatic<Logger> mLog;
  private MockedStatic<Router> mRouter;
  private MockedStatic<RoutingController> mControllers;
  private MockedStatic<CarToast> mToasts;
  private RoutingController mController;
  private CarContext mCar;
  private ScreenManager mScreens;
  private ScreenManager mRestoredScreens;
  private OrganicMaps mMaps;
  private Renderer mRenderer;
  private CarToast mToast;

  @Before
  public void startNavigation()
  {
    mLog = mockStatic(Logger.class);
    mRouter = mockStatic(Router.class);
    mRouter.when(Router::getLastUsed).thenReturn(Router.Vehicle);
    mController = new RoutingController();
    mControllers = mockStatic(RoutingController.class);
    mControllers.when(RoutingController::get).thenReturn(mController);
    mMaps = mock(OrganicMaps.class);
    when(mMaps.getLocationHelper()).thenReturn(mock(LocationHelper.class));
    mRenderer = mock(Renderer.class);
    mCar = mock(CarContext.class);
    mScreens = mock(ScreenManager.class);
    when(mCar.getCarService(ScreenManager.class)).thenReturn(mScreens);
    when(mCar.getCarService(NavigationManager.class)).thenReturn(mock(NavigationManager.class));
    mToast = mock(CarToast.class);
    mToasts = mockStatic(CarToast.class);
    mToasts
        .when(() -> CarToast.makeText(mCar, app.organicmaps.car.R.string.navigation_start_error, CarToast.LENGTH_LONG))
        .thenReturn(mToast);

    ShadowFramework.sPoints = new RouteMarkData[] {
        new RouteMarkData(-1, "Start", "", RouteMarkType.Start, 0, true, true, false, 1, 1),
        new RouteMarkData(-1, "Finish", "", RouteMarkType.Finish, 0, true, false, false, 2, 2),
    };
    ShadowFramework.sBuilds = 0;
    ShadowFramework.sRestorations = 0;
    mController.initialize(mMaps.getLocationHelper());
    mController.prepare(mController.getStartPoint(), mController.getEndPoint(), Router.Vehicle);
    ShadowFramework.sResult.onRoutingEvent(ResultCodes.NO_ERROR, null);
    mController.start();
    assertTrue(mController.isNavigating());
  }

  @After
  public void tearDown()
  {
    mToasts.close();
    mControllers.close();
    mRouter.close();
    mLog.close();
  }

  @Test
  public void cachedCarStartCannotStartASecondEligibleRoute() throws ReflectiveOperationException
  {
    final RoutingController controller = mock(RoutingController.class);
    mControllers.when(RoutingController::get).thenReturn(controller);
    when(controller.canStartNavigation()).thenReturn(true);
    when(controller.getRouteRevision()).thenReturn(11L);
    when(mCar.getResources()).thenReturn(RuntimeEnvironment.getApplication().getResources());
    when(mCar.getPackageName()).thenReturn("app.organicmaps");
    when(mCar.getString(app.organicmaps.car.R.string.p2p_start)).thenReturn("Start");
    final Action oldStart = startAction("Destination A");
    when(controller.getRouteRevision()).thenReturn(12L);
    try (MockedStatic<app.organicmaps.sdk.util.Config> config = mockStatic(app.organicmaps.sdk.util.Config.class))
    {
      oldStart.getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      verify(controller, never()).start();
      config.verify(app.organicmaps.sdk.util.Config::acceptRoutingDisclaimer, never());

      startAction("Destination B").getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      verify(controller).start();
      config.verify(app.organicmaps.sdk.util.Config::acceptRoutingDisclaimer);
    }
  }

  private Action startAction(String destination) throws ReflectiveOperationException
  {
    final PlaceScreen screen = new PlaceScreen.Builder(mCar, mMaps, mRenderer)
                                   .setMapObject(MapObject.createMapObject(MapObject.POI, destination, "", 1, 2))
                                   .build();
    final Method create = PlaceScreen.class.getDeclaredMethod("createPaneActions", Pane.Builder.class);
    create.setAccessible(true);
    final Pane.Builder pane = new Pane.Builder().addRow(new Row.Builder().setTitle(destination).build());
    create.invoke(screen, pane);
    return pane.build().getActions().get(0);
  }

  @Test
  public void attachedNavigationScreenOpensTheSameDestinationForRetry()
  {
    final NavigationScreen navigation = new NavigationScreen.Builder(mCar, mMaps, mRenderer).build();
    mController.attach(navigation);
    mController.onNavigationStartFailed();

    verify(mToast).show();
    verify(mScreens).popToRoot();
    final ArgumentCaptor<Screen> pushed = ArgumentCaptor.forClass(Screen.class);
    verify(mScreens).push(pushed.capture());
    assertTrue(pushed.getValue() instanceof PlaceScreen);
    assertFalse(((PlaceScreen) pushed.getValue()).isAutoStart());
    final int builds = ShadowFramework.sBuilds;
    ((PlaceScreen) pushed.getValue()).onCreate(mock(LifecycleOwner.class));
    assertEquals(builds, ShadowFramework.sBuilds);
    assertEquals(0, ShadowFramework.sRestorations);
  }

  @Test
  public void reconnectedCarReportsTheDeferredFailureOnce()
  {
    mController.onNavigationStartFailed();
    assertTrue(mController.isPlanning());
    verify(mToast, never()).show();

    startCarSession();
    assertTrue(mRestoredScreens.getTop() instanceof PlaceScreen);
    final PlaceScreen place = (PlaceScreen) mRestoredScreens.getTop();
    final LifecycleOwner owner = mock(LifecycleOwner.class);
    place.onCreate(owner);
    verify(mToast, never()).show();
    assertTrue(place.isAutoStart());
    place.onResume(owner);
    place.onResume(owner);
    verify(mToast).show();
    assertFalse(place.isAutoStart());
  }

  @Test
  public void closedSelectionKeepsThePlannedRouteScreenUntilCancellation()
  {
    mController.onNavigationStartFailed();
    final CarAppSessionBase session = startCarSession();
    final Screen place = mRestoredScreens.getTop();
    assertTrue(place instanceof PlaceScreen);
    ((LifecycleRegistry) place.getLifecycle()).setCurrentState(Lifecycle.State.CREATED);

    session.onPlacePageDeactivated();
    assertSame(place, mRestoredScreens.getTop());

    mController.cancel();
    session.onPlacePageDeactivated();
    assertTrue(mRestoredScreens.getTop() instanceof MapScreen);
  }

  private CarAppSessionBase startCarSession()
  {
    final DisplayManager display = mock(DisplayManager.class);
    when(display.isCarDisplayUsed()).thenReturn(true);
    final MapsReadiness readiness = mock(MapsReadiness.class);
    when(mMaps.getMapsReadiness()).thenReturn(readiness);
    doAnswer(invocation -> {
      invocation.<Runnable>getArgument(0).run();
      return null;
    })
        .when(readiness)
        .runWhenReady(any());
    final CarAppSessionBase session = new CarAppSessionBase(mMaps, display, mock(SessionInfo.class), false) {
      {
        mSurfaceRenderer = mRenderer;
      }

      @Override
      public void onCreate(LifecycleOwner owner)
      {}

      @Override
      protected Screen prepareScreens()
      {
        return new MapScreen(getCarContext(), mMaps, mRenderer);
      }
    };
    mRestoredScreens = session.getCarContext().getCarService(ScreenManager.class);
    mRestoredScreens.push(new MapScreen(mCar, mMaps, mRenderer));
    session.setCarContextInternal(mCar);
    try (MockedStatic<LocationUtils> permissions = mockStatic(LocationUtils.class);
         MockedStatic<ThemeUtils> theme = mockStatic(ThemeUtils.class))
    {
      ((LifecycleRegistry) session.getLifecycle()).setCurrentState(Lifecycle.State.STARTED);
    }
    return session;
  }
}
