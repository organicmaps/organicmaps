package app.organicmaps.widget;

import android.content.Context;
import android.graphics.Rect;
import android.os.Build;
import android.os.SystemClock;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import android.view.ViewParent;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import androidx.annotation.Nullable;
import androidx.core.view.ViewCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat.AccessibilityActionCompat;
import app.organicmaps.sdk.MapScrollState;

/** Reports actual user-requested map movement; idle GPS/camera updates remain silent. */
final class MapScrollAccessibility
{
  interface Source
  {
    boolean isReady();
    void scroll(double x, double y);
    @Nullable
    double[] getCenter();
    @Nullable
    default MapScrollState getScrollState(double lat, double lon)
    {
      return null;
    }
  }

  private static final AccessibilityActionCompat[] ACTIONS = {
      AccessibilityActionCompat.ACTION_SCROLL_FORWARD, AccessibilityActionCompat.ACTION_SCROLL_BACKWARD,
      AccessibilityActionCompat.ACTION_SCROLL_UP,      AccessibilityActionCompat.ACTION_SCROLL_DOWN,
      AccessibilityActionCompat.ACTION_SCROLL_LEFT,    AccessibilityActionCompat.ACTION_SCROLL_RIGHT};
  private final View mHost;
  private final Source mSource;
  private final AccessibilityManager mManager;
  private final int mTouchSlop;
  @Nullable
  private double[] mCenter;
  private float mDownX;
  private float mDownY;
  private boolean mTouching;
  private boolean mWatching;
  private long mFeedbackUntil;
  private final Runnable mCheck = this::checkMovement;

  MapScrollAccessibility(View host, Source source)
  {
    mHost = host;
    mSource = source;
    mManager = (AccessibilityManager) host.getContext().getSystemService(Context.ACCESSIBILITY_SERVICE);
    mTouchSlop = ViewConfiguration.get(host.getContext()).getScaledTouchSlop();
    addAction(ACTIONS[0], 0, 1);
    addAction(ACTIONS[1], 0, -1);
    addAction(ACTIONS[2], 0, -1);
    addAction(ACTIONS[3], 0, 1);
    addAction(ACTIONS[4], -1, 0);
    addAction(ACTIONS[5], 1, 0);
  }

  private void addAction(AccessibilityActionCompat action, int x, int y)
  {
    ViewCompat.replaceAccessibilityAction(mHost, action, null, (view, args) -> scroll(x, y));
  }

  private boolean canScroll()
  {
    if (mHost.getImportantForAccessibility() == View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS)
      return false;
    return mHost.isEnabled() && mSource.isReady() && mHost.isShown();
  }

  void populateNode(AccessibilityNodeInfoCompat info)
  {
    boolean available = canScroll();
    info.setScrollable(available);
    if (!available)
      for (AccessibilityActionCompat action : ACTIONS)
        info.removeAction(action);
  }

  boolean scroll(int x, int y)
  {
    Rect visible = new Rect();
    if (!canScroll() || !mHost.getLocalVisibleRect(visible))
      return false;
    stop();
    mCenter = mSource.getCenter();
    mSource.scroll(x * visible.width() / 2.0, y * visible.height() / 2.0);
    watch();
    return true;
  }

  void onTouch(MotionEvent event)
  {
    if (!mManager.isTouchExplorationEnabled() || !canScroll())
    {
      stop();
      return;
    }
    switch (event.getActionMasked())
    {
    case MotionEvent.ACTION_DOWN ->
    {
      stop();
      mTouching = true;
      mCenter = mSource.getCenter();
      mDownX = event.getX();
      mDownY = event.getY();
    }
    case MotionEvent.ACTION_MOVE ->
    {
      if (mTouching && Math.hypot(event.getX() - mDownX, event.getY() - mDownY) > mTouchSlop)
        watch();
    }
    case MotionEvent.ACTION_UP ->
    {
      mTouching = false;
      mFeedbackUntil = SystemClock.uptimeMillis() + 1000;
      if (!mWatching)
        mCenter = null;
    }
    case MotionEvent.ACTION_CANCEL -> stop();
    }
  }

  private void watch()
  {
    mFeedbackUntil = SystemClock.uptimeMillis() + 1000;
    if (mWatching || mCenter == null || !mManager.isEnabled())
      return;
    mWatching = true;
    mHost.postDelayed(mCheck, 100);
  }

  private void checkMovement()
  {
    if (mCenter == null || !mManager.isEnabled() || !canScroll()
        || (!mTouching && SystemClock.uptimeMillis() > mFeedbackUntil))
    {
      stop();
      return;
    }
    MapScrollState state = mSource.getScrollState(mCenter[0], mCenter[1]);
    if (state == null)
    {
      stop();
      return;
    }
    int dx = pixels(state.mDeltaX);
    int dy = pixels(state.mDeltaY);
    if (dx != 0 || dy != 0)
    {
      mCenter = new double[] {state.mLat, state.mLon};
      AccessibilityEvent event = AccessibilityEvent.obtain(AccessibilityEvent.TYPE_VIEW_SCROLLED);
      mHost.onInitializeAccessibilityEvent(event);
      event.setSource(mHost);
      event.setScrollable(true);
      // The map wraps and rotates; screen deltas describe movement without inventing a list position.
      event.setScrollX(0);
      event.setScrollY(0);
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P)
      {
        event.setScrollDeltaX(dx);
        event.setScrollDeltaY(dy);
      }
      // View.sendAccessibilityEventUnchecked reinitializes the event with the SurfaceView's zero offsets.
      ViewParent parent = mHost.getParent();
      if (parent != null)
        parent.requestSendAccessibilityEvent(mHost, event);
    }
    mHost.postDelayed(mCheck, 100);
  }

  private static int pixels(double value)
  {
    return (int) Math.max(Integer.MIN_VALUE, Math.min(Integer.MAX_VALUE, Math.round(value)));
  }

  void stop()
  {
    mHost.removeCallbacks(mCheck);
    mCenter = null;
    mWatching = false;
    mTouching = false;
  }
}
