package app.organicmaps.widget;

import android.content.Context;
import android.graphics.Rect;
import android.location.Location;
import android.os.Bundle;
import android.text.TextUtils;
import android.util.SparseArray;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.widget.Button;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.view.AccessibilityDelegateCompat;
import androidx.core.view.ViewCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import androidx.core.view.accessibility.AccessibilityNodeProviderCompat;
import androidx.customview.widget.ExploreByTouchHelper;
import androidx.lifecycle.DefaultLifecycleObserver;
import androidx.lifecycle.Lifecycle;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.R;
import app.organicmaps.sdk.ChoosePositionMode;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.Map;
import app.organicmaps.sdk.MapAccessibilitySnapshot;
import app.organicmaps.sdk.MapAccessibleObject;
import app.organicmaps.sdk.MapController;
import app.organicmaps.sdk.MapRoutePoint;
import app.organicmaps.sdk.MapScrollState;
import app.organicmaps.sdk.routing.RouteMarkType;
import app.organicmaps.sdk.util.StringUtils;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/** Virtual objects over the native surface; ordinary map gestures are handled by MapView. */
public final class MapAccessibilityHelper extends ExploreByTouchHelper implements DefaultLifecycleObserver
{
  private static final MapRoutePoint[] NO_ROUTE_POINTS = new MapRoutePoint[0];
  private static final int OBJECTS_ID = -2;
  private static final int WINDOW_SIZE = 128;
  private static final int[] CARDINAL_DIRECTIONS = {
      R.string.map_north, R.string.map_north_east, R.string.map_east, R.string.map_south_east,
      R.string.map_south, R.string.map_south_west, R.string.map_west, R.string.map_north_west};
  interface Source extends MapScrollAccessibility.Source
  {
    MapRoutePoint[] getPoints();
    boolean select(long id);
    void zoom(boolean in);
    default void updateSnapshot(boolean available) {}
    @Nullable
    default MapAccessibilitySnapshot getSnapshot()
    {
      return null;
    }
    default boolean selectObject(long id)
    {
      return false;
    }
    default boolean openCenter()
    {
      return false;
    }
    default boolean resetCompass()
    {
      return false;
    }
  }

  private final View mHost;
  private final Source mSource;
  private final AccessibilityManager mManager;
  private final MapScrollAccessibility mScrollAccessibility;
  private final HashMap<String, Integer> mIds = new HashMap<>();
  private SparseArray<Node> mNodes = new SparseArray<>();
  private List<Integer> mOrder = new ArrayList<>();
  private MapRoutePoint[] mPoints;
  private final Rect mVisible = new Rect();
  private boolean mNodesInitialized;
  private boolean mHidden;
  private int mWindowStart;
  private AccessibilityNodeProviderCompat mProvider;
  private int mNextId = 1;
  private boolean mStarted;
  @Nullable
  private String mSelectedMark;
  private int mRestoreAttempts;
  @Nullable
  private View mPositionChooser;
  @Nullable
  private String mPendingCenterDescription;
  private boolean mSelecting;
  @Nullable
  private MapAccessibilitySnapshot mSnapshot;
  private final AccessibilityManager.AccessibilityStateChangeListener mStateListener = enabled -> updateMonitoring();
  private final Runnable mRefresh = new Runnable() {
    @Override
    public void run()
    {
      if (!mStarted || !mManager.isEnabled())
        return;
      mSource.updateSnapshot(mHost.getImportantForAccessibility()
                             != View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
      refresh();
      restoreFocus();
      mHost.postDelayed(this, 500);
    }
  };

  public static MapAccessibilityHelper attach(View host, MapController controller, Lifecycle lifecycle)
  {
    MapAccessibilityHelper helper = new MapAccessibilityHelper(host, new Source() {
      @Nullable
      private MapAccessibilitySnapshot mCachedSnapshot;
      private MapRoutePoint[] mCachedPoints = NO_ROUTE_POINTS;
      @Override
      public boolean isReady()
      {
        return controller.isRenderingActive();
      }

      @Override
      public MapRoutePoint[] getPoints()
      {
        return isReady() && ChoosePositionMode.get() == ChoosePositionMode.None ? mCachedPoints : NO_ROUTE_POINTS;
      }

      @Override
      public boolean select(long id)
      {
        return isReady() && ChoosePositionMode.get() == ChoosePositionMode.None && Map.selectRoutePoint(id);
      }
      @Override
      public void scroll(double x, double y)
      {
        Map.onScroll(x, y);
      }
      @Override
      public void zoom(boolean in)
      {
        if (in)
          Map.zoomIn();
        else
          Map.zoomOut();
      }
      @Override
      public double[] getCenter()
      {
        return Framework.nativeGetScreenRectCenter();
      }
      @Override
      public MapScrollState getScrollState(double lat, double lon)
      {
        return isReady() ? Map.getAccessibilityScrollState(lat, lon) : null;
      }
      @Override
      public void updateSnapshot(boolean available)
      {
        boolean ready = available && isReady() && ChoosePositionMode.get() == ChoosePositionMode.None;
        mCachedSnapshot = ready ? Map.getAccessibilitySnapshot() : null;
        mCachedPoints = ready ? Map.getVisibleRoutePoints() : NO_ROUTE_POINTS;
      }
      @Override
      public MapAccessibilitySnapshot getSnapshot()
      {
        if (!isReady() || ChoosePositionMode.get() != ChoosePositionMode.None)
        {
          mCachedSnapshot = null;
          return null;
        }
        // Accessibility queries must not wait for feature enumeration or geometry projection.
        return mCachedSnapshot;
      }
      @Override
      public boolean selectObject(long id)
      {
        return isReady() && ChoosePositionMode.get() == ChoosePositionMode.None && Map.selectAccessibleMapObject(id);
      }
      @Override
      public boolean openCenter()
      {
        return isReady() && ChoosePositionMode.get() == ChoosePositionMode.None && Map.openAccessibleMapCenter();
      }
      @Override
      public boolean resetCompass()
      {
        return isReady() && Map.resetAccessibleCompass();
      }
    });
    lifecycle.addObserver(helper);
    return helper;
  }

  MapAccessibilityHelper(View host, Source source)
  {
    super(host);
    mHost = host;
    mSource = source;
    mManager = (AccessibilityManager) host.getContext().getSystemService(Context.ACCESSIBILITY_SERVICE);
    mScrollAccessibility = new MapScrollAccessibility(host, source);
    ViewCompat.setAccessibilityDelegate(host, this);
    host.setContentDescription(host.getResources().getString(R.string.map_accessibility_label));
    host.setOnKeyListener((v, code, event) -> {
      if (event.getAction() == KeyEvent.ACTION_DOWN && code == KeyEvent.KEYCODE_TAB && isWindowed())
      {
        int index = mOrder.indexOf(getKeyboardFocusedVirtualViewId());
        int direction = event.isShiftPressed() ? -1 : 1;
        if ((direction > 0 && index == windowEnd() - 1) || (direction < 0 && index == mWindowStart))
        {
          int next = index + direction;
          if (next >= 0 && next < mOrder.size())
          {
            expose(mOrder.get(next));
            return requestKeyboardFocusForVirtualView(mOrder.get(next));
          }
        }
      }
      return dispatchKeyEvent(event);
    });
    if (host instanceof AccessibleMapView mapView)
      mapView.setAccessibilityHelper(this);
    else
      host.setOnHoverListener((v, event) -> dispatchHoverEvent(event));
    ViewCompat.addAccessibilityAction(host, host.getContext().getString(R.string.map_open_center),
                                      (v, args) -> v.isEnabled() && mSource.isReady() && mSource.openCenter());
    addPanAction(R.string.map_pan_left, -1, 0);
    addPanAction(R.string.map_pan_right, 1, 0);
    addPanAction(R.string.map_pan_up, 0, -1);
    addPanAction(R.string.map_pan_down, 0, 1);
    ViewCompat.addAccessibilityAction(host, host.getContext().getString(R.string.zoom_in), (v, args) -> zoom(true));
    ViewCompat.addAccessibilityAction(host, host.getContext().getString(R.string.zoom_out), (v, args) -> zoom(false));
    ViewCompat.addAccessibilityAction(host, host.getContext().getString(R.string.map_read_center),
                                      (v, args) -> readCenter(v));
    ViewCompat.addAccessibilityAction(host, host.getContext().getString(R.string.map_read_orientation),
                                      (v, args) -> readMapState(false));
    ViewCompat.addAccessibilityAction(host, host.getContext().getString(R.string.map_read_scale),
                                      (v, args) -> readMapState(true));
    ViewCompat.addAccessibilityAction(host, host.getContext().getString(R.string.map_reset_compass),
                                      (v, args) -> v.isEnabled() && mSource.resetCompass());
  }

  @SuppressWarnings("deprecation") // Explicit request, never a sensor update.
  private boolean readMapState(boolean scale)
  {
    if (!mHost.isEnabled() || !mSource.isReady()
        || mHost.getImportantForAccessibility() == View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS)
      return false;
    mSource.updateSnapshot(true);
    MapAccessibilitySnapshot snapshot = mSource.getSnapshot();
    if (snapshot == null || !Double.isFinite(snapshot.mBearing))
      return false;
    if (scale && TextUtils.isEmpty(snapshot.mRuler))
    {
      mHost.announceForAccessibility(mHost.getContext().getString(R.string.map_scale_unavailable));
      return true;
    }
    mHost.announceForAccessibility(
        scale ? mHost.getContext().getString(R.string.map_scale_value, snapshot.mRuler)
              : mHost.getContext().getString(R.string.map_orientation_value, Math.round(snapshot.mBearing) % 360));
    return true;
  }

  private void addPanAction(int label, int x, int y)
  {
    ViewCompat.addAccessibilityAction(mHost, mHost.getContext().getString(label),
                                      (view, args) -> mScrollAccessibility.scroll(x, y));
  }

  void onMapTouch(MotionEvent event)
  {
    mScrollAccessibility.onTouch(event);
  }

  @Override
  protected void onPopulateNodeForHost(@NonNull AccessibilityNodeInfoCompat info)
  {
    super.onPopulateNodeForHost(info);
    mScrollAccessibility.populateNode(info);
  }

  @Override
  public AccessibilityNodeProviderCompat getAccessibilityNodeProvider(View host)
  {
    if (mProvider == null)
    {
      AccessibilityNodeProviderCompat delegate = super.getAccessibilityNodeProvider(host);
      mProvider = new AccessibilityNodeProviderCompat() {
        @Override
        public AccessibilityNodeInfoCompat createAccessibilityNodeInfo(int id)
        {
          refresh();
          if (!isExposed(id) || (id == OBJECTS_ID && !isWindowed()))
            return null;
          if (id != HOST_ID || !isWindowed())
            return delegate.createAccessibilityNodeInfo(id);
          AccessibilityNodeInfoCompat info = AccessibilityNodeInfoCompat.obtain(mHost);
          ViewCompat.onInitializeAccessibilityNodeInfo(mHost, info);
          info.addChild(mHost, OBJECTS_ID);
          return info;
        }
        @Override
        public boolean performAction(int id, int action, Bundle arguments)
        {
          if (action == AccessibilityNodeInfoCompat.ACTION_CLICK
              || action == AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS
              || action == AccessibilityNodeInfoCompat.ACTION_FOCUS)
          {
            refresh();
            if (!isExposed(id))
              return false;
          }
          return delegate.performAction(id, action, arguments);
        }
        @Override
        public AccessibilityNodeInfoCompat findFocus(int focus)
        {
          return delegate.findFocus(focus);
        }
      };
    }
    return mProvider;
  }

  private boolean isWindowed()
  {
    return mOrder.size() > WINDOW_SIZE;
  }

  private int windowEnd()
  {
    return Math.min(mOrder.size(), mWindowStart + WINDOW_SIZE);
  }

  private boolean isExposed(int id)
  {
    if (!isWindowed() || id == HOST_ID || id == OBJECTS_ID)
      return true;
    int index = mOrder.indexOf(id);
    return index >= mWindowStart && index < windowEnd();
  }

  private void expose(int id)
  {
    int index = mOrder.indexOf(id);
    if (index >= 0 && isWindowed() && (index < mWindowStart || index >= windowEnd()))
    {
      int focused = getAccessibilityFocusedVirtualViewId();
      if (focused != INVALID_ID && focused != id)
        super.getAccessibilityNodeProvider(mHost).performAction(
            focused, AccessibilityNodeInfoCompat.ACTION_CLEAR_ACCESSIBILITY_FOCUS, null);
      int keyboardFocused = getKeyboardFocusedVirtualViewId();
      if (keyboardFocused != INVALID_ID && keyboardFocused != id)
        clearKeyboardFocusForVirtualView(keyboardFocused);
      mWindowStart = index / WINDOW_SIZE * WINDOW_SIZE;
      invalidateRoot();
    }
  }

  private boolean scrollObjects(boolean forward)
  {
    if (!mHost.isEnabled() || !isWindowed())
      return false;
    int start = mWindowStart + (forward ? WINDOW_SIZE : -WINDOW_SIZE);
    if (start < 0 || start >= mOrder.size())
      return false;
    int focused = getAccessibilityFocusedVirtualViewId();
    if (focused != INVALID_ID)
      getAccessibilityNodeProvider(mHost).performAction(
          focused, AccessibilityNodeInfoCompat.ACTION_CLEAR_ACCESSIBILITY_FOCUS, null);
    int keyboardFocused = getKeyboardFocusedVirtualViewId();
    if (keyboardFocused != INVALID_ID)
      clearKeyboardFocusForVirtualView(keyboardFocused);
    mWindowStart = start;
    invalidateRoot();
    AccessibilityEvent event = AccessibilityEvent.obtain(AccessibilityEvent.TYPE_VIEW_SCROLLED);
    event.setPackageName(mHost.getContext().getPackageName());
    event.setClassName(android.widget.ListView.class.getName());
    event.setSource(mHost, OBJECTS_ID);
    event.setScrollable(true);
    event.setFromIndex(mWindowStart);
    event.setToIndex(windowEnd() - 1);
    event.setItemCount(mOrder.size());
    if (mHost.getParent() != null)
      mHost.getParent().requestSendAccessibilityEvent(mHost, event);
    return true;
  }

  private boolean zoom(boolean in)
  {
    if (!mHost.isEnabled() || !mSource.isReady())
      return false;
    mSource.zoom(in);
    return true;
  }

  @Nullable
  private String centerDescription()
  {
    if (!mSource.isReady())
      return null;
    double[] center = mSource.getCenter();
    return center == null ? null : mHost.getContext().getString(R.string.map_point_coordinates, center[0], center[1]);
  }

  @SuppressWarnings("deprecation") // Explicit user request, never a GPS or compass update.
  private boolean readCenter(View view)
  {
    if (!view.isEnabled())
      return false;
    String description = centerDescription();
    if (description == null)
      return false;
    view.announceForAccessibility(description);
    return true;
  }

  public void attachPositionChooser(View done)
  {
    mPositionChooser = done;
    ViewCompat.setAccessibilityDelegate(done, new AccessibilityDelegateCompat() {
      @Override
      public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfoCompat info)
      {
        super.onInitializeAccessibilityNodeInfo(host, info);
        info.setClassName(Button.class.getName());
        info.setStateDescription(centerDescription());
      }
    });
    ViewCompat.addAccessibilityAction(done, done.getContext().getString(R.string.map_read_center),
                                      (v, args) -> readCenter(v));
  }

  public void onPlacePageActiveChanged(boolean active)
  {
    mRestoreAttempts = active ? 0 : (mSelectedMark == null ? 0 : 4);
    // A different card must not return focus to the previously selected route mark.
    if (active && !mSelecting)
      mSelectedMark = null;
  }

  private void restoreFocus()
  {
    if (mRestoreAttempts == 0 || mSelectedMark == null)
      return;
    --mRestoreAttempts;
    if (getAccessibilityFocusedVirtualViewId() != INVALID_ID
        || mHost.getImportantForAccessibility() == View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS
        || hasOtherAccessibilityFocus(mHost.getRootView()))
    {
      mRestoreAttempts = 0;
      return;
    }
    Integer id = mIds.get(mSelectedMark);
    if (id != null && mNodes.get(id) != null)
    {
      expose(id);
      if (getAccessibilityNodeProvider(mHost).performAction(id, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS,
                                                            null))
        mRestoreAttempts = 0;
    }
  }

  private boolean hasOtherAccessibilityFocus(View view)
  {
    if (view != mHost && view.isAccessibilityFocused())
      return true;
    if (view instanceof ViewGroup group)
      for (int i = 0; i < group.getChildCount(); ++i)
        if (hasOtherAccessibilityFocus(group.getChildAt(i)))
          return true;
    return false;
  }

  @Override
  public void onStart(@NonNull LifecycleOwner owner)
  {
    mStarted = true;
    mManager.addAccessibilityStateChangeListener(mStateListener);
    updateMonitoring();
  }

  @Override
  public void onStop(@NonNull LifecycleOwner owner)
  {
    mScrollAccessibility.stop();
    mStarted = false;
    mRestoreAttempts = 0;
    mSelectedMark = null;
    mManager.removeAccessibilityStateChangeListener(mStateListener);
    mHost.removeCallbacks(mRefresh);
  }

  private void updateMonitoring()
  {
    mHost.removeCallbacks(mRefresh);
    if (mStarted && mManager.isEnabled())
      mHost.post(mRefresh);
  }

  void refresh()
  {
    if (mPositionChooser != null && mPositionChooser.isShown())
    {
      String center = centerDescription();
      if (java.util.Objects.equals(center, mPendingCenterDescription))
        ViewCompat.setStateDescription(mPositionChooser, center);
      mPendingCenterDescription = center;
    }
    else
      mPendingCenterDescription = null;
    MapAccessibilitySnapshot previous = mSnapshot;
    boolean hidden = mHost.getImportantForAccessibility() == View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS;
    if (hidden)
      mSource.updateSnapshot(false);
    mSnapshot = hidden ? null : mSource.getSnapshot();
    if (mSnapshot != null && !Double.isFinite(mSnapshot.mBearing))
      mSnapshot = null;
    MapRoutePoint[] points = hidden ? null : mSource.getPoints();
    Rect visible = new Rect();
    boolean visibleHost = !hidden && mHost.getLocalVisibleRect(visible);
    // TalkBack asks for the host repeatedly while traversing its children. Reuse the same node table.
    if (mNodesInitialized && previous == mSnapshot && mPoints == points && mVisible.equals(visible)
        && mHidden == hidden)
      return;
    mNodesInitialized = true;
    mPoints = points;
    mVisible.set(visible);
    mHidden = hidden;
    boolean referenceChanged =
        previous != null && mSnapshot != null
        && (previous.mReferenceLat != mSnapshot.mReferenceLat || previous.mReferenceLon != mSnapshot.mReferenceLon
            || previous.mUserReference != mSnapshot.mUserReference);
    SparseArray<Node> nodes = new SparseArray<>();
    List<Integer> order = new ArrayList<>();
    Set<String> marks = new HashSet<>();
    boolean changed = false;
    List<Integer> moved = new ArrayList<>();
    if (visibleHost)
    {
      int size = Math.round(48 * mHost.getResources().getDisplayMetrics().density);
      for (MapRoutePoint point : points)
      {
        int x = Math.round(point.mX);
        int y = Math.round(point.mY);
        int left = x - size / 2;
        int top = point.mType == RouteMarkType.Finish ? y - size : y - size / 2;
        Rect bounds = new Rect(left, top, left + size, top + size);
        if (!bounds.intersect(visible))
          continue;
        String key = "r:" + point.mId;
        marks.add(key);
        Integer id = mIds.get(key);
        if (id == null)
        {
          id = mNextId++;
          mIds.put(key, id);
        }
        Node node = new Node(point, bounds);
        Node old = mNodes.get(id);
        // Position updates must not interrupt speech or replace accessibility focus.
        changed |= old == null || !old.mPoint.mTitle.equals(point.mTitle) || old.mPoint.mType != point.mType
                || old.mPoint.mIntermediateIndex != point.mIntermediateIndex;
        if (old != null
            && (!old.mBounds.equals(bounds) || old.mPoint.mLat != point.mLat || old.mPoint.mLon != point.mLon
                || (referenceChanged && getAccessibilityFocusedVirtualViewId() == id)))
          moved.add(id);
        nodes.put(id, node);
        order.add(id);
      }
      if (mSnapshot != null)
      {
        for (MapAccessibleObject object : mSnapshot.mObjects)
        {
          Rect bounds = new Rect((int) Math.floor(object.mLeft), (int) Math.floor(object.mTop),
                                 (int) Math.ceil(object.mRight), (int) Math.ceil(object.mBottom));
          Rect hitBounds = new Rect(bounds);
          int dx = Math.max(0, size - bounds.width());
          int dy = Math.max(0, size - bounds.height());
          bounds.left -= dx / 2;
          bounds.right += dx - dx / 2;
          bounds.top -= dy / 2;
          bounds.bottom += dy - dy / 2;
          if (!bounds.intersect(visible) || bounds.isEmpty())
            continue;
          String key = "o:" + object.mId;
          marks.add(key);
          Integer id = mIds.get(key);
          if (id == null)
          {
            id = mNextId++;
            mIds.put(key, id);
          }
          Node old = mNodes.get(id);
          Node node = new Node(object, bounds, hitBounds);
          changed |= old == null || old.mObject == null || !old.mObject.mTitle.equals(object.mTitle)
                  || !old.mObject.mCategory.equals(object.mCategory) || old.mObject.mSelected != object.mSelected
                  || old.mObject.mKind != object.mKind;
          if (old != null
              && (!old.mBounds.equals(bounds) || old.mObject.mLat != object.mLat || old.mObject.mLon != object.mLon
                  || (referenceChanged && getAccessibilityFocusedVirtualViewId() == id)))
            moved.add(id);
          nodes.put(id, node);
          order.add(id);
        }
      }
    }
    int focused = getAccessibilityFocusedVirtualViewId();
    if (focused != INVALID_ID && nodes.get(focused) == null)
      getAccessibilityNodeProvider(mHost).performAction(
          focused, AccessibilityNodeInfoCompat.ACTION_CLEAR_ACCESSIBILITY_FOCUS, null);
    int keyboardFocused = getKeyboardFocusedVirtualViewId();
    if (keyboardFocused != INVALID_ID && nodes.get(keyboardFocused) == null)
      clearKeyboardFocusForVirtualView(keyboardFocused);
    changed |= !mOrder.equals(order);
    // The card can temporarily hide its object. Retain that one virtual identity for focus restoration.
    if (mSelectedMark != null)
      marks.add(mSelectedMark);
    mIds.keySet().retainAll(marks);
    mNodes = nodes;
    mOrder = order;
    mWindowStart = isWindowed() ? Math.min(mWindowStart, (mOrder.size() - 1) / WINDOW_SIZE * WINDOW_SIZE) : 0;
    if (focused != INVALID_ID)
      expose(focused);
    // Following the location can move every object at once. Invalidate the subtree once, not once per object.
    if (changed || moved.size() > 1)
      invalidateRoot();
    else
      for (int id : moved)
        invalidateVirtualView(id, AccessibilityEvent.CONTENT_CHANGE_TYPE_UNDEFINED);
  }

  @Override
  protected int getVirtualViewAt(float x, float y)
  {
    refresh();
    int nearest = INVALID_ID;
    int bestRank = Integer.MAX_VALUE;
    double distance = Double.MAX_VALUE;
    for (int id : mOrder)
    {
      Node node = mNodes.get(id);
      if (!node.mBounds.contains((int) x, (int) y))
        continue;
      double dx = x - node.mBounds.exactCenterX();
      double dy = y - node.mBounds.exactCenterY();
      double candidate = dx * dx + dy * dy;
      // Prefer symbols to geometry, and buildings to the surrounding areas.
      int rank = node.mObject == null ? 0 : switch (node.mObject.mKind)
      {
        case MapAccessibleObject.LINE -> 2;
        case MapAccessibleObject.BUILDING -> 4;
        case MapAccessibleObject.AREA -> 6;
        default -> 0;
      };
      rank += node.mHitBounds.contains((int) x, (int) y) ? 0 : 1;
      if (rank < bestRank || (rank == bestRank && candidate < distance))
      {
        nearest = id;
        bestRank = rank;
        distance = candidate;
      }
    }
    expose(nearest);
    return nearest;
  }

  @Override
  protected void getVisibleVirtualViews(List<Integer> ids)
  {
    refresh();
    ids.addAll(mOrder.subList(mWindowStart, windowEnd()));
  }

  @Override
  protected void onPopulateNodeForVirtualView(int id, @NonNull AccessibilityNodeInfoCompat info)
  {
    if (id == OBJECTS_ID)
    {
      info.setContentDescription(mHost.getContentDescription());
      info.setBoundsInParent(new Rect(0, 0, mHost.getWidth(), mHost.getHeight()));
      info.setClassName(android.widget.ListView.class.getName());
      info.setFocusable(false);
      info.setEnabled(mHost.isEnabled());
      info.setScrollable(mHost.isEnabled());
      info.setCollectionInfo(AccessibilityNodeInfoCompat.CollectionInfoCompat.obtain(mOrder.size(), 1, false));
      for (int i = mWindowStart; i < windowEnd(); ++i)
        info.addChild(mHost, mOrder.get(i));
      if (mHost.isEnabled() && mWindowStart > 0)
        info.addAction(AccessibilityNodeInfoCompat.ACTION_SCROLL_BACKWARD);
      if (mHost.isEnabled() && windowEnd() < mOrder.size())
        info.addAction(AccessibilityNodeInfoCompat.ACTION_SCROLL_FORWARD);
      return;
    }
    Node node = mNodes.get(id);
    if (node == null)
    {
      info.setContentDescription(mHost.getContentDescription());
      info.setBoundsInParent(new Rect(-2, -2, -1, -1));
      info.setEnabled(false);
      info.setFocusable(false);
      return;
    }
    if (isWindowed())
    {
      info.setParent(mHost, OBJECTS_ID);
      int index = mOrder.indexOf(id);
      info.setCollectionItemInfo(AccessibilityNodeInfoCompat.CollectionItemInfoCompat.obtain(index, 1, 0, 1, false));
      int[] origin = new int[2];
      mHost.getLocationOnScreen(origin);
      Rect screenBounds = new Rect(node.mBounds);
      screenBounds.offset(origin[0] - mHost.getScrollX(), origin[1] - mHost.getScrollY());
      info.setBoundsInScreen(screenBounds);
    }
    if (node.mObject != null)
    {
      MapAccessibleObject object = node.mObject;
      int role = switch (object.mKind)
      {
        case MapAccessibleObject.BOOKMARK -> R.string.map_saved_bookmark;
        case MapAccessibleObject.TRACK -> R.string.map_saved_track;
        case MapAccessibleObject.ALTERNATIVE -> R.string.map_alternative_route;
        case MapAccessibleObject.SEARCH_RESULT -> R.string.map_search_result;
        case MapAccessibleObject.MY_POSITION -> app.organicmaps.sdk.R.string.core_my_position;
        default -> R.string.map_feature;
      };
      String label = mHost.getContext().getString(role);
      if (!TextUtils.isEmpty(object.mTitle))
        label += ": " + object.mTitle;
      if (!TextUtils.isEmpty(object.mCategory) && !object.mCategory.equals(object.mTitle))
        label += ". " + object.mCategory;
      info.setContentDescription(label + ". " + locationDescription(object.mLat, object.mLon));
      info.setBoundsInParent(node.mBounds);
      info.setClassName(Button.class.getName());
      if (object.mKind == MapAccessibleObject.ALTERNATIVE)
      {
        info.setClassName(android.widget.RadioButton.class.getName());
        info.setCheckable(true);
        info.setChecked(object.mSelected);
      }
      info.setSelected(object.mKind != MapAccessibleObject.ALTERNATIVE && object.mSelected);
      info.setEnabled(mHost.isEnabled());
      info.setClickable(mHost.isEnabled());
      if (mHost.isEnabled())
        info.addAction(AccessibilityNodeInfoCompat.ACTION_CLICK);
      return;
    }
    MapRoutePoint point = node.mPoint;
    String role = switch (point.mType)
    {
      case Start -> mHost.getContext().getString(R.string.map_route_start);
      case Intermediate -> mHost.getContext().getString(R.string.map_route_stop, point.mIntermediateIndex + 1);
      case Finish -> mHost.getContext().getString(R.string.map_route_finish);
    };
    String label = TextUtils.isEmpty(point.mTitle) ? role : role + ": " + point.mTitle;
    info.setContentDescription(label + ". " + locationDescription(point.mLat, point.mLon));
    info.setBoundsInParent(node.mBounds);
    info.setClassName(Button.class.getName());
    info.setEnabled(mHost.isEnabled());
    info.setClickable(mHost.isEnabled());
    if (mHost.isEnabled())
      info.addAction(AccessibilityNodeInfoCompat.ACTION_CLICK);
  }

  @Override
  protected boolean onPerformActionForVirtualView(int id, int action, @Nullable Bundle arguments)
  {
    if (id == OBJECTS_ID)
    {
      if (action == AccessibilityNodeInfoCompat.ACTION_SCROLL_FORWARD)
        return scrollObjects(true);
      if (action == AccessibilityNodeInfoCompat.ACTION_SCROLL_BACKWARD)
        return scrollObjects(false);
      return false;
    }
    if (action != AccessibilityNodeInfoCompat.ACTION_CLICK || !mHost.isEnabled())
      return false;
    refresh();
    if (!isExposed(id))
      return false;
    Node node = mNodes.get(id);
    if (node == null)
      return false;
    mSelecting = true;
    boolean selected;
    try
    {
      selected = node.mObject == null ? mSource.select(node.mPoint.mId) : mSource.selectObject(node.mObject.mId);
    }
    finally
    {
      mSelecting = false;
    }
    if (!selected)
      return false;
    mSelectedMark = node.mObject == null ? "r:" + node.mPoint.mId : "o:" + node.mObject.mId;
    sendEventForVirtualView(id, AccessibilityEvent.TYPE_VIEW_CLICKED);
    return true;
  }

  private static final class Node
  {
    @Nullable
    final MapAccessibleObject mObject;
    @Nullable
    final MapRoutePoint mPoint;
    final Rect mBounds;
    final Rect mHitBounds;

    Node(MapRoutePoint point, Rect bounds)
    {
      mPoint = point;
      mObject = null;
      mBounds = bounds;
      mHitBounds = bounds;
    }

    Node(MapAccessibleObject object, Rect bounds, Rect hitBounds)
    {
      mPoint = null;
      mObject = object;
      mBounds = bounds;
      mHitBounds = hitBounds;
    }
  }

  private String locationDescription(double lat, double lon)
  {
    String coordinates = mHost.getContext().getString(R.string.map_point_coordinates, lat, lon);
    if (mSnapshot == null)
      return coordinates;
    float[] distance = new float[2];
    Location.distanceBetween(mSnapshot.mReferenceLat, mSnapshot.mReferenceLon, lat, lon, distance);
    if (distance[0] < 1)
    {
      int label = mSnapshot.mUserReference ? R.string.map_at_user_location : R.string.map_at_center;
      return mHost.getContext().getString(label) + ". " + coordinates;
    }
    int direction = (Math.round((distance[1] + 360) / 45) % 8);
    String relative = mHost.getContext().getString(
        mSnapshot.mUserReference ? R.string.map_relative_to_user : R.string.map_relative_to_center,
        StringUtils.nativeFormatDistance(distance[0]).toString(mHost.getContext()),
        mHost.getContext().getString(CARDINAL_DIRECTIONS[direction]));
    return relative + ". " + coordinates;
  }
}
