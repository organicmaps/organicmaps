package app.organicmaps.routing;

import static org.junit.Assert.*;

import android.app.Activity;
import android.app.Application;
import app.organicmaps.sdk.routing.RouteMarkType;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = {23, 35}, qualifiers = "en-rUS")
public class RoutePointDescriptionAccessibilityTest
{
  @Test
  public void routeRolesDistinguishRepeatedAndUnnamedPoints()
  {
    Activity context = Robolectric.buildActivity(Activity.class).setup().get();
    String start = ManageRouteAdapter.pointDescription(context, RouteMarkType.Start, 0, "Same name");
    String finish = ManageRouteAdapter.pointDescription(context, RouteMarkType.Finish, 0, "Same name");
    assertNotEquals(start, finish);
    assertTrue(ManageRouteAdapter.pointDescription(context, RouteMarkType.Intermediate, 2, "").contains("3"));
  }
}
