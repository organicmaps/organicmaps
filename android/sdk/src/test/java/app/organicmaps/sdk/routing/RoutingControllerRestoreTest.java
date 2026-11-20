package app.organicmaps.sdk.routing;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.junit.Assert.fail;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.verify;

import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.util.log.Logger;
import org.junit.Test;
import org.mockito.MockedStatic;

public class RoutingControllerRestoreTest
{
  private static class Controller extends RoutingController
  {
    int builds;

    Controller()
    {
      markInitializedForTesting();
    }

    @Override
    public boolean isFollowingTrack()
    {
      return false;
    }

    @Override
    public MapObject getStartPoint()
    {
      return MapObject.createMapObject(MapObject.POI, "Start", "", 1, 1);
    }

    @Override
    public MapObject getEndPoint()
    {
      return MapObject.createMapObject(MapObject.POI, "Finish", "", 2, 2);
    }

    @Override
    public void prepare(MapObject start, MapObject finish)
    {
      fail("Rebuilding must preserve the native itinerary");
    }

    @Override
    void build()
    {
      ++builds;
    }
  }

  @Test
  public void rebuildingWithoutAViewStartsOnceAndReattachmentOnlyDisplaysThePlan()
  {
    final Controller controller = new Controller();
    final RoutingController.Container container = mock(RoutingController.Container.class);
    try (MockedStatic<Logger> ignored = mockStatic(Logger.class);
         MockedStatic<Router> routers = mockStatic(Router.class))
    {
      routers.when(() -> Router.getBest(1, 1, 2, 2)).thenReturn(Router.Vehicle);
      controller.setRouterType(Router.Bicycle);
      controller.builds = 0;
      routers.clearInvocations();
      controller.rebuildLastRoute();
      assertTrue(controller.isPlanning());
      assertEquals(1, controller.builds);
      assertEquals(Router.Bicycle, controller.getLastRouterType());
      routers.verifyNoInteractions();
      controller.attach(container);
      controller.restore();
    }
    verify(container).showRoutePlan(true);
    assertEquals(1, controller.builds);
  }

  @Test
  public void detachedBuildErrorIsDeliveredWhenTheViewReturns()
  {
    final Controller controller = new Controller();
    final RoutingController.Container container = mock(RoutingController.Container.class);
    try (MockedStatic<Logger> ignored = mockStatic(Logger.class);
         MockedStatic<RoutingOptions> options = mockStatic(RoutingOptions.class))
    {
      controller.rebuildLastRoute();
      controller.getRoutingListenerForTesting().onRoutingEvent(ResultCodes.ROUTE_NOT_FOUND, new String[0], null);
      controller.attach(container);
      controller.restore();
    }
    assertTrue(controller.isPlanning());
    assertTrue(controller.isErrorEncountered());
    assertEquals(1, controller.builds);
    verify(container).onRouteBuildError(ResultCodes.ROUTE_NOT_FOUND, new String[0], null);
  }

  @Test
  public void routeCancelledWithoutAViewCannotStartBeforeTheViewIsRestored()
  {
    final boolean[] markerRemoved = {false};
    final boolean[] pointsSaved = {false};
    final Controller controller = new Controller() {
      @Override
      public MapObject getStartPoint()
      {
        return MapObject.createMapObject(MapObject.MY_POSITION, "", "", 1, 1);
      }

      @Override
      RoutingInfo fetchRouteFollowingInfo()
      {
        return mock(RoutingInfo.class);
      }

      @Override
      void removeElevationActivePoint()
      {
        markerRemoved[0] = true;
      }

      @Override
      void saveRoutePoints()
      {
        pointsSaved[0] = true;
      }
    };
    final RoutingController.Container container = mock(RoutingController.Container.class);
    try (MockedStatic<Logger> ignored = mockStatic(Logger.class))
    {
      controller.rebuildLastRoute();
      controller.attach(container);
      controller.getRoutingListenerForTesting().onRoutingEvent(ResultCodes.NO_ERROR, new String[0], null);
      assertTrue(controller.isBuilt());

      controller.detach(container);
      controller.getRoutingListenerForTesting().onRoutingEvent(ResultCodes.CANCELLED, new String[0], null);
      controller.attach(container);
      controller.start();
      assertFalse(controller.isNavigating());
      assertEquals(RoutingController.BuildState.NONE, controller.getBuildState());
      assertNull(controller.getCachedRoutingInfo());
      assertTrue(markerRemoved[0]);

      // The points are still valid for a restart.
      controller.saveRoute();
      assertTrue(pointsSaved[0]);
    }
    assertTrue(controller.isPlanning());
  }
}
