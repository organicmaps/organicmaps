package app.organicmaps.routing;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.app.Activity;
import android.app.Application;
import android.view.View;
import android.view.accessibility.AccessibilityManager;
import android.widget.ImageView;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.routing.CarDirection;
import app.organicmaps.sdk.routing.RouteMarkData;
import app.organicmaps.sdk.routing.RouteMarkType;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34)
public class RouteAccessibilityTest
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

  @Test
  public void reorderActionsRespectRouteBoundaries()
  {
    try (var controller = Robolectric.buildActivity(Activity.class).setup())
    {
      final Activity activity = controller.get();
      activity.setTheme(R.style.MwmTheme);
      shadowOf(activity.getSystemService(AccessibilityManager.class)).setEnabled(true);
      final var listener = mock(ManageRouteAdapter.ManageRouteListener.class);
      when(listener.movePoint(0, 1)).thenReturn(true);
      final var points =
          new RouteMarkData[] {new RouteMarkData("Home", "", RouteMarkType.Start, 0, true, false, false, 0, 0),
                               new RouteMarkData("Work", "", RouteMarkType.Finish, 0, true, false, false, 1, 1)};
      final var list = new RecyclerView(activity);
      list.setLayoutManager(new LinearLayoutManager(activity));
      list.setAdapter(new ManageRouteAdapter(activity, points, listener));
      activity.setContentView(list);
      list.measure(View.MeasureSpec.makeMeasureSpec(800, View.MeasureSpec.EXACTLY),
                   View.MeasureSpec.makeMeasureSpec(1000, View.MeasureSpec.EXACTLY));
      list.layout(0, 0, 800, 1000);

      final View start = list.findViewHolderForAdapterPosition(0).itemView;
      final View finish = list.findViewHolderForAdapterPosition(1).itemView;
      final var startNode = start.createAccessibilityNodeInfo();
      assertTrue(startNode.isClickable());
      assertFalse(start.findViewById(R.id.drag_icon).isImportantForAccessibility());
      assertTrue(startNode.getActionList().stream().anyMatch(a -> a.getId() == R.id.move_down));
      assertFalse(startNode.getActionList().stream().anyMatch(a -> a.getId() == R.id.move_up));
      final var finishNode = finish.createAccessibilityNodeInfo();
      assertTrue(finishNode.getActionList().stream().anyMatch(a -> a.getId() == R.id.move_up));
      assertFalse(finishNode.getActionList().stream().anyMatch(a -> a.getId() == R.id.move_down));
      assertFalse(start.performAccessibilityAction(R.id.move_up, null));
      assertFalse(finish.performAccessibilityAction(R.id.move_down, null));
      assertTrue(start.performAccessibilityAction(R.id.move_down, null));
      verify(listener).movePoint(0, 1);
    }
  }
}
