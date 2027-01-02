package app.organicmaps.routing;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.app.Activity;
import android.app.Application;
import android.view.View;
import android.view.accessibility.AccessibilityManager;
import android.view.accessibility.AccessibilityNodeInfo;
import androidx.recyclerview.widget.ConcatAdapter;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.routing.RouteMarkData;
import app.organicmaps.sdk.routing.RouteMarkType;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34)
public class RouteAccessibilityTest
{
  private static void layout(RecyclerView list)
  {
    list.measure(View.MeasureSpec.makeMeasureSpec(800, View.MeasureSpec.EXACTLY),
                 View.MeasureSpec.makeMeasureSpec(1000, View.MeasureSpec.EXACTLY));
    list.layout(0, 0, 800, 1000);
  }

  @Test
  public void reorderActionsFollowTheFocusedPoint()
  {
    try (var controller = Robolectric.buildActivity(Activity.class).setup())
    {
      final Activity activity = controller.get();
      activity.setTheme(R.style.MwmTheme);
      final var accessibility = shadowOf(activity.getSystemService(AccessibilityManager.class));
      accessibility.setEnabled(true);
      accessibility.setTouchExplorationEnabled(true);
      final var listener = mock(ManageRouteAdapter.ManageRouteListener.class);
      final var points =
          new RouteMarkData[] {new RouteMarkData("Home", "", RouteMarkType.Start, 0, true, false, false, 0, 0),
                               new RouteMarkData("Coffee", "", RouteMarkType.Intermediate, 0, true, false, false, 1, 0),
                               new RouteMarkData("Work", "", RouteMarkType.Finish, 0, true, false, false, 1, 1)};
      final var list = new RecyclerView(activity);
      list.setLayoutManager(new LinearLayoutManager(activity));
      final var adapter = new ManageRouteAdapter(activity, points, listener);
      when(listener.movePoint(anyInt(), anyInt())).thenAnswer(call -> {
        adapter.moveRoutePoint(call.getArgument(0), call.getArgument(1));
        adapter.setRoutePoints(adapter.getRoutePoints().toArray(new RouteMarkData[0]));
        return true;
      });
      list.setAdapter(new ConcatAdapter(adapter));
      activity.setContentView(list);
      layout(list);

      final View start = list.findViewHolderForAdapterPosition(0).itemView;
      final View finish = list.findViewHolderForAdapterPosition(2).itemView;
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
      assertTrue(start.performAccessibilityAction(AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS, null));
      for (int position = 1; position <= 2; ++position)
      {
        assertTrue(start.performAccessibilityAction(R.id.move_down, null));
        layout(list);
        // The route is reported again when the rebuild completes.
        adapter.setRoutePoints(adapter.getRoutePoints().toArray(new RouteMarkData[0]));
        layout(list);
        assertSame(start, list.findViewHolderForAdapterPosition(position).itemView);
        assertTrue(start.createAccessibilityNodeInfo().isAccessibilityFocused());
      }
    }
  }
}
