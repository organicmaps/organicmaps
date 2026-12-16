package app.organicmaps.widget;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.app.Activity;
import android.app.Application;
import android.content.Context;
import android.os.Build;
import android.os.Looper;
import android.view.MotionEvent;
import android.view.View;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.widget.FrameLayout;
import androidx.core.view.AccessibilityDelegateCompat;
import androidx.core.view.ViewCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import app.organicmaps.sdk.MapScrollState;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.TimeUnit;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = {23, 35}, qualifiers = "w600dp-h700dp-mdpi")
public class MapScrollAccessibilityTest
{
  private final Source mSource = new Source();
  private EventHost mRoot;
  private View mHost;
  private MapScrollAccessibility mScroll;

  @Before
  public void setUp()
  {
    Activity activity = Robolectric.buildActivity(Activity.class).setup().get();
    AccessibilityManager manager = (AccessibilityManager) activity.getSystemService(Context.ACCESSIBILITY_SERVICE);
    Shadows.shadowOf(manager).setEnabled(true);
    Shadows.shadowOf(manager).setTouchExplorationEnabled(true);
    mRoot = new EventHost(activity);
    mHost = new View(activity);
    mHost.setFocusable(true);
    mHost.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
    mHost.setContentDescription("Map");
    mRoot.addView(mHost, new FrameLayout.LayoutParams(600, 600));
    activity.setContentView(mRoot);
    mRoot.measure(View.MeasureSpec.makeMeasureSpec(600, View.MeasureSpec.EXACTLY),
                  View.MeasureSpec.makeMeasureSpec(600, View.MeasureSpec.EXACTLY));
    mRoot.layout(0, 0, 600, 600);
    mScroll = new MapScrollAccessibility(mHost, mSource);
    ViewCompat.setAccessibilityDelegate(mHost, new AccessibilityDelegateCompat() {
      @Override
      public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfoCompat info)
      {
        super.onInitializeAccessibilityNodeInfo(host, info);
        mScroll.populateNode(info);
      }
    });
    Shadows.shadowOf(Looper.getMainLooper()).idle();
  }

  private void waitFor(long milliseconds)
  {
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(milliseconds, TimeUnit.MILLISECONDS);
  }

  private void touch(int action, float y)
  {
    MotionEvent event = MotionEvent.obtain(0, 0, action, 300, y, 0);
    mScroll.onTouch(event);
    event.recycle();
  }

  @Test
  public void standardActionsUseTheVisibleViewportAndWaitForActualMovement()
  {
    assertTrue(mHost.createAccessibilityNodeInfo().isScrollable());
    assertTrue(mHost.performAccessibilityAction(AccessibilityNodeInfoCompat.ACTION_SCROLL_FORWARD, null));
    assertEquals(300, mSource.mY, 0);
    waitFor(100);
    assertTrue(mRoot.mEvents.isEmpty());
    mSource.mLat = -5;
    waitFor(100);
    assertEquals(1, mRoot.mEvents.size());
    assertEquals(0, mRoot.mEvents.get(0)[1]);
    if (Build.VERSION.SDK_INT >= 28)
      assertEquals(50, mRoot.mEvents.get(0)[4]);
    waitFor(100);
    assertEquals(1, mRoot.mEvents.size());
    assertTrue(mHost.performAccessibilityAction(AccessibilityNodeInfoCompat.ACTION_SCROLL_BACKWARD, null));
    assertEquals(-300, mSource.mY, 0);
    assertTrue(mHost.performAccessibilityAction(
        AccessibilityNodeInfoCompat.AccessibilityActionCompat.ACTION_SCROLL_LEFT.getId(), null));
    assertEquals(-300, mSource.mX, 0);
    mScroll.stop();
  }

  @Test
  public void gestureReportsMovementAndStopsBeforeLaterGpsUpdates()
  {
    touch(MotionEvent.ACTION_DOWN, 400);
    touch(MotionEvent.ACTION_MOVE, 200);
    mSource.mLat = -4;
    waitFor(100);
    assertEquals(1, mRoot.mEvents.size());
    touch(MotionEvent.ACTION_UP, 200);
    waitFor(1200);
    int reads = mSource.mReads;
    mSource.mLat = -50;
    waitFor(1000);
    assertEquals(reads, mSource.mReads);
    assertEquals(1, mRoot.mEvents.size());
  }

  @Test
  public void tapsAndUnchangedMapAtTheBoundaryStaySilent()
  {
    touch(MotionEvent.ACTION_DOWN, 400);
    touch(MotionEvent.ACTION_UP, 400);
    mSource.mLat = -5;
    waitFor(500);
    assertEquals(0, mSource.mReads);
    touch(MotionEvent.ACTION_DOWN, 400);
    touch(MotionEvent.ACTION_MOVE, 100);
    touch(MotionEvent.ACTION_UP, 100);
    waitFor(1500);
    assertTrue(mRoot.mEvents.isEmpty());
  }

  @Test
  public void hiddenDisabledAndStoppedMapsRejectOrCancelFeedback()
  {
    assertTrue(mScroll.scroll(0, 1));
    mHost.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
    mSource.mLat = -5;
    waitFor(200);
    assertTrue(mRoot.mEvents.isEmpty());
    assertFalse(mScroll.scroll(0, 1));
    assertFalse(mHost.createAccessibilityNodeInfo().isScrollable());
    mHost.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
    mSource.mReady = false;
    assertFalse(mScroll.scroll(0, 1));
    mSource.mReady = true;
    assertTrue(mScroll.scroll(0, 1));
    mScroll.stop();
    mSource.mLat = -10;
    waitFor(200);
    assertTrue(mRoot.mEvents.isEmpty());
    mHost.setEnabled(false);
    assertFalse(mScroll.scroll(0, 1));
  }

  @Test
  public void screenDeltasAreBoundedWithoutInventingAFiniteScrollPosition()
  {
    mSource.mState = new MapScrollState(0, 1, 1e12, -1e12);
    assertTrue(mScroll.scroll(1, 0));
    waitFor(100);
    int[] event = mRoot.mEvents.get(0);
    assertTrue(event[2] <= 0);
    assertEquals(0, event[0]);
    if (Build.VERSION.SDK_INT >= 28)
    {
      assertEquals(Integer.MAX_VALUE, event[3]);
      assertEquals(Integer.MIN_VALUE, event[4]);
    }
    mScroll.stop();
  }

  private static final class Source implements MapScrollAccessibility.Source
  {
    boolean mReady = true;
    double mLat;
    double mLon;
    double mX;
    double mY;
    int mReads;
    MapScrollState mState;
    @Override
    public boolean isReady()
    {
      return mReady;
    }
    @Override
    public void scroll(double x, double y)
    {
      mX = x;
      mY = y;
    }
    @Override
    public double[] getCenter()
    {
      return new double[] {mLat, mLon};
    }
    @Override
    public MapScrollState getScrollState(double lat, double lon)
    {
      ++mReads;
      return mState != null ? mState : new MapScrollState(mLat, mLon, (mLon - lon) * 10, (lat - mLat) * 10);
    }
  }

  private static final class EventHost extends FrameLayout
  {
    final List<int[]> mEvents = new ArrayList<>();
    EventHost(Context context)
    {
      super(context);
    }
    @Override
    public boolean requestSendAccessibilityEvent(View child, AccessibilityEvent event)
    {
      if (event.getEventType() == AccessibilityEvent.TYPE_VIEW_SCROLLED)
        mEvents.add(new int[] {event.getScrollX(), event.getScrollY(), event.getMaxScrollX(),
                               Build.VERSION.SDK_INT >= 28 ? event.getScrollDeltaX() : 0,
                               Build.VERSION.SDK_INT >= 28 ? event.getScrollDeltaY() : 0});
      return super.requestSendAccessibilityEvent(child, event);
    }
  }
}
