package app.organicmaps.widget;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;

import android.app.Activity;
import android.app.Application;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.Resources;
import android.graphics.Rect;
import android.os.Looper;
import android.view.KeyEvent;
import android.view.View;
import android.view.accessibility.AccessibilityEvent;
import android.view.accessibility.AccessibilityManager;
import android.widget.FrameLayout;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import androidx.core.view.accessibility.AccessibilityNodeProviderCompat;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.R;
import app.organicmaps.sdk.MapAccessibilitySnapshot;
import app.organicmaps.sdk.MapAccessibleObject;
import app.organicmaps.sdk.MapRoutePoint;
import app.organicmaps.sdk.util.Distance;
import app.organicmaps.sdk.util.StringUtils;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.TimeUnit;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = {23, 35}, qualifiers = "w600dp-h700dp-mdpi",
        shadows = MapAccessibilityHelperTest.Formatting.class)
public class MapAccessibilityHelperTest
{
  private View mHost;
  private EventHost mParent;
  private MapAccessibilityHelper mHelper;
  private final Source mSource = new Source();

  @Before
  public void setUp()
  {
    Activity activity = Robolectric.buildActivity(Activity.class).setup().get();
    Resources original = activity.getResources();
    Resources resources =
        new Resources(original.getAssets(), original.getDisplayMetrics(), original.getConfiguration()) {
          @Override
          public String getString(int id)
          {
            if (id == R.string.map_accessibility_label)
              return "Map";
            if (id == R.string.map_route_start)
              return "Start of route";
            if (id == R.string.map_route_finish)
              return "End of route";
            if (id == R.string.map_pan_left)
              return "Look left on the map";
            if (id == R.string.map_pan_right)
              return "Look right on the map";
            if (id == R.string.map_pan_up)
              return "Look above on the map";
            if (id == R.string.map_pan_down)
              return "Look below on the map";
            if (id == R.string.map_open_center)
              return "Open point at map center";
            if (id == R.string.map_read_center)
              return "Read map center coordinates";
            if (id == R.string.direction_relative)
              return "Direction to the selected place";
            if (id == R.string.direction_read_relative)
              return "Read direction relative to the phone";
            if (id == R.string.direction_unavailable)
              return "Direction unavailable";
            if (id == R.string.direction_relative_degrees)
              return "%d degrees clockwise from the top of the phone";
            if (id == R.string.zoom_in)
              return "Zoom in";
            if (id == R.string.zoom_out)
              return "Zoom out";
            return super.getString(id);
          }

          @Override
          public String getString(int id, Object... arguments)
          {
            if (id == R.string.map_route_stop)
              return String.format(Locale.US, "Intermediate point %d", arguments);
            if (id == R.string.map_point_coordinates)
              return String.format(Locale.US, "Latitude %1$.5f, longitude %2$.5f", arguments);
            if (id == R.string.direction_relative_degrees)
              return String.format(Locale.US, "%d degrees clockwise from the top of the phone", arguments);
            return super.getString(id, arguments);
          }
        };
    Context context = new ContextWrapper(activity) {
      @Override
      public Resources getResources()
      {
        return resources;
      }
    };
    AccessibilityManager manager = (AccessibilityManager) context.getSystemService(Context.ACCESSIBILITY_SERVICE);
    Shadows.shadowOf(manager).setEnabled(true);
    Shadows.shadowOf(manager).setTouchExplorationEnabled(true);
    mParent = new EventHost(context);
    mHost = new View(context);
    mParent.addView(mHost, new FrameLayout.LayoutParams(600, 600));
    activity.setContentView(mParent);
    mParent.measure(View.MeasureSpec.makeMeasureSpec(600, View.MeasureSpec.EXACTLY),
                    View.MeasureSpec.makeMeasureSpec(600, View.MeasureSpec.EXACTLY));
    mParent.layout(0, 0, 600, 600);
    Rect visible = new Rect();
    assertTrue(mHost.getLocalVisibleRect(visible));
    assertEquals(new Rect(0, 0, 600, 600), visible);
    mHelper = new MapAccessibilityHelper(mHost, mSource);
  }

  private static MapRoutePoint point(long id, String title, int type, int index, float x, float y)
  {
    return new MapRoutePoint(id, title, type, index, x, y, 55.75, 37.61);
  }

  private List<Integer> ids()
  {
    List<Integer> result = new ArrayList<>();
    mHelper.getVisibleVirtualViews(result);
    return result;
  }

  private AccessibilityNodeProviderCompat provider()
  {
    return mHelper.getAccessibilityNodeProvider(mHost);
  }

  @Test
  public void routeMarksExposeRoleTitleCoordinatesAndButtonAction()
  {
    mSource.mPoints = new MapRoutePoint[] {point(100, "Station", 0, 0, 100, 100), point(200, "", 1, 2, 300, 300),
                                           point(300, "Park", 2, 0, 500, 500)};
    List<Integer> ids = ids();
    assertEquals(3, ids.size());
    AccessibilityNodeInfoCompat start = provider().createAccessibilityNodeInfo(ids.get(0));
    assertEquals("Start of route: Station. Latitude 55.75000, longitude 37.61000", start.getContentDescription());
    assertEquals("android.widget.Button", start.getClassName());
    assertTrue(start.isClickable());
    assertTrue(provider()
                   .createAccessibilityNodeInfo(ids.get(1))
                   .getContentDescription()
                   .toString()
                   .startsWith("Intermediate point 3."));
    Rect bounds = new Rect();
    provider().createAccessibilityNodeInfo(ids.get(2)).getBoundsInParent(bounds);
    assertEquals(new Rect(476, 452, 524, 500), bounds);
  }

  @Test
  public void overlappingMarksRemainIndependentlySelectableById()
  {
    mSource.mPoints = new MapRoutePoint[] {point(100, "First", 0, 0, 200, 200), point(200, "Second", 1, 0, 200, 200)};
    List<Integer> ids = ids();
    assertEquals(2, ids.size());
    assertTrue(provider().performAction(ids.get(1), AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertEquals(200, mSource.mSelected);
    assertEquals((int) ids.get(0), mHelper.getVirtualViewAt(200, 200));
  }

  @Test
  public void positionUpdatesInvalidateTheNodeAndPreserveIdsAndFocus()
  {
    mSource.mPoints = new MapRoutePoint[] {point(100, "Start", 0, 0, 200, 200)};
    int id = ids().get(0);
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    mParent.mChanges = 0;
    mSource.mPoints = new MapRoutePoint[] {point(100, "Start", 0, 0, 250, 260)};
    assertEquals(id, (int) ids().get(0));
    assertEquals(id, mHelper.getAccessibilityFocusedVirtualViewId());
    assertEquals(1, mParent.mChanges);
    ids();
    assertEquals(1, mParent.mChanges);
    Rect bounds = new Rect();
    provider().createAccessibilityNodeInfo(id).getBoundsInParent(bounds);
    assertEquals(new Rect(226, 236, 274, 284), bounds);
  }

  @Test
  public void coordinateChangesRefreshTheCachedLabelWithoutMovingFocus()
  {
    mSource.mPoints = new MapRoutePoint[] {point(100, "Start", 0, 0, 200, 200)};
    int id = ids().get(0);
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    mParent.mChanges = 0;
    mSource.mPoints = new MapRoutePoint[] {new MapRoutePoint(100, "Start", 0, 0, 200, 200, 56.0, 38.0)};
    ids();
    assertEquals(1, mParent.mChanges);
    assertEquals(id, mHelper.getAccessibilityFocusedVirtualViewId());
    assertTrue(provider().createAccessibilityNodeInfo(id).getContentDescription().toString().contains("56"));
    ids();
    assertEquals(1, mParent.mChanges);
  }

  @Test
  public void removedAndOffscreenMarksCannotBeActivated()
  {
    mSource.mPoints = new MapRoutePoint[] {point(100, "Start", 0, 0, 200, 200)};
    int id = ids().get(0);
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    mSource.mPoints = new MapRoutePoint[] {point(200, "Outside", 1, 0, 900, 900)};
    assertFalse(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertTrue(ids().isEmpty());
    assertEquals(MapAccessibilityHelper.INVALID_ID, mHelper.getAccessibilityFocusedVirtualViewId());
    assertEquals(-1, mSource.mSelected);
  }

  @Test
  public void disabledHostAndStaleNativeSelectionRejectClicks()
  {
    mSource.mPoints = new MapRoutePoint[] {point(100, "Start", 0, 0, 200, 200)};
    int id = ids().get(0);
    mHost.setEnabled(false);
    assertFalse(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertFalse(provider().createAccessibilityNodeInfo(id).isEnabled());
    assertEquals(-1, mSource.mSelected);
    mHost.setEnabled(true);
    mSource.mCanSelect = false;
    assertFalse(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_CLICK, null));
  }

  @Test
  public void keyboardCanActivateFocusedRouteMark()
  {
    mSource.mPoints = new MapRoutePoint[] {point(100, "Start", 0, 0, 200, 200)};
    int id = ids().get(0);
    assertTrue(mHelper.requestKeyboardFocusForVirtualView(id));
    assertTrue(mHelper.dispatchKeyEvent(new KeyEvent(KeyEvent.ACTION_DOWN, KeyEvent.KEYCODE_ENTER)));
    assertEquals(100, mSource.mSelected);
  }

  @Test
  public void fractionalDensityDoesNotShrinkTheTouchTarget()
  {
    float density = mHost.getResources().getDisplayMetrics().density;
    try
    {
      mHost.getResources().getDisplayMetrics().density = 1.15f;
      mSource.mPoints = new MapRoutePoint[] {point(100, "Start", 0, 0, 200, 200)};
      int id = ids().get(0);
      Rect bounds = new Rect();
      provider().createAccessibilityNodeInfo(id).getBoundsInParent(bounds);
      assertEquals(55, bounds.width());
      assertEquals(55, bounds.height());
    }
    finally
    {
      mHost.getResources().getDisplayMetrics().density = density;
    }
  }

  @Test
  public void monitoringStopsWithTheHostLifecycle()
  {
    LifecycleOwner owner = mock(LifecycleOwner.class);
    mHelper.onStart(owner);
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(1100, TimeUnit.MILLISECONDS);
    assertTrue(mSource.mReads >= 2);
    mHelper.onStop(owner);
    int reads = mSource.mReads;
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(1100, TimeUnit.MILLISECONDS);
    assertEquals(reads, mSource.mReads);
  }

  private boolean action(View host, String label)
  {
    AccessibilityNodeInfoCompat info =
        androidx.core.view.ViewCompat.getAccessibilityDelegate(host).getAccessibilityNodeProvider(host) == null
            ? AccessibilityNodeInfoCompat.wrap(host.createAccessibilityNodeInfo())
            : provider().createAccessibilityNodeInfo(-1);
    for (AccessibilityNodeInfoCompat.AccessibilityActionCompat action : info.getActionList())
      if (label.equals(action.getLabel()))
        return host.performAccessibilityAction(action.getId(), null);
    throw new AssertionError("Missing action: " + label);
  }

  @Test
  public void mapActionsUseVisibleViewportAndRejectInactiveRenderer()
  {
    assertTrue(action(mHost, "Look left on the map"));
    assertEquals(-300, mSource.mX, 0);
    assertEquals(0, mSource.mY, 0);
    assertTrue(action(mHost, "Look below on the map"));
    assertEquals(300, mSource.mY, 0);
    assertTrue(action(mHost, "Zoom in"));
    assertTrue(mSource.mZoomIn);
    assertTrue(action(mHost, "Zoom out"));
    assertFalse(mSource.mZoomIn);
    mSource.mReady = false;
    assertFalse(action(mHost, "Look right on the map"));
    assertFalse(action(mHost, "Zoom in"));
    assertFalse(action(mHost, "Read map center coordinates"));
  }

  @Test
  public void chooserDoneExposesButtonAndCurrentCoordinatesWithoutAutomaticEvents()
  {
    View done = new View(mHost.getContext());
    mParent.addView(done);
    done.setOnClickListener(v -> {});
    mHelper.attachPositionChooser(done);
    AccessibilityNodeInfoCompat info = AccessibilityNodeInfoCompat.wrap(done.createAccessibilityNodeInfo());
    assertEquals("android.widget.Button", info.getClassName());
    assertEquals("Latitude 55.75000, longitude 37.61000", info.getStateDescription());
    int changes = mParent.mChanges;
    mSource.mCenter = new double[] {0, 180};
    info = AccessibilityNodeInfoCompat.wrap(done.createAccessibilityNodeInfo());
    assertEquals("Latitude 0.00000, longitude 180.00000", info.getStateDescription());
    assertEquals(changes, mParent.mChanges);
    assertTrue(action(done, "Read map center coordinates"));
  }

  @Test
  public void focusReturnsAfterCardOcclusionButNotToRemovedMark()
  {
    LifecycleOwner owner = mock(LifecycleOwner.class);
    mHelper.onStart(owner);
    MapRoutePoint point = point(100, "Station", 0, 0, 100, 100);
    mSource.mPoints = new MapRoutePoint[] {point};
    int id = ids().get(0);
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    mSource.mPoints = new MapRoutePoint[0];
    mHelper.refresh();
    mHelper.onPlacePageActiveChanged(false);
    mSource.mPoints = new MapRoutePoint[] {point};
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(500, TimeUnit.MILLISECONDS);
    int restored = ids().get(0);
    assertEquals(restored, mHelper.getAccessibilityFocusedVirtualViewId());
    assertTrue(provider().performAction(restored, AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    mSource.mPoints = new MapRoutePoint[0];
    mHelper.refresh();
    mHelper.onPlacePageActiveChanged(false);
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(2500, TimeUnit.MILLISECONDS);
    assertEquals(androidx.customview.widget.ExploreByTouchHelper.INVALID_ID,
                 mHelper.getAccessibilityFocusedVirtualViewId());
    mHelper.onStop(owner);
  }

  @Test
  public void relativeDirectionReadsLatestBearingAndHandlesUnavailableAndWraparound()
  {
    double[] bearing = {Double.NaN};
    View arrow = new View(mHost.getContext());
    mParent.addView(arrow);
    DirectionAccessibility.attach(arrow, () -> bearing[0]);
    assertEquals("Direction unavailable",
                 AccessibilityNodeInfoCompat.wrap(arrow.createAccessibilityNodeInfo()).getStateDescription());
    int changes = mParent.mChanges;
    bearing[0] = Math.PI / 2;
    assertEquals("90 degrees clockwise from the top of the phone",
                 AccessibilityNodeInfoCompat.wrap(arrow.createAccessibilityNodeInfo()).getStateDescription());
    assertEquals(changes, mParent.mChanges);
    assertEquals(0, DirectionAccessibility.degrees(Math.toRadians(359.9)));
    assertEquals(180, DirectionAccessibility.degrees(Math.PI));
    assertTrue(action(arrow, "Read direction relative to the phone"));
  }

  @Test
  public void objectsAndRouteMarksHaveSeparateIdsAndExactSelectionActions()
  {
    mSource.mPoints = new MapRoutePoint[] {point(1, "Start", 0, 0, 200, 200)};
    mSource.mSnapshot = snapshot(new MapAccessibleObject(1, 1, "Home", "", 300, 300, 340, 340, 55.76, 37.61, false));
    List<Integer> ids = ids();
    assertEquals(2, ids.size());
    AccessibilityNodeInfoCompat object = provider().createAccessibilityNodeInfo(ids.get(1));
    assertTrue(object.getContentDescription().toString().contains("Home"));
    assertTrue(object.getContentDescription().toString().contains("north"));
    assertTrue(object.getContentDescription().toString().contains("from your location"));
    assertTrue(provider().performAction(ids.get(1), AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertEquals(1, mSource.mSelectedObject);
    assertEquals(-1, mSource.mSelected);
  }

  @Test
  public void closingACardRestoresItsObjectWhenItMovedToAnotherWindow()
  {
    LifecycleOwner owner = mock(LifecycleOwner.class);
    mHelper.onStart(owner);
    MapAccessibleObject[] objects = new MapAccessibleObject[300];
    for (int i = 0; i < objects.length; ++i)
      objects[i] =
          new MapAccessibleObject(i, MapAccessibleObject.FEATURE, "Place " + i, "", 100, 100, 150, 150, 1, 2, false);
    mSource.mSnapshot = snapshot(objects);
    int id = ids().get(0);
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    mSource.mSnapshot = snapshot();
    mHelper.refresh();
    MapAccessibleObject selected = objects[0];
    objects[0] = objects[280];
    objects[280] = selected;
    mSource.mSnapshot = snapshot(objects);
    mHelper.onPlacePageActiveChanged(false);
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(500, TimeUnit.MILLISECONDS);
    assertTrue(ids().contains(id));
    assertEquals(id, mHelper.getAccessibilityFocusedVirtualViewId());
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertEquals(0, mSource.mSelectedObject);
    mHelper.onStop(owner);
  }

  @Test
  public void largeMapsExposeEveryObjectThroughABoundedCollection()
  {
    MapAccessibleObject[] objects = new MapAccessibleObject[385];
    for (int i = 0; i < objects.length; ++i)
      objects[i] =
          new MapAccessibleObject(i, MapAccessibleObject.FEATURE, "Place " + i, "", 100, 100, 150, 150, 1, 2, false);
    mSource.mSnapshot = snapshot(objects);
    List<Integer> all = new ArrayList<>();
    int collection = -2;
    assertEquals(1, provider().createAccessibilityNodeInfo(MapAccessibilityHelper.HOST_ID).getChildCount());
    do
    {
      List<Integer> visible = ids();
      assertTrue(visible.size() <= 128);
      all.addAll(visible);
      AccessibilityNodeInfoCompat info = provider().createAccessibilityNodeInfo(collection);
      assertEquals(385, info.getCollectionInfo().getRowCount());
      assertEquals(visible.size(), info.getChildCount());
    }
    while (provider().performAction(collection, AccessibilityNodeInfoCompat.ACTION_SCROLL_FORWARD, null));
    assertEquals(385, all.size());
    assertEquals(385, new java.util.HashSet<>(all).size());
    assertFalse(provider().performAction(all.get(0), AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertFalse(provider().performAction(all.get(0), AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    assertTrue(provider().performAction(collection, AccessibilityNodeInfoCompat.ACTION_SCROLL_BACKWARD, null));
    assertEquals(all.subList(256, 384), ids());
    assertTrue(provider().performAction(ids().get(0), AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertEquals(256, mSource.mSelectedObject);
  }

  @Test
  public void touchingAnObjectOutsideTheCurrentWindowExposesItWithoutMovingTheMap()
  {
    MapAccessibleObject[] objects = new MapAccessibleObject[300];
    for (int i = 0; i < objects.length; ++i)
    {
      int x = i % 20 * 28 + 10;
      int y = i / 20 * 28 + 10;
      objects[i] =
          new MapAccessibleObject(i, MapAccessibleObject.FEATURE, "Place " + i, "", x, y, x + 8, y + 8, 1, 2, false);
    }
    mSource.mSnapshot = snapshot(objects);
    assertTrue(provider().performAction(ids().get(0), AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    int id = mHelper.getVirtualViewAt(14, 14 + 14 * 28);
    assertTrue(ids().contains(id));
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertEquals(280, mSource.mSelectedObject);
    assertEquals(0, mSource.mX, 0);
    assertEquals(0, mSource.mY, 0);
    assertTrue(provider().performAction(-2, AccessibilityNodeInfoCompat.ACTION_SCROLL_BACKWARD, null));
    assertEquals(MapAccessibilityHelper.INVALID_ID, mHelper.getAccessibilityFocusedVirtualViewId());
  }

  @Test
  public void repeatedAccessibilityQueriesDoNotTriggerSnapshotUpdates()
  {
    mSource.mSnapshot =
        snapshot(new MapAccessibleObject(1, MapAccessibleObject.FEATURE, "Shop", "", 100, 100, 150, 150, 1, 2, false));
    LifecycleOwner owner = mock(LifecycleOwner.class);
    mHelper.onStart(owner);
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    int updates = mSource.mSnapshotUpdates;
    assertTrue(updates > 0);
    for (int i = 0; i < 50; ++i)
    {
      assertEquals(1, ids().size());
      assertNotEquals(MapAccessibilityHelper.INVALID_ID, mHelper.getVirtualViewAt(125, 125));
    }
    assertEquals(updates, mSource.mSnapshotUpdates);
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(500, TimeUnit.MILLISECONDS);
    assertTrue(mSource.mSnapshotUpdates > updates);
    mHelper.onStop(owner);
  }

  @Test
  public void movingTheWholeMapBatchesUpdatesAndPreservesFocusAndBounds()
  {
    MapAccessibleObject[] objects = new MapAccessibleObject[100];
    for (int i = 0; i < objects.length; ++i)
      objects[i] =
          new MapAccessibleObject(i, MapAccessibleObject.FEATURE, "Place " + i, "", 100, 100, 150, 150, 1, 2, false);
    mSource.mSnapshot = snapshot(objects);
    List<Integer> originalIds = ids();
    int focused = originalIds.get(50);
    assertTrue(provider().performAction(focused, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    mParent.mChanges = 0;
    for (int step = 1; step <= 3; ++step)
    {
      for (int i = 0; i < objects.length; ++i)
        objects[i] = new MapAccessibleObject(i, MapAccessibleObject.FEATURE, "Place " + i, "", 100 + step, 100,
                                             150 + step, 150, 1, 2, false);
      mSource.mSnapshot = snapshot(objects);
      assertEquals(originalIds, ids());
      assertEquals(step, mParent.mChanges);
      assertEquals(focused, mHelper.getAccessibilityFocusedVirtualViewId());
      Rect bounds = new Rect();
      provider().createAccessibilityNodeInfo(originalIds.get(99)).getBoundsInParent(bounds);
      assertEquals(new Rect(100 + step, 100, 150 + step, 150), bounds);
    }
    ids();
    assertEquals(3, mParent.mChanges);
  }

  @Test
  public void movingObjectsKeepFocusAndRemovedObjectsCannotBeSelected()
  {
    mSource.mSnapshot = snapshot(new MapAccessibleObject(7, 0, "Shop", "Groceries", 10, 10, 40, 40, 1, 2, false));
    int id = ids().get(0);
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    int changes = mParent.mChanges;
    mSource.mSnapshot = snapshot(new MapAccessibleObject(7, 0, "Shop", "Groceries", 20, 20, 50, 50, 1, 2, false));
    assertEquals(id, (int) ids().get(0));
    assertEquals(id, mHelper.getAccessibilityFocusedVirtualViewId());
    assertEquals(changes + 1, mParent.mChanges);
    mSource.mSnapshot = snapshot();
    assertFalse(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertEquals(MapAccessibilityHelper.INVALID_ID, mHelper.getAccessibilityFocusedVirtualViewId());
    assertEquals(-1, mSource.mSelectedObject);
  }

  @Test
  public void alternativeExposesLengthTimeAndSelectionWithoutRepeatedOrientationAnnouncements()
  {
    mSource.mSnapshot = snapshot(new MapAccessibleObject(8, 3, "10 min", "2 km", 10, 10, 40, 40, 1, 2, true));
    int id = ids().get(0);
    AccessibilityNodeInfoCompat info = provider().createAccessibilityNodeInfo(id);
    assertTrue(info.isCheckable());
    assertTrue(info.isChecked());
    assertTrue(info.getContentDescription().toString().contains("10 min"));
    assertTrue(info.getContentDescription().toString().contains("2 km"));
    assertTrue(action(mHost, "Read map orientation"));
    assertTrue(action(mHost, "Read map scale"));
    assertTrue(action(mHost, "Orient the map to north"));
    assertTrue(mSource.mCompassReset);
  }

  @Test
  public void pointSymbolsWinOverBuildingAreasAndOtherExpandedTargets()
  {
    mSource.mSnapshot =
        snapshot(new MapAccessibleObject(1, MapAccessibleObject.BUILDING, "Building", "", 0, 0, 300, 300, 1, 2, false),
                 new MapAccessibleObject(2, MapAccessibleObject.FEATURE, "Shop", "", 145, 145, 155, 155, 1, 2, false));
    List<Integer> nodes = ids();
    assertEquals((int) nodes.get(1), mHelper.getVirtualViewAt(150, 150));
    mSource.mSnapshot = snapshot(
        new MapAccessibleObject(3, MapAccessibleObject.FEATURE, "Small icon", "", 100, 100, 101, 101, 1, 2, false),
        new MapAccessibleObject(4, MapAccessibleObject.SEARCH_RESULT, "Search icon", "", 90, 90, 110, 110, 1, 2,
                                false));
    nodes = ids();
    assertEquals((int) nodes.get(1), mHelper.getVirtualViewAt(102, 100));
  }

  @Test
  public void buildingsWinOverSurroundingAreas()
  {
    mSource.mSnapshot = snapshot(
        new MapAccessibleObject(1, MapAccessibleObject.AREA, "Park", "", 0, 0, 300, 300, 1, 2, false),
        new MapAccessibleObject(2, MapAccessibleObject.BUILDING, "Building", "", 130, 130, 170, 170, 1, 2, false));
    List<Integer> nodes = ids();
    assertEquals((int) nodes.get(1), mHelper.getVirtualViewAt(150, 150));
    assertEquals((int) nodes.get(0), mHelper.getVirtualViewAt(50, 50));
  }

  @Test
  public void changedObjectCoordinatesInvalidateTheNodeWithoutReplacingFocus()
  {
    mSource.mSnapshot =
        snapshot(new MapAccessibleObject(1, 2, "Track", "1 km", 100, 100, 150, 150, 55.75, 37.61, false));
    int id = ids().get(0);
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    mParent.mChanges = 0;
    mSource.mSnapshot = snapshot(new MapAccessibleObject(1, 2, "Track", "1 km", 100, 100, 150, 150, 56, 37.61, false));
    ids();
    assertEquals(1, mParent.mChanges);
    assertEquals(id, mHelper.getAccessibilityFocusedVirtualViewId());
    ids();
    assertEquals(1, mParent.mChanges);
  }

  @Test
  public void changedReferenceRefreshesOnlyTheFocusedLocationWithoutRepeatedEvents()
  {
    MapAccessibleObject point = new MapAccessibleObject(1, 0, "Shop", "", 100, 100, 150, 150, 56, 37.61, false);
    mSource.mSnapshot = snapshot(point);
    int id = ids().get(0);
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    mParent.mChanges = 0;
    mSource.mSnapshot = new MapAccessibilitySnapshot(new MapAccessibleObject[] {point}, "500 m", 0, 55.8, 37.61, true);
    ids();
    assertEquals(1, mParent.mChanges);
    assertEquals(id, mHelper.getAccessibilityFocusedVirtualViewId());
    ids();
    assertEquals(1, mParent.mChanges);
  }

  @Test
  public void searchResultsAndCurrentPositionOpenThroughObjectActions()
  {
    mSource.mSnapshot =
        snapshot(new MapAccessibleObject(10, MapAccessibleObject.SEARCH_RESULT, "Shop", "Groceries", 100, 100, 120, 120,
                                         1, 2, false),
                 new MapAccessibleObject(11, MapAccessibleObject.MY_POSITION, "", "", 200, 200, 230, 230, 1, 2, false));
    List<Integer> nodes = ids();
    assertTrue(
        provider().createAccessibilityNodeInfo(nodes.get(0)).getContentDescription().toString().contains("Shop"));
    assertTrue(provider().performAction(nodes.get(0), AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertEquals(10, mSource.mSelectedObject);
    assertTrue(provider().performAction(nodes.get(1), AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    assertEquals(11, mSource.mSelectedObject);
    assertEquals(-1, mSource.mSelected);
    mSource.mSnapshot = snapshot();
    assertFalse(provider().performAction(nodes.get(1), AccessibilityNodeInfoCompat.ACTION_CLICK, null));
  }

  private static MapAccessibilitySnapshot snapshot(MapAccessibleObject... objects)
  {
    return new MapAccessibilitySnapshot(objects, "500 m", 90, 55.75, 37.61, true);
  }

  @Test
  public void returnsFocusToAnObjectAfterItsCardTemporarilyHidesIt()
  {
    MapAccessibleObject object = new MapAccessibleObject(9, 1, "Home", "", 100, 100, 101, 101, 1, 2, false);
    mSource.mSnapshot = snapshot(object);
    int id = ids().get(0);
    Rect bounds = new Rect();
    provider().createAccessibilityNodeInfo(id).getBoundsInParent(bounds);
    assertEquals(48, bounds.width());
    assertEquals(48, bounds.height());
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    mSource.mSnapshot = snapshot();
    ids();
    mHelper.onPlacePageActiveChanged(false);
    mSource.mSnapshot = snapshot(object);
    mHelper.onStart(mock(LifecycleOwner.class));
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(600, TimeUnit.MILLISECONDS);
    assertEquals((int) ids().get(0), mHelper.getAccessibilityFocusedVirtualViewId());
    mHelper.onStop(mock(LifecycleOwner.class));
  }

  @Test
  public void doesNotReportOrientationBeforeTheFirstRenderedSnapshot()
  {
    mSource.mSnapshot = new MapAccessibilitySnapshot(new MapAccessibleObject[0], "", Double.NaN, 0, 0, false);
    assertFalse(action(mHost, "Read map orientation"));
    assertFalse(action(mHost, "Read map scale"));
    assertTrue(ids().isEmpty());
  }

  @Implements(StringUtils.class)
  public static class Formatting
  {
    @Implementation
    public static Distance nativeFormatDistance(double meters)
    {
      return new Distance(meters, Double.toString(meters), (byte) 0);
    }
  }

  @Test
  public void opensMapCenterAndRejectsInactiveMap()
  {
    assertTrue(action(mHost, "Open point at map center"));
    assertTrue(mSource.mOpenedCenter);
    mSource.mOpenedCenter = false;
    mSource.mReady = false;
    assertFalse(action(mHost, "Open point at map center"));
    assertFalse(mSource.mOpenedCenter);
    mSource.mReady = true;
    mHost.setEnabled(false);
    assertFalse(action(mHost, "Open point at map center"));
    assertFalse(mSource.mOpenedCenter);
  }

  @Test
  public void selectedFeatureStateChangesWithoutReplacingItsIdentity()
  {
    mSource.mSnapshot =
        snapshot(new MapAccessibleObject(20, MapAccessibleObject.LINE, "Road", "", 100, 100, 148, 148, 1, 2, false));
    int id = ids().get(0);
    assertFalse(provider().createAccessibilityNodeInfo(id).isSelected());
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    mSource.mSnapshot =
        snapshot(new MapAccessibleObject(20, MapAccessibleObject.LINE, "Road", "", 100, 100, 148, 148, 1, 2, true));
    assertEquals(id, (int) ids().get(0));
    assertTrue(provider().createAccessibilityNodeInfo(id).isSelected());
    assertEquals(id, mHelper.getAccessibilityFocusedVirtualViewId());
  }

  @Test
  public void chooserStateUpdatesOnlyAfterTheRoundedCenterSettles()
  {
    View done = new View(mHost.getContext());
    mParent.addView(done);
    mHelper.attachPositionChooser(done);
    mHelper.refresh();
    mHelper.refresh();
    String original = androidx.core.view.ViewCompat.getStateDescription(done).toString();
    mSource.mCenter = new double[] {56, 38};
    mHelper.refresh();
    assertEquals(original, androidx.core.view.ViewCompat.getStateDescription(done));
    mHelper.refresh();
    assertNotEquals(original, androidx.core.view.ViewCompat.getStateDescription(done));
  }

  @Test
  public void hiddenMapHasNoVirtualNodesAndRestoresThemWhenShown()
  {
    mSource.mPoints = new MapRoutePoint[] {point(10, "Start", 0, 0, 100, 100)};
    assertEquals(1, ids().size());
    int reads = mSource.mSnapshotReads;
    mHost.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
    assertTrue(ids().isEmpty());
    assertEquals(reads, mSource.mSnapshotReads);
    mHost.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
    assertEquals(1, ids().size());
    assertTrue(mSource.mSnapshotReads > reads);
  }

  @Test
  public void hiddenRulerGivesAnExplicitAnswer()
  {
    mSource.mSnapshot = new MapAccessibilitySnapshot(new MapAccessibleObject[0], "", 0, 0, 0, false);
    assertTrue(action(mHost, "Read map scale"));
  }

  @Test
  public void delayedRestoreDoesNotStealFocusFromARealButton()
  {
    LifecycleOwner owner = mock(LifecycleOwner.class);
    mHelper.onStart(owner);
    mSource.mPoints = new MapRoutePoint[] {point(10, "Start", 0, 0, 100, 100)};
    int id = ids().get(0);
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    assertTrue(provider().performAction(id, AccessibilityNodeInfoCompat.ACTION_CLICK, null));
    mSource.mPoints = new MapRoutePoint[0];
    mHelper.refresh();
    View button = new android.widget.Button(mHost.getContext());
    button.setId(View.generateViewId());
    mParent.addView(button, new FrameLayout.LayoutParams(100, 100));
    mParent.measure(View.MeasureSpec.makeMeasureSpec(600, View.MeasureSpec.EXACTLY),
                    View.MeasureSpec.makeMeasureSpec(600, View.MeasureSpec.EXACTLY));
    mParent.layout(0, 0, 600, 600);
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    assertTrue(button.performAccessibilityAction(AccessibilityNodeInfoCompat.ACTION_ACCESSIBILITY_FOCUS, null));
    assertTrue("Button must own focus before the pending restore", button.isAccessibilityFocused());
    assertEquals(button, mHost.getRootView().findViewById(button.getId()));
    mHelper.onPlacePageActiveChanged(false);
    mSource.mPoints = new MapRoutePoint[] {point(10, "Start", 0, 0, 100, 100)};
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(2500, TimeUnit.MILLISECONDS);
    assertEquals(MapAccessibilityHelper.INVALID_ID, mHelper.getAccessibilityFocusedVirtualViewId());
    mHelper.onStop(owner);
  }

  private static final class Source implements MapAccessibilityHelper.Source
  {
    MapRoutePoint[] mPoints = new MapRoutePoint[0];
    long mSelected = -1;
    boolean mCanSelect = true;
    boolean mReady = true;
    double mX, mY;
    boolean mZoomIn;
    MapAccessibilitySnapshot mSnapshot;
    int mSnapshotReads;
    int mSnapshotUpdates;
    @Override
    public void updateSnapshot(boolean available)
    {
      if (available)
        ++mSnapshotUpdates;
    }
    long mSelectedObject = -1;
    boolean mCompassReset;
    boolean mOpenedCenter;
    @Override
    public boolean openCenter()
    {
      mOpenedCenter = true;
      return true;
    }
    @Override
    public MapAccessibilitySnapshot getSnapshot()
    {
      ++mSnapshotReads;
      return mSnapshot;
    }
    @Override
    public boolean selectObject(long id)
    {
      mSelectedObject = id;
      return mCanSelect;
    }
    @Override
    public boolean resetCompass()
    {
      mCompassReset = true;
      return true;
    }
    double[] mCenter = {55.75, 37.61};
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
    public void zoom(boolean in)
    {
      mZoomIn = in;
    }
    @Override
    public double[] getCenter()
    {
      return mCenter;
    }
    int mReads;

    @Override
    public MapRoutePoint[] getPoints()
    {
      ++mReads;
      return mPoints;
    }

    @Override
    public boolean select(long id)
    {
      if (mCanSelect)
        mSelected = id;
      return mCanSelect;
    }
  }

  private static final class EventHost extends FrameLayout
  {
    int mChanges;

    EventHost(Context context)
    {
      super(context);
    }

    @Override
    public boolean requestSendAccessibilityEvent(View child, AccessibilityEvent event)
    {
      if (event.getEventType() == AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED)
        ++mChanges;
      return super.requestSendAccessibilityEvent(child, event);
    }
  }
}
