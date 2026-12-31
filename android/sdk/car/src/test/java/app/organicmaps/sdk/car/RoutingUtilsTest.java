package app.organicmaps.sdk.car;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;

import androidx.car.app.CarContext;
import androidx.car.app.model.CarColor;
import androidx.car.app.navigation.model.Destination;
import androidx.car.app.navigation.model.TravelEstimate;
import androidx.car.app.navigation.model.Trip;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.util.Distance;
import java.lang.reflect.Field;
import java.util.Objects;
import org.junit.Test;

public class RoutingUtilsTest
{
  private final CarContext mContext = mock(CarContext.class);

  @Test
  public void offTrackKeepsTheDestinationEstimateWithoutAManeuver()
  {
    final Destination track = new Destination.Builder().setName("Track Finish").setAddress("My Ride").build();
    final Trip trip = RoutingUtils.createTrip(mContext, withoutManeuver(), null, track, CarColor.DEFAULT);
    assertFalse(trip.isLoading());
    assertEquals(1, trip.getDestinations().size());
    assertEquals(track, trip.getDestinations().get(0));
    assertEquals(1, trip.getDestinationTravelEstimates().size());
    final TravelEstimate estimate = trip.getDestinationTravelEstimates().get(0);
    final androidx.car.app.model.Distance remaining = Objects.requireNonNull(estimate.getRemainingDistance());
    assertEquals(1.5, remaining.getDisplayDistance(), 0.0);
    assertEquals(androidx.car.app.model.Distance.UNIT_KILOMETERS_P1, remaining.getDisplayUnit());
    assertEquals(600, estimate.getRemainingTimeSeconds());
    assertTrue(trip.getSteps().isEmpty());
  }

  @Test
  public void roadRouteWithoutAManeuverIsStillLoading()
  {
    assertTrue(RoutingUtils.createTrip(mContext, withoutManeuver(), null, null, CarColor.DEFAULT).isLoading());
  }

  // Off a followed track the core keeps the destination estimate but drops the maneuver.
  // RoutingInfo is created by JNI only, so only the fields createTrip() reads are set.
  private static RoutingInfo withoutManeuver()
  {
    final RoutingInfo info = mock(RoutingInfo.class);
    set(info, "distToTarget", new Distance(1.5, "1.5", (byte) 1));
    set(info, "totalTimeInSeconds", 600);
    set(info, "distToTurn", new Distance(-1.0, "", (byte) 0));
    set(info, "currentStreet", "");
    return info;
  }

  private static void set(RoutingInfo info, String name, Object value)
  {
    try
    {
      final Field field = RoutingInfo.class.getField(name);
      field.setAccessible(true);
      field.set(info, value);
    }
    catch (ReflectiveOperationException e)
    {
      throw new AssertionError(e);
    }
  }
}
