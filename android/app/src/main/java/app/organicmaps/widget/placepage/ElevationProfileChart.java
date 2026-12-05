package app.organicmaps.widget.placepage;

import android.annotation.SuppressLint;
import android.content.Context;
import android.os.Bundle;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.ViewConfiguration;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.SeekBar;
import androidx.annotation.Nullable;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.util.StringUtils;
import com.github.mikephil.charting.charts.LineChart;
import com.github.mikephil.charting.components.IMarker;
import com.github.mikephil.charting.components.YAxis;
import com.github.mikephil.charting.data.LineDataSet;
import com.github.mikephil.charting.highlight.Highlight;
import com.github.mikephil.charting.utils.MPPointD;
import java.util.List;

public class ElevationProfileChart extends LineChart
{
  private static final float CAPTURE_RADIUS_DP = 22f;

  public interface OnSelectionFinishedListener
  {
    void onSelectionFinished(float x);
  }

  private boolean mIsSelecting;
  private boolean mSelectConfirmed;
  private float mMarkerScreenX;
  private float mTouchStartX;
  private float mLastHighlightedX = Float.NaN;
  private int mTouchSlop;
  @Nullable
  private OnSelectionFinishedListener mSelectionFinishedListener;
  @Nullable
  private Highlight mGestureStartHighlight;
  private boolean mTouching;

  public ElevationProfileChart(Context context)
  {
    super(context);
  }

  public ElevationProfileChart(Context context, AttributeSet attrs)
  {
    super(context, attrs);
  }

  public ElevationProfileChart(Context context, AttributeSet attrs, int defStyle)
  {
    super(context, attrs, defStyle);
  }

  @Override
  protected void init()
  {
    super.init();
    mTouchSlop = ViewConfiguration.get(getContext()).getScaledTouchSlop();
    setFocusable(true);
    setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
    setContentDescription(getContext().getString(R.string.elevation_profile_selection));
  }

  private boolean canAdjustSelection()
  {
    return isEnabled() && mTouchEnabled && getData() != null && getData().getEntryCount() > 1
 && getData().getXMax() > getData().getXMin();
  }

  @Override
  public void onInitializeAccessibilityNodeInfo(AccessibilityNodeInfo info)
  {
    super.onInitializeAccessibilityNodeInfo(info);
    if (getData() == null || getData().getEntryCount() == 0)
      return;
    final float min = getData().getXMin();
    final float max = getData().getXMax();
    final float selected = getHighlightX();
    final String total = StringUtils.nativeFormatDistance(max).toString(getContext());
    final AccessibilityNodeInfoCompat compat = AccessibilityNodeInfoCompat.wrap(info);
    compat.setStateDescription(
        Float.isNaN(selected)
            ? getContext().getString(R.string.elevation_profile_no_selection, total)
            : getContext().getString(R.string.elevation_profile_selected_point,
                                     StringUtils.nativeFormatDistance(selected).toString(getContext()), total,
                                     Framework.nativeFormatAltitude(getUserHighlight().getY())));
    if (!canAdjustSelection())
      return;
    info.setClassName(SeekBar.class.getName());
    info.setRangeInfo(
        AccessibilityNodeInfo.RangeInfo.obtain(AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, min, max,
                                               Float.isNaN(selected) ? min : Math.max(min, Math.min(selected, max))));
    info.setScrollable(true);
    if (Float.isNaN(selected) || selected < max)
      info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD);
    if (Float.isNaN(selected) || selected > min)
      info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD);
    compat.addAction(AccessibilityNodeInfoCompat.AccessibilityActionCompat.ACTION_SET_PROGRESS);
  }

  private float selectionStep()
  {
    return (getData().getXMax() - getData().getXMin()) / 20f;
  }

  private float selectionPosition()
  {
    final float selected = getHighlightX();
    return Float.isNaN(selected) ? getData().getXMin() : selected;
  }

  @Override
  public boolean performAccessibilityAction(int action, Bundle arguments)
  {
    if (action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD || action == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD
        || action == AccessibilityNodeInfoCompat.AccessibilityActionCompat.ACTION_SET_PROGRESS.getId())
    {
      if (!canAdjustSelection())
        return false;
      if (action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD)
        return selectForAccessibility(selectionPosition() + selectionStep());
      if (action == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD)
        return selectForAccessibility(selectionPosition() - selectionStep());
      if (arguments == null)
        return false;
      return selectForAccessibility(
          arguments.getFloat(AccessibilityNodeInfoCompat.ACTION_ARGUMENT_PROGRESS_VALUE, Float.NaN));
    }
    return super.performAccessibilityAction(action, arguments);
  }

  @Override
  public boolean onKeyDown(int keyCode, KeyEvent event)
  {
    if (!canAdjustSelection() || !event.hasNoModifiers())
      return super.onKeyDown(keyCode, event);
    return switch (keyCode)
    {
      case KeyEvent.KEYCODE_DPAD_LEFT -> selectForAccessibility(selectionPosition() - selectionStep());
      case KeyEvent.KEYCODE_DPAD_RIGHT -> selectForAccessibility(selectionPosition() + selectionStep());
      case KeyEvent.KEYCODE_MOVE_HOME -> selectForAccessibility(getData().getXMin());
      case KeyEvent.KEYCODE_MOVE_END -> selectForAccessibility(getData().getXMax());
      default -> super.onKeyDown(keyCode, event);
    };
  }

  private boolean selectForAccessibility(float requested)
  {
    if (Float.isNaN(requested) || Float.isInfinite(requested)
        || !(getData().getDataSetByIndex(0) instanceof LineDataSet set))
      return false;
    final float startX = getHighlightX();
    final Highlight highlight = ElevationChartUtils.highlightAt(set.getValues(), requested);
    if (highlight.getX() == startX)
      return false;
    highlightValue(highlight, true);
    if (mSelectionFinishedListener != null)
      reportSelectionFinished(startX);
    sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_SELECTED);
    return true;
  }

  @Override
  public boolean onInterceptTouchEvent(MotionEvent ev)
  {
    getParent().requestDisallowInterceptTouchEvent(true);
    return super.onInterceptTouchEvent(ev);
  }

  /**
   * Reports the selected X when the finger that changed the selection lifts, and restores the selection a cancelled
   * gesture started from. A zoomed-in chart can still fling the selection after the lift, which is not reported.
   */
  public void setOnSelectionFinishedListener(@Nullable OnSelectionFinishedListener listener)
  {
    mSelectionFinishedListener = listener;
  }

  /** Whether the user is touching the chart and so may still move the selection. */
  public boolean isSelectionInProgress()
  {
    return mTouching;
  }

  @SuppressLint("ClickableViewAccessibility")
  @Override
  public boolean onTouchEvent(MotionEvent event)
  {
    final int action = event.getActionMasked();
    if (action == MotionEvent.ACTION_DOWN)
      mGestureStartHighlight = getUserHighlight();
    mTouching = action != MotionEvent.ACTION_UP && action != MotionEvent.ACTION_CANCEL;
    final boolean handled = handleTouchEvent(event);
    if (mSelectionFinishedListener != null)
    {
      if (action == MotionEvent.ACTION_UP)
      {
        // An unzoomed drag highlights on moves only, and the finger can lift past the last one, e.g. at the finish.
        if (mIsSelecting && mSelectConfirmed && !isZoomedIn())
          performHighlightAtScreenX(event.getX());
        reportSelectionFinished();
      }
      else if (action == MotionEvent.ACTION_CANCEL)
        highlightValue(mGestureStartHighlight, true);
    }
    return handled;
  }

  @Override
  protected void onDetachedFromWindow()
  {
    super.onDetachedFromWindow();
    // A gesture interrupted by the detach may never get its ACTION_UP or ACTION_CANCEL.
    mTouching = false;
  }

  private void reportSelectionFinished()
  {
    reportSelectionFinished(mGestureStartHighlight == null ? Float.NaN : mGestureStartHighlight.getX());
  }

  private void reportSelectionFinished(float startX)
  {
    final float x = getHighlightX();
    if (!Float.isNaN(x) && x != startX)
      mSelectionFinishedListener.onSelectionFinished(x);
  }

  private boolean handleTouchEvent(MotionEvent event)
  {
    if (!mTouchEnabled)
      return super.onTouchEvent(event);

    final int action = event.getActionMasked();

    if (action == MotionEvent.ACTION_DOWN)
    {
      mLastHighlightedX = Float.NaN;
      mMarkerScreenX = getCurrentHighlightScreenX();
      mIsSelecting = !isZoomedIn() || isTouchNearHighlight(event.getX(), mMarkerScreenX);
      // When zoomed, highlight immediately. When not zoomed, wait for finger
      // to move past touchSlop to distinguish drag from pinch-zoom start.
      mSelectConfirmed = isZoomedIn();
      mTouchStartX = event.getX();
    }

    // Second finger → zoom, stop selecting.
    if (action == MotionEvent.ACTION_POINTER_DOWN)
    {
      mIsSelecting = false;
      // Preserve current marker position if the user already dragged it.
      if (mSelectConfirmed || isZoomedIn())
        mMarkerScreenX = getCurrentHighlightScreenX();
      mSelectConfirmed = false;
      if (hasHighlight())
        performHighlightAtScreenX(mMarkerScreenX);
    }

    // SELECT: marker follows finger on drag; taps delegated to super's onSingleTapUp.
    if (mIsSelecting)
    {
      if (action == MotionEvent.ACTION_MOVE)
      {
        if (!mSelectConfirmed && Math.abs(event.getX() - mTouchStartX) > mTouchSlop)
          mSelectConfirmed = true;
        if (mSelectConfirmed)
          performHighlightAtScreenX(event.getX());
      }
      if (isZoomedIn())
      {
        // Super doesn't see events when zoomed, so handle taps ourselves.
        if (action == MotionEvent.ACTION_UP)
          performHighlightAtScreenX(event.getX());
        return true;
      }
      // Reset mLastHighlighted so super's onSingleTapUp → performHighlight
      // doesn't toggle OFF the highlight we're about to set.
      if (action == MotionEvent.ACTION_UP)
        mChartTouchListener.setLastHighlighted(null);
      return super.onTouchEvent(event);
    }

    // PAN / ZOOM: chart moves, marker stays at fixed screen-X.
    boolean result = super.onTouchEvent(event);
    if (action == MotionEvent.ACTION_MOVE && hasHighlight())
      performHighlightAtScreenX(mMarkerScreenX);
    return result;
  }

  @Override
  public void computeScroll()
  {
    float prevLowestX = getLowestVisibleX();
    super.computeScroll();
    // During deceleration (fling) the viewport changes without touch events.
    // Keep the marker at its fixed screen position.
    if (!mIsSelecting && getLowestVisibleX() != prevLowestX && hasHighlight())
      performHighlightAtScreenX(mMarkerScreenX);
  }

  @Override
  public void highlightValue(Highlight highlight, boolean callListener)
  {
    mLocationOnlyHighlight = false;
    super.highlightValue(highlight, callListener);
  }

  @Override
  public void highlightValues(List<Highlight> highlights, List<IMarker> markers)
  {
    super.highlightValues(highlights, markers);
    mLocationOnlyHighlight =
        highlights.size() == 1 && markers.size() == 1 && markers.get(0) instanceof CurrentLocationMarkerView;
  }

  private boolean mLocationOnlyHighlight;

  private boolean hasHighlight()
  {
    return getUserHighlight() != null;
  }

  /** @return the X of the user-selected highlight, or NaN without one. */
  public float getHighlightX()
  {
    final Highlight h = getUserHighlight();
    return h == null ? Float.NaN : h.getX();
  }

  // The user-selected highlight is always last: ChartController.selectAtDistance() passes [curPos, h] in that order;
  // RouteElevationChartController uses a single highlight.
  @Nullable
  private Highlight getUserHighlight()
  {
    final Highlight[] h = getHighlighted();
    if (h == null || h.length == 0)
      return null;
    // A lone location marker is not a user selection. Keep the visual marker unchanged.
    if (mLocationOnlyHighlight)
      return null;
    return h[h.length - 1];
  }

  private boolean isZoomedIn()
  {
    // Threshold above 1.0 to ignore floating-point jitter around the default scale.
    return getViewPortHandler().getScaleX() > 1.01f;
  }

  private float getCurrentHighlightScreenX()
  {
    final Highlight last = getUserHighlight();
    if (last == null)
      return getWidth() / 2f;

    final MPPointD pix = getTransformer(YAxis.AxisDependency.LEFT).getPixelForValues(last.getX(), last.getY());
    final float result = (float) pix.x;
    MPPointD.recycleInstance(pix);
    return result;
  }

  private boolean isTouchNearHighlight(float touchX, float highlightScreenX)
  {
    if (!hasHighlight())
      return false;

    final float captureRadiusPx = CAPTURE_RADIUS_DP * getResources().getDisplayMetrics().density;
    return Math.abs(touchX - highlightScreenX) <= captureRadiusPx;
  }

  private void performHighlightAtScreenX(float screenX)
  {
    if (getHighlighter() == null)
      return;
    // Cheap pre-check: convert screen → data X without allocating a Highlight.
    final MPPointD pos = getTransformer(YAxis.AxisDependency.LEFT).getValuesByTouchPoint(screenX, 0);
    final float dataX = (float) pos.x;
    MPPointD.recycleInstance(pos);
    if (dataX == mLastHighlightedX)
      return;
    final Highlight h = getHighlighter().getHighlight(screenX, 0);
    if (h != null)
    {
      mLastHighlightedX = h.getX();
      highlightValue(h, true);
    }
  }
}
