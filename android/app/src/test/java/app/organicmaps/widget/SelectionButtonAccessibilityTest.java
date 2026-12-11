package app.organicmaps.widget;

import static org.junit.Assert.*;

import android.app.Activity;
import android.app.Application;
import android.text.InputType;
import android.widget.Button;
import android.widget.EditText;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = {23, 35})
public class SelectionButtonAccessibilityTest
{
  @Test
  public void readonlyPickerIsAButtonAndDoesNotOfferEditing()
  {
    Activity activity = Robolectric.buildActivity(Activity.class).setup().get();
    EditText field = new EditText(activity);
    field.setInputType(InputType.TYPE_NULL);
    field.setText("My list");
    field.setKeyListener(null);
    java.util.concurrent.atomic.AtomicInteger clicks = new java.util.concurrent.atomic.AtomicInteger();
    field.setOnClickListener(v -> clicks.incrementAndGet());
    ButtonAccessibility.attach(field);
    AccessibilityNodeInfoCompat info = AccessibilityNodeInfoCompat.wrap(field.createAccessibilityNodeInfo());
    assertEquals(Button.class.getName(), info.getClassName());
    assertFalse(info.isEditable());
    assertTrue(info.isClickable());
    assertTrue(field.performAccessibilityAction(AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertEquals(1, clicks.get());
    field.setClickable(false);
    assertFalse(field.performAccessibilityAction(AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    field.setClickable(true);
    field.setEnabled(false);
    assertFalse(field.performAccessibilityAction(AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertEquals(1, clicks.get());
    assertFalse(info.getActionList().contains(AccessibilityNodeInfoCompat.AccessibilityActionCompat.ACTION_SET_TEXT));
    assertTrue(field.isFocusable());
    assertTrue(info.getText().toString().contains("My list"));
  }
}
