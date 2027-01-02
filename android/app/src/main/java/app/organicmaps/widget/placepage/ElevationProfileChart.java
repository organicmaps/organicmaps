package app.organicmaps.widget.placepage;

import android.annotation.SuppressLint;
import android.content.Context;
import android.os.Build;
import android.os.Bundle;
import android.util.AttributeSet;
import android.view.MotionEvent;
import android.view.ViewConfiguration;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityNodeInfo;
import android.widget.SeekBar;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.util.StringUtils;
import com.github.mikephil.charting.charts.LineChart;
import com.github.mikephil.charting.components.YAxis;
import com.github.mikephil.charting.data.LineDataSet;
import com.github.mikephil.charting.highlight.Highlight;
import com.github.mikephil.charting.utils.MPPointD;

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
    setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_YES);
  }

  private boolean canAdjustSelection()
  {
    return mTouchEnabled && isEnabled() && !isEmpty() && getData().getXMax() > 0;
  }

  @Override
  public void onInitializeAccessibilityNodeInfo(@NonNull AccessibilityNodeInfo info)
  {
    super.onInitializeAccessibilityNodeInfo(info);
    info.setContentDescription(getContext().getText(R.string.elevation));
    if (!canAdjustSelection())
      return;

    final float max = getData().getXMax();
    final Highlight point = getUserHighlight();
    final float x = point == null ? 0 : point.getX();
    info.setClassName(SeekBar.class.getName());
    final var node = AccessibilityNodeInfoCompat.wrap(info);
    if (point != null)
    {
      final String distance = StringUtils.nativeFormatDistance(x).toString(getContext());
      node.setStateDescription(
          getContext().getString(R.string.comma_separated_pair, Framework.nativeFormatAltitude(point.getY()),
                                 getContext().getText(R.string.placepage_distance) + " " + distance));
    }
    node.setRangeInfo(
        new AccessibilityNodeInfoCompat.RangeInfoCompat(AccessibilityNodeInfo.RangeInfo.RANGE_TYPE_FLOAT, 0, max, x));
    if (x > 0)
      info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_BACKWARD);
    if (x < max)
      info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SCROLL_FORWARD);
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N)
      info.addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS);
  }

  @Override
  public boolean performAccessibilityAction(int action, @Nullable Bundle args)
  {
    if (!canAdjustSelection())
      return super.performAccessibilityAction(action, args);

    final float max = getData().getXMax();
    final float selected = getHighlightX();
    final float current = Float.isNaN(selected) ? 0 : selected;
    final float target;
    // Match a seek bar with twenty steps, independent of the current zoom.
    if (action == AccessibilityNodeInfo.ACTION_SCROLL_FORWARD)
      target = Math.min(max, current + max / 20);
    else if (action == AccessibilityNodeInfo.ACTION_SCROLL_BACKWARD)
      target = Math.max(0, current - max / 20);
    else if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N
             && action == AccessibilityNodeInfo.AccessibilityAction.ACTION_SET_PROGRESS.getId() && args != null)
      target = args.getFloat(AccessibilityNodeInfo.ACTION_ARGUMENT_PROGRESS_VALUE, Float.NaN);
    else
      return super.performAccessibilityAction(action, args);

    if (!(target >= 0 && target <= max) || target == selected)
      return false;
    highlightValue(highlightAt(target), true);
    if (mSelectionFinishedListener != null)
      mSelectionFinishedListener.onSelectionFinished(target);
    sendAccessibilityEvent(AccessibilityEvent.TYPE_VIEW_SELECTED);
    return true;
  }

  @NonNull
  public Highlight highlightAt(float distance)
  {
    final var entry = SmoothLineChartRenderer.FollowedSection.entryAt(getData(), distance);
    if (entry != null)
      return new Highlight(distance, entry.getY(), 0);
    final LineDataSet profile = (LineDataSet) getData().getDataSetByIndex(0);
    return ElevationChartUtils.highlightAt(profile.getEntries(), distance);
  }

  @Override
  public boolean onInterceptTouchEvent(MotionEvent ev)
  {
    getParent().requestDisallowInterceptTouchEvent(true);
    return super.onInterceptTouchEvent(ev);
  }

  /**
   * Reports a committed selection after a finger lift or accessibility action.
   * Cancelling restores the original point. A continuing fling does not commit again.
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
    final float x = getHighlightX();
    final float startX = mGestureStartHighlight == null ? Float.NaN : mGestureStartHighlight.getX();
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
    return h == null || h.length == 0 ? null : h[h.length - 1];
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
