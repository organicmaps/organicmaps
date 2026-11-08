package app.organicmaps.sdk.routing;

import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.doCallRealMethod;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.mockito.Mockito.withSettings;

import android.app.Application;
import androidx.car.app.CarContext;
import androidx.car.app.navigation.NavigationManager;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.screens.NavigationScreen;
import app.organicmaps.car.screens.PlaceScreen;
import app.organicmaps.car.util.ThemeUtils;
import app.organicmaps.routing.NavigationService;
import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.sound.TtsPlayer;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.sdk.util.log.Logger;
import java.lang.reflect.Field;
import java.util.Arrays;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Answers;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 28, application = Application.class, shadows = RoutingControllerCarLifecycleTest.SpeedFormatting.class)
public class RoutingControllerCarLifecycleTest
{
  @Implements(value = StringUtils.class, isInAndroidSdk = false)
  public static class SpeedFormatting
  {
    @Implementation
    protected static int nativeFormatSpeed(double speed)
    {
      return (int) speed;
    }

    @Implementation
    protected static String nativeGetLocalizedSpeedUnits()
    {
      return "km/h";
    }
  }

  private static final String[] MISSING_MAPS = {"Poland_Lodz Voivodeship"};

  @Test
  public void planningScreenReplaysTheSavedHostsErrorOnlyAfterAttaching() throws ReflectiveOperationException
  {
    final MapObject destination = MapObject.createMapObject(MapObject.POI, "Finish", "", 1, 2);
    final RoutingController controller = new RoutingController() {
      @Override
      public boolean isFollowingTrack()
      {
        return false;
      }

      @Override
      public boolean isPlanning()
      {
        return true;
      }

      @Override
      public Router getLastRouterType()
      {
        return PlaceScreen.ROUTER;
      }

      @Override
      public MapObject getEndPoint()
      {
        return destination;
      }
    };
    final RoutingController.Container previous = mock(RoutingController.Container.class);
    final PlaceScreen screen = mock(PlaceScreen.class);
    setField(screen, PlaceScreen.class, "mRoutingController", controller);
    setField(screen, PlaceScreen.class, "mMapObject", destination);
    doCallRealMethod().when(screen).onCreate(any());
    doCallRealMethod().when(screen).onResume(any());
    final LifecycleOwner owner = mock(LifecycleOwner.class);

    try (MockedStatic<Logger> ignored = mockStatic(Logger.class))
    {
      controller.attach(previous);
      controller.onSaveState(previous);
      controller.getRoutingListenerForTesting().onRoutingEvent(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS);
      screen.onCreate(owner);
      verify(previous, never()).onCommonBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS);
      verify(screen, never()).onCommonBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS);

      screen.onResume(owner);
      screen.onResume(owner);
    }

    verify(screen, times(1)).onCommonBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS);
  }

  @Test
  public void queuedCarCallbacksLeaveThePhoneTrackAlone() throws ReflectiveOperationException
  {
    final RoutingController controller = mock(RoutingController.class);
    when(controller.isFollowingTrack()).thenReturn(true);
    final NavigationScreen navigation = mock(NavigationScreen.class);
    setField(navigation, NavigationScreen.class, "mRoutingController", controller);
    doCallRealMethod().when(navigation).onAutoDriveEnabled();
    navigation.onAutoDriveEnabled();

    final PlaceScreen place = mock(PlaceScreen.class);
    setField(place, PlaceScreen.class, "mRoutingController", controller);
    doCallRealMethod().when(place).onBackPressed();
    doCallRealMethod().when(place).showNavigation(true);
    place.onBackPressed();
    place.showNavigation(true);
    verify(place).finish();
    verify(controller, never()).cancel();
    verify(place, never()).getScreenManager();
  }

  @Test
  public void destroyedCarScreenLeavesPhoneResultsAndNavigationServiceAlone() throws ReflectiveOperationException
  {
    final RoutingController controller = new RoutingController() {
      @Override
      public Router getLastRouterType()
      {
        return Router.Vehicle;
      }

      @Override
      public boolean isNavigating()
      {
        return true;
      }
    };
    final CarContext context = mock(CarContext.class);
    final LocationHelper location = mock(LocationHelper.class);
    final Renderer renderer = mock(Renderer.class);
    // Bypass Android/native initialization; the teardown and routing controller are real.
    final NavigationScreen screen = mock(NavigationScreen.class, withSettings().defaultAnswer(invocation -> {
      return switch (invocation.getMethod().getName())
      {
        case "getCarContext" -> context;
        case "getLocationHelper" -> location;
        case "getSurfaceRenderer" -> renderer;
        default -> Answers.RETURNS_DEFAULTS.answer(invocation);
      };
    }));
    setField(screen, NavigationScreen.class, "mRoutingController", controller);
    final NavigationManager navigationManager = mock(NavigationManager.class);
    setField(screen, NavigationScreen.class, "mNavigationManager", navigationManager);
    doCallRealMethod().when(screen).onDestroy(any());
    final RoutingController.Container phone = mock(RoutingController.Container.class);
    controller.attach(screen);
    controller.attach(phone);

    try (MockedStatic<Logger> ignored = mockStatic(Logger.class);
         MockedStatic<ThemeUtils> theme = mockStatic(ThemeUtils.class);
         MockedStatic<TtsPlayer> tts = mockStatic(TtsPlayer.class);
         MockedStatic<NavigationService> service = mockStatic(NavigationService.class))
    {
      screen.onDestroy(mock(LifecycleOwner.class));
      controller.getRoutingListenerForTesting().onRoutingEvent(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS);

      verify(phone).onCommonBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS);
      service.verifyNoInteractions();
    }

    verify(navigationManager).navigationEnded();
    verify(navigationManager).clearNavigationManagerCallback();
    verify(renderer).setSpeedLimit(null);
    verify(renderer).setAlertForced(false);
  }

  @Test
  public void resumedNavigationScreenReportsAFailureThatArrivedWithoutAHost() throws ReflectiveOperationException
  {
    final RoutingController controller = new RoutingController() {
      @Override
      public boolean isFollowingTrack()
      {
        return false;
      }

      @Override
      void build()
      {}
    };
    final Object navigation =
        Arrays.stream(Class.forName(RoutingController.class.getName() + "$State").getEnumConstants())
            .filter(state -> state.toString().equals("NAVIGATION"))
            .findFirst()
            .orElseThrow();
    setField(controller, RoutingController.class, "mState", navigation);
    final NavigationScreen screen = mock(NavigationScreen.class);
    setField(screen, NavigationScreen.class, "mRoutingController", controller);
    doCallRealMethod().when(screen).onResume(any());

    try (MockedStatic<Logger> ignored = mockStatic(Logger.class))
    {
      controller.onNavigationStartFailed();
      screen.onResume(mock(LifecycleOwner.class));
      screen.onResume(mock(LifecycleOwner.class));
    }
    verify(screen).onNavigationStartFailed();
  }

  private static void setField(Object target, Class<?> type, String name, Object value)
      throws ReflectiveOperationException
  {
    final Field field = type.getDeclaredField(name);
    field.setAccessible(true);
    field.set(target, value);
  }
}
