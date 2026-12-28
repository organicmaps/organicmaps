package app.organicmaps.routing;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;

import app.organicmaps.sdk.routing.CarDirection;
import app.organicmaps.sdk.routing.PedestrianDirection;
import app.organicmaps.wear.protocol.WearDistance;
import app.organicmaps.wear.protocol.WearDistanceUnit;
import app.organicmaps.wear.protocol.WearTurn;
import org.junit.Test;

public class NavigationServiceWearTurnTest
{
  private static final WearDistance DISTANCE = new WearDistance("100", WearDistanceUnit.METERS);

  @Test
  public void pedestrianFarFromTurnGoesStraight()
  {
    assertEquals(WearTurn.STRAIGHT,
                 NavigationService.toWearTurn(CarDirection.NoTurn, PedestrianDirection.NoTurn, true, DISTANCE));
  }

  @Test
  public void noDistanceToTurnHasNoArrow()
  {
    assertNull(NavigationService.toWearTurn(CarDirection.NoTurn, PedestrianDirection.NoTurn, true, null));
    assertNull(NavigationService.toWearTurn(CarDirection.NoTurn, PedestrianDirection.NoTurn, false, null));
  }

  @Test
  public void pedestrianUsesPedestrianDirection()
  {
    assertEquals(WearTurn.LEFT,
                 NavigationService.toWearTurn(CarDirection.NoTurn, PedestrianDirection.TurnLeft, true, DISTANCE));
    assertEquals(
        WearTurn.DESTINATION,
        NavigationService.toWearTurn(CarDirection.NoTurn, PedestrianDirection.ReachedYourDestination, true, DISTANCE));
  }

  @Test
  public void vehicleUsesCarDirection()
  {
    assertEquals(WearTurn.SHARP_LEFT,
                 NavigationService.toWearTurn(CarDirection.TurnSharpLeft, PedestrianDirection.NoTurn, false, DISTANCE));
    assertEquals(
        WearTurn.EXIT_HIGHWAY_RIGHT,
        NavigationService.toWearTurn(CarDirection.ExitHighwayToRight, PedestrianDirection.NoTurn, false, DISTANCE));
  }

  @Test
  public void vehicleWithoutTurnHasNoArrow()
  {
    assertNull(NavigationService.toWearTurn(CarDirection.NoTurn, PedestrianDirection.NoTurn, false, DISTANCE));
  }

  @Test
  public void roundaboutEntryAndExitAreRoundabout()
  {
    for (final CarDirection direction : new CarDirection[] {CarDirection.EnterRoundAbout, CarDirection.LeaveRoundAbout})
      assertEquals(WearTurn.ROUNDABOUT,
                   NavigationService.toWearTurn(direction, PedestrianDirection.NoTurn, false, DISTANCE));
  }
}
