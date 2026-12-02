package app.organicmaps.routing;

import static org.junit.Assert.*;

import android.app.Activity;
import android.app.Application;
import android.content.Context;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.TextView;
import androidx.core.view.ViewCompat;
import app.organicmaps.sdk.routing.*;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = {23, 35}, qualifiers = "en-rUS")
public class NavigationInstructionsAccessibilityTest
{
  private Context mContext;

  @Before
  public void setUp()
  {
    mContext = Robolectric.buildActivity(Activity.class).setup().get();
  }

  @Test
  public void allManeuversAndLaneWaysHaveDescriptions()
  {
    for (CarDirection direction : CarDirection.values())
      assertFalse(NavigationInstructionsAccessibility.maneuver(mContext, direction, 0).isBlank());
    for (PedestrianDirection direction : PedestrianDirection.values())
      assertFalse(NavigationInstructionsAccessibility.maneuver(mContext, direction).isBlank());
    for (LaneWay direction : LaneWay.values())
      assertFalse(NavigationInstructionsAccessibility.laneWay(mContext, direction).isBlank());
    assertNotEquals(NavigationInstructionsAccessibility.maneuver(mContext, CarDirection.TurnRight, 0),
                    NavigationInstructionsAccessibility.maneuver(mContext, CarDirection.TurnLeft, 0));
  }

  @Test
  public void roundaboutExitOnlyAppearsForAKnownExit()
  {
    assertTrue(NavigationInstructionsAccessibility.maneuver(mContext, CarDirection.EnterRoundAbout, 12).contains("12"));
    assertFalse(
        NavigationInstructionsAccessibility.maneuver(mContext, CarDirection.LeaveRoundAbout, 0).contains("Exit 0"));
    assertFalse(NavigationInstructionsAccessibility.maneuver(mContext, CarDirection.TurnLeft, 12).contains("12"));
  }

  @Test
  public void lanesKeepPhysicalOrderAndRecommendedDirection()
  {
    LaneInfo[] lanes = {new LaneInfo(new LaneWay[] {LaneWay.Left}, LaneWay.None),
                        new LaneInfo(new LaneWay[] {LaneWay.Through, LaneWay.Right}, LaneWay.Right)};
    String description = NavigationInstructionsAccessibility.lanes(mContext, lanes);
    assertTrue(description.indexOf("Lane 1") < description.indexOf("Lane 2"));
    assertTrue(description.contains("Recommended"));
    assertTrue(description.contains(NavigationInstructionsAccessibility.laneWay(mContext, LaneWay.Right)));
    assertNull(NavigationInstructionsAccessibility.lanes(mContext, null));
    assertNull(NavigationInstructionsAccessibility.lanes(mContext, new LaneInfo[0]));
  }

  @Test
  public void singleRecommendedDirectionIsNotRepeatedAsTwoInstructions()
  {
    String text = NavigationInstructionsAccessibility.lanes(
        mContext, new LaneInfo[] {new LaneInfo(new LaneWay[] {LaneWay.Right}, LaneWay.Right)});
    assertEquals(1, text.split("Right", -1).length - 1);
    assertTrue(text.contains("Recommended"));
  }

  @Test
  public void groupingKeepsOneReadableTargetWithoutDecorativeChildren()
  {
    FrameLayout frame = new FrameLayout(mContext);
    TextView distance = new TextView(mContext);
    frame.addView(distance);
    NavigationInstructionsAccessibility.group(frame);
    assertTrue(ViewCompat.isScreenReaderFocusable(frame));
    assertEquals(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS, distance.getImportantForAccessibility());
  }
}
