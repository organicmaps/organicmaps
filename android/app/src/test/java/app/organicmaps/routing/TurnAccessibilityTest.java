package app.organicmaps.routing;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;

import android.app.Application;
import android.widget.ImageView;
import app.organicmaps.sdk.routing.CarDirection;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34)
public class TurnAccessibilityTest
{
  @Test
  public void turnLabelFollowsTheManeuverAndExit()
  {
    final ImageView arrow = new ImageView(RuntimeEnvironment.getApplication());
    NavigationController.bindTurn(arrow, CarDirection.EnterRoundAbout, 3);
    assertEquals("Roundabout, exit 3", arrow.getContentDescription());
    NavigationController.bindTurn(arrow, CarDirection.LeaveRoundAbout, 0);
    assertEquals("Roundabout", arrow.getContentDescription());
    NavigationController.bindTurn(arrow, CarDirection.TurnLeft, 0);
    assertEquals("Turn left", arrow.getContentDescription());
    NavigationController.bindTurn(arrow, CarDirection.NoTurn, 0);
    assertNull(arrow.getContentDescription());
  }
}
