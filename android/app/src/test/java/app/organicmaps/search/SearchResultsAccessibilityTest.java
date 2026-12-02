package app.organicmaps.search;

import static org.junit.Assert.*;

import android.app.Activity;
import android.app.Application;
import android.view.View;
import android.widget.FrameLayout;
import androidx.core.view.ViewCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = {23, 35}, qualifiers = "en-rUS")
public class SearchResultsAccessibilityTest
{
  @Test
  public void summaryTracksCurrentQueryAndDoesNotTurnTheWholeListIntoALiveRegion()
  {
    Activity activity = Robolectric.buildActivity(Activity.class).setup().get();
    FrameLayout frame = new FrameLayout(activity);
    frame.addView(new View(activity));
    SearchResultsAccessibility.attach(frame);
    SearchResultsAccessibility.update(frame, "Coffee", true, 8);
    String pending = ViewCompat.getStateDescription(frame).toString();
    assertTrue(pending.contains("Coffee"));
    SearchResultsAccessibility.update(frame, "Coffee", false, 0);
    String finished = ViewCompat.getStateDescription(frame).toString();
    assertNotEquals(pending, finished);
    assertTrue(finished.contains("0"));
    SearchResultsAccessibility.update(frame, "Museum", false, 3);
    assertTrue(ViewCompat.getStateDescription(frame).toString().contains("Museum"));
    assertEquals(View.ACCESSIBILITY_LIVE_REGION_NONE, ViewCompat.getAccessibilityLiveRegion(frame));
    assertEquals(1, frame.getChildCount());
    AccessibilityNodeInfoCompat info = AccessibilityNodeInfoCompat.wrap(frame.createAccessibilityNodeInfo());
    assertFalse(info.isClickable());
    var action = info.getActionList().stream().filter(a -> a.getLabel() != null).findFirst().orElseThrow();
    assertTrue(frame.performAccessibilityAction(action.getId(), null));
    frame.setEnabled(false);
    assertFalse(frame.performAccessibilityAction(action.getId(), null));
  }
}
