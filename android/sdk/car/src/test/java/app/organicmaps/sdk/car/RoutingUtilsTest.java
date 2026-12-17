package app.organicmaps.sdk.car;

import static org.junit.Assert.assertEquals;

import androidx.car.app.CarContext;
import androidx.car.app.model.CarColor;
import androidx.car.app.navigation.model.Maneuver;
import androidx.car.app.navigation.model.Step;
import androidx.car.app.navigation.model.Trip;
import androidx.car.app.testing.TestCarContext;
import app.organicmaps.sdk.routing.CarDirection;
import app.organicmaps.sdk.routing.PedestrianDirection;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.util.Distance;
import java.lang.reflect.Constructor;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34)
public class RoutingUtilsTest
{
  private final CarContext mContext = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());

  @Test
  public void unnamedSecondTurnGetsBlankCueAndItsManeuver() throws ReflectiveOperationException
  {
    final List<Step> steps = createTrip(CarDirection.TurnLeft, "", CarDirection.TurnRight, "").getSteps();

    assertEquals(2, steps.size());
    final Step next = steps.get(1);
    assertEquals(" ", next.getCue().toCharSequence().toString());
    final Maneuver maneuver = next.getManeuver();
    assertEquals(Maneuver.TYPE_TURN_NORMAL_RIGHT, maneuver.getType());
    assertEquals(CarDirection.TurnRight.getTurnRes(), maneuver.getIcon().getIcon().getResId());
  }

  @Test
  public void namedStreetWithoutSecondTurnHasOneStep() throws ReflectiveOperationException
  {
    assertEquals(1, createTrip(CarDirection.TurnLeft, "Main Street", CarDirection.NoTurn, "").getSteps().size());
  }

  @Test
  public void leavingRoundaboutHasOneStep() throws ReflectiveOperationException
  {
    final Trip trip =
        createTrip(CarDirection.EnterRoundAbout, "Main Street", CarDirection.LeaveRoundAbout, "Exit Road");
    assertEquals(1, trip.getSteps().size());
  }

  private Trip createTrip(CarDirection carDirection, String nextStreet, CarDirection nextCarDirection,
                          String nextNextStreet) throws ReflectiveOperationException
  {
    final Constructor<?> constructor = RoutingInfo.class.getDeclaredConstructors()[0];
    constructor.setAccessible(true);
    final Distance distance = new Distance(100.0, "100", (byte) 0);
    final RoutingInfo info = (RoutingInfo) constructor.newInstance(
        distance, distance, "", nextStreet, null, nextNextStreet, null, 0.0, carDirection, nextCarDirection,
        PedestrianDirection.NoTurn, 0, 0, null, false, false, null, -1.0, false, false);
    return RoutingUtils.createTrip(mContext, info, null, CarColor.DEFAULT);
  }
}
