package app.organicmaps.widget.placepage.sections;

import static android.view.accessibility.AccessibilityNodeInfo.AccessibilityAction.ACTION_COLLAPSE;
import static android.view.accessibility.AccessibilityNodeInfo.AccessibilityAction.ACTION_EXPAND;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.view.View;
import androidx.appcompat.app.AppCompatActivity;
import app.organicmaps.R;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.bookmarks.data.Metadata;
import app.organicmaps.sdk.editor.OpeningHours;
import app.organicmaps.sdk.editor.data.HoursMinutes;
import app.organicmaps.sdk.editor.data.OpeningHoursInfo;
import app.organicmaps.sdk.editor.data.Timespan;
import app.organicmaps.sdk.editor.data.Timetable;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34, shadows = OpeningHoursAccessibilityTest.Hours.class)
public class OpeningHoursAccessibilityTest
{
  @Implements(OpeningHours.class)
  public static class Hours
  {
    @Implementation
    protected static Timetable[] nativeTimetablesFromString(String source)
    {
      final boolean always = source.equals("24/7");
      final Timespan span =
          new Timespan(new HoursMinutes(always ? 0 : 9, 0, true), new HoursMinutes(always ? 24 : 17, 0, true));
      return new Timetable[] {
          new Timetable(span, new Timespan[0], always, always ? new int[] {1, 2, 3, 4, 5, 6, 7} : new int[] {2})};
    }

    @Implementation
    protected static OpeningHoursInfo nativeGetOpeningHoursInfoFromString(String source, long now)
    {
      final boolean always = source.equals("24/7");
      return new OpeningHoursInfo(0, always, OpeningHoursInfo.TIME_NEVER,
                                  always ? OpeningHoursInfo.TIME_NEVER : now + 3600);
    }
  }

  @Test
  public void actionsFollowTheVisibleSchedule()
  {
    try (var controller = Robolectric.buildActivity(AppCompatActivity.class))
    {
      final AppCompatActivity activity = controller.get();
      activity.setTheme(R.style.MwmTheme);
      controller.setup();
      final var fragment = new PlacePageOpeningHoursFragment();
      activity.getSupportFragmentManager().beginTransaction().add(android.R.id.content, fragment).commitNow();
      final View row = activity.findViewById(R.id.oh_container);
      final MapObject place = mock(MapObject.class);
      when(place.getMetadata(Metadata.MetadataType.FMD_OPEN_HOURS)).thenReturn("Mo 09:00-17:00", "24/7");
      fragment.onChanged(place);
      assertTrue(row.createAccessibilityNodeInfo().getActionList().contains(ACTION_EXPAND));
      assertTrue(row.performAccessibilityAction(ACTION_EXPAND.getId(), null));
      assertTrue(row.createAccessibilityNodeInfo().getActionList().contains(ACTION_COLLAPSE));
      assertFalse(row.performAccessibilityAction(ACTION_EXPAND.getId(), null));
      assertTrue(row.performAccessibilityAction(ACTION_COLLAPSE.getId(), null));
      assertTrue(row.performClick());
      assertTrue(row.createAccessibilityNodeInfo().getActionList().contains(ACTION_COLLAPSE));
      // The weekly schedule shares the parent’s toggle and long press to copy.
      assertFalse(activity.findViewById(R.id.full_opening_hours).isClickable());

      fragment.onChanged(place);
      assertFalse(row.isClickable());
      assertTrue(row.isLongClickable());
      assertFalse(row.createAccessibilityNodeInfo().getActionList().contains(ACTION_COLLAPSE));
      assertFalse(row.createAccessibilityNodeInfo().getActionList().contains(ACTION_EXPAND));
    }
  }
}
