package app.organicmaps.widget;

import android.content.Context;
import android.graphics.Rect;
import android.util.AttributeSet;
import android.view.MotionEvent;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.customview.widget.ExploreByTouchHelper;
import app.organicmaps.sdk.MapView;

/** Forwards accessibility exploration and keyboard focus to the virtual map objects. */
public class AccessibleMapView extends MapView
{
  @Nullable
  private ExploreByTouchHelper mAccessibilityHelper;

  public AccessibleMapView(@NonNull Context context, @Nullable AttributeSet attrs)
  {
    super(context, attrs);
  }

  void setAccessibilityHelper(ExploreByTouchHelper helper)
  {
    mAccessibilityHelper = helper;
  }

  @Override
  protected boolean dispatchHoverEvent(@NonNull MotionEvent event)
  {
    if (mAccessibilityHelper != null && mAccessibilityHelper.dispatchHoverEvent(event))
      return true;
    return super.dispatchHoverEvent(event);
  }

  @Override
  public boolean onTouchEvent(@NonNull MotionEvent event)
  {
    boolean handled = super.onTouchEvent(event);
    if (handled && mAccessibilityHelper instanceof MapAccessibilityHelper helper)
      helper.onMapTouch(event);
    return handled;
  }

  @Override
  protected void onFocusChanged(boolean gainFocus, int direction, @Nullable Rect previouslyFocusedRect)
  {
    super.onFocusChanged(gainFocus, direction, previouslyFocusedRect);
    if (mAccessibilityHelper != null)
      mAccessibilityHelper.onFocusChanged(gainFocus, direction, previouslyFocusedRect);
  }
}
