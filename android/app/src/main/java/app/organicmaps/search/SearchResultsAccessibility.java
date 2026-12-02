package app.organicmaps.search;

import android.view.View;
import androidx.core.view.AccessibilityDelegateCompat;
import androidx.core.view.ViewCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import app.organicmaps.R;

final class SearchResultsAccessibility
{
  static void attach(View frame)
  {
    frame.setContentDescription(frame.getContext().getString(R.string.search_read_results));
    ViewCompat.setAccessibilityDelegate(frame, new AccessibilityDelegateCompat() {
      @Override
      public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfoCompat info)
      {
        super.onInitializeAccessibilityNodeInfo(host, info);
        // The frame consumes background taps but has no click command.
        info.setClickable(false);
        info.removeAction(AccessibilityNodeInfoCompat.AccessibilityActionCompat.ACTION_CLICK);
      }
    });
    ViewCompat.addAccessibilityAction(frame, frame.getContext().getString(R.string.search_read_results),
                                      (view, args) -> read(view));
  }

  @SuppressWarnings("deprecation") // Only an explicit user action requests speech.
  private static boolean read(View view)
  {
    CharSequence state = ViewCompat.getStateDescription(view);
    if (!view.isEnabled() || state == null)
      return false;
    view.announceForAccessibility(state);
    return true;
  }

  static void update(View frame, String query, boolean running, int count)
  {
    ViewCompat.setStateDescription(
        frame, frame.getContext().getString(running ? R.string.search_in_progress : R.string.search_results_summary,
                                            query, count));
  }

  private SearchResultsAccessibility() {}
}
