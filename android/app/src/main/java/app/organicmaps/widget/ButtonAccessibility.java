package app.organicmaps.widget;

import android.os.Bundle;
import android.view.View;
import android.widget.Button;
import androidx.core.view.AccessibilityDelegateCompat;
import androidx.core.view.ViewCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;

/** Gives text-based commands native button semantics without changing their appearance. */
public final class ButtonAccessibility
{
  private static final AccessibilityDelegateCompat BUTTON = new AccessibilityDelegateCompat() {
    @Override
    public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfoCompat info)
    {
      super.onInitializeAccessibilityNodeInfo(host, info);
      info.setClassName(Button.class.getName());
      info.setEditable(false);
      info.removeAction(AccessibilityNodeInfoCompat.AccessibilityActionCompat.ACTION_SET_TEXT);
      if (host.hasOnClickListeners())
      {
        // A readonly EditText can otherwise suppress its click semantics.
        info.setClickable(host.isClickable() && host.isEnabled());
        if (host.isClickable() && host.isEnabled())
          info.addAction(AccessibilityNodeInfoCompat.AccessibilityActionCompat.ACTION_CLICK);
        else
          info.removeAction(AccessibilityNodeInfoCompat.AccessibilityActionCompat.ACTION_CLICK);
      }
    }

    @Override
    public boolean performAccessibilityAction(View host, int action, Bundle args)
    {
      if (action == AccessibilityNodeInfoCompat.ACTION_CLICK && host.hasOnClickListeners())
        return host.isEnabled() && host.isClickable() && host.performClick();
      return super.performAccessibilityAction(host, action, args);
    }
  };

  public static void attach(View view)
  {
    view.setFocusable(true);
    if (view.hasOnClickListeners())
      view.setClickable(true);
    ViewCompat.setAccessibilityDelegate(view, BUTTON);
  }

  private ButtonAccessibility() {}
}
