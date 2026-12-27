package app.organicmaps.sdk.routing;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;

import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.util.log.Logger;
import java.lang.reflect.Field;
import org.junit.Test;
import org.mockito.MockedStatic;

public class RoutingControllerBuildStateTest
{
  private static final String[] MISSING_MAPS = {"Poland_Lodz Voivodeship"};

  @Test
  public void needMoreMapsAfterFoundRouteKeepsItBuilt() throws ReflectiveOperationException
  {
    assertEquals(RoutingController.BuildState.BUILT, onNeedMoreMaps(RoutingController.BuildState.BUILT));
  }

  @Test
  public void needMoreMapsWithoutRouteIsBuildError() throws ReflectiveOperationException
  {
    assertEquals(RoutingController.BuildState.ERROR, onNeedMoreMaps(RoutingController.BuildState.BUILDING));
  }

  @Test
  public void carAvoidancesDoNotCauseBicycleOptionsError() throws ReflectiveOperationException
  {
    verifyModeOptionsError(false);
  }

  @Test
  public void bicycleAvoidancesCauseBicycleOptionsError() throws ReflectiveOperationException
  {
    verifyModeOptionsError(true);
  }

  private static void verifyModeOptionsError(boolean bicycleOptions) throws ReflectiveOperationException
  {
    final RoutingController controller = new RoutingController() {
      @Override
      public boolean isFollowingTrack()
      {
        return false;
      }
    };
    final RoutingController.Container container = mock(RoutingController.Container.class);
    controller.attach(container);
    final Field router = RoutingController.class.getDeclaredField("mLastRouterType");
    router.setAccessible(true);
    router.set(controller, Router.Bicycle);
    try (MockedStatic<Logger> ignored = mockStatic(Logger.class);
         MockedStatic<RoutingOptions> options = mockStatic(RoutingOptions.class))
    {
      options.when(() -> RoutingOptions.hasAnyOptions(Router.Vehicle)).thenReturn(true);
      options.when(() -> RoutingOptions.hasAnyOptions(Router.Bicycle)).thenReturn(bicycleOptions);
      controller.getRoutingListenerForTesting().onRoutingEvent(ResultCodes.ROUTE_NOT_FOUND, new String[0]);
      options.verify(() -> RoutingOptions.hasAnyOptions(Router.Vehicle), never());
    }
    if (bicycleOptions)
      verify(container).onDrivingOptionsBuildError();
    else
      verify(container).onCommonBuildError(ResultCodes.ROUTE_NOT_FOUND, new String[0]);
  }

  @Test
  public void drivingFromMyPositionBuildsWithOrWithoutWarnings()
  {
    for (final int code : new int[] {ResultCodes.NO_ERROR, ResultCodes.HAS_WARNINGS})
      verifyBuiltRoute(code);
  }

  private static void verifyBuiltRoute(int code)
  {
    final RoutingController controller = new RoutingController() {
      @Override
      public boolean isFollowingTrack()
      {
        return false;
      }

      @Override
      public MapObject getStartPoint()
      {
        return MapObject.createMapObject(MapObject.MY_POSITION, "", "", 1, 1);
      }

      @Override
      public Router getLastRouterType()
      {
        return Router.Vehicle;
      }

      @Override
      RoutingInfo fetchRouteFollowingInfo()
      {
        return null;
      }
    };
    final RoutingController.Container container = mock(RoutingController.Container.class);
    controller.attach(container);
    try (MockedStatic<Logger> ignored = mockStatic(Logger.class))
    {
      controller.getRoutingListenerForTesting().onRoutingEvent(code, new String[0]);
    }

    assertEquals(RoutingController.BuildState.BUILT, controller.getBuildState());
    verify(container).onBuiltRoute();
    verify(container).updateBuildProgress(100, Router.Vehicle);
  }

  private static RoutingController.BuildState onNeedMoreMaps(RoutingController.BuildState state)
      throws ReflectiveOperationException
  {
    final RoutingController controller = new RoutingController() {
      @Override
      public boolean isFollowingTrack()
      {
        return false;
      }
    };
    final RoutingController.Container container = mock(RoutingController.Container.class);
    controller.attach(container);
    final Field buildState = RoutingController.class.getDeclaredField("mBuildState");
    buildState.setAccessible(true);
    buildState.set(controller, state);

    try (MockedStatic<Logger> ignored = mockStatic(Logger.class))
    {
      controller.getRoutingListenerForTesting().onRoutingEvent(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS);
    }

    verify(container).onCommonBuildError(ResultCodes.NEED_MORE_MAPS, MISSING_MAPS);
    return controller.getBuildState();
  }
}
