package app.organicmaps.sdk.routing;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import app.organicmaps.sdk.routing.RoutingController.PoiPickMode;
import org.junit.Test;

public class RoutingControllerPoiPickTest
{
  private static RouteMarkData point(RouteMarkType type)
  {
    return new RouteMarkData(1, "Point", "", type, 0, true, false, false, 1, 1);
  }

  @Test
  public void cancelPoiPickDropsEveryPendingPick()
  {
    final RoutingController controller = new RoutingController();

    for (RouteMarkType type : new RouteMarkType[] {RouteMarkType.Start, RouteMarkType.Finish})
    {
      controller.waitForPoiPick(type);
      controller.cancelPoiPick();
      assertFalse(controller.isWaitingPoiPick());
    }

    controller.waitForPoiPickToAppend();
    controller.cancelPoiPick();
    assertFalse(controller.isWaitingPoiPick());
    assertEquals(PoiPickMode.SET, controller.getPoiPickMode());

    controller.waitForPoiReplacement(point(RouteMarkType.Intermediate));
    controller.cancelPoiPick();
    assertFalse(controller.isWaitingPoiPick());
  }

  @Test
  public void onlyStopPicksCountAsStopPicks()
  {
    final RoutingController controller = new RoutingController();
    assertFalse(controller.isWaitingStopPick());

    controller.waitForPoiPick(RouteMarkType.Finish);
    assertFalse(controller.isWaitingStopPick());
    controller.waitForPoiPick(RouteMarkType.Start);
    assertFalse(controller.isWaitingStopPick());

    controller.waitForPoiPickToAppend();
    assertTrue(controller.isWaitingStopPick());
    // Replacing an endpoint from the plan sheet is a stop pick too: it commits through ROUTE_REPLACE.
    controller.waitForPoiReplacement(point(RouteMarkType.Finish));
    assertTrue(controller.isWaitingStopPick());
    controller.waitForPoiReplacement(point(RouteMarkType.Start));
    assertTrue(controller.isWaitingStopPick());
    controller.waitForPoiReplacement(point(RouteMarkType.Intermediate));
    assertTrue(controller.isWaitingStopPick());
  }

  @Test
  public void eachWaitMethodArmsItsMode()
  {
    final RoutingController controller = new RoutingController();

    controller.waitForPoiPickToAppend();
    assertEquals(PoiPickMode.APPEND, controller.getPoiPickMode());
    assertFalse(controller.isPoiPickReplaceStop());

    controller.waitForPoiReplacement(point(RouteMarkType.Intermediate));
    assertEquals(PoiPickMode.REPLACE, controller.getPoiPickMode());
    assertTrue(controller.isPoiPickReplaceStop());

    controller.waitForPoiPick(RouteMarkType.Start);
    assertEquals(PoiPickMode.SET, controller.getPoiPickMode());
    assertEquals(RouteMarkType.Start, controller.getWaitingPoiPickType());
  }
}
