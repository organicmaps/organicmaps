package app.organicmaps.maplayer;

import static org.junit.Assert.*;
import static org.mockito.Mockito.*;

import android.app.Activity;
import android.app.Application;
import android.view.View;
import android.view.accessibility.AccessibilityManager;
import android.widget.FrameLayout;
import android.widget.ImageView;
import android.widget.LinearLayout;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import androidx.lifecycle.MutableLiveData;
import app.organicmaps.R;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.search.SearchEngine;
import app.organicmaps.search.SearchPageViewModel;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.MockedStatic;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowLooper;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = {23, 35}, qualifiers = "en-rUS-w600dp-h700dp-mdpi")
public class SearchWheelAccessibilityTest
{
  private SearchWheel mWheel;
  private ImageView mButton;
  private View mInterceptor;
  private LinearLayout mCategories;
  private AccessibilityManager mManager;
  private MockedStatic<RoutingController> mRouting;
  private MutableLiveData<SearchWheel.SearchOption> mOption;
  private AtomicInteger mCancelled;

  @Before
  public void setUp()
  {
    Activity activity = Robolectric.buildActivity(Activity.class).setup().get();
    activity.setTheme(R.style.MwmTheme);
    FrameLayout frame = new FrameLayout(activity);
    mButton = new ImageView(activity);
    mButton.setId(R.id.btn_search);
    mInterceptor = new View(activity);
    mInterceptor.setId(R.id.touch_interceptor);
    frame.addView(mInterceptor);
    mCategories = new LinearLayout(activity);
    mCategories.setId(R.id.search_frame);
    for (int id : new int[] {R.id.search_fuel, R.id.search_parking, R.id.search_eat, R.id.search_food, R.id.search_atm})
    {
      ImageView item = new ImageView(activity);
      item.setId(id);
      mCategories.addView(item);
    }
    frame.addView(mCategories);
    frame.addView(mButton);
    activity.setContentView(frame);
    mManager = (AccessibilityManager) activity.getSystemService(Activity.ACCESSIBILITY_SERVICE);
    Shadows.shadowOf(mManager).setEnabled(true);
    RoutingController routing = mock(RoutingController.class);
    when(routing.isNavigating()).thenReturn(true);
    mRouting = mockStatic(RoutingController.class);
    mRouting.when(RoutingController::get).thenReturn(routing);
    MapButtonsViewModel buttons = mock(MapButtonsViewModel.class);
    mOption = new MutableLiveData<>();
    when(buttons.getSearchOption()).thenReturn(mOption);
    SearchPageViewModel search = mock(SearchPageViewModel.class);
    when(search.getSearchEnabled()).thenReturn(new MutableLiveData<>(false));
    SearchEngine.INSTANCE.setQuery("");
    mCancelled = new AtomicInteger();
    mWheel = new SearchWheel(frame, v -> {}, v -> mCancelled.incrementAndGet(), buttons, search);
  }

  @After
  public void tearDown()
  {
    if (mWheel != null)
      mWheel.onStop();
    if (mRouting != null)
      mRouting.close();
    SearchEngine.INSTANCE.setQuery("");
  }

  private AccessibilityNodeInfoCompat info()
  {
    return AccessibilityNodeInfoCompat.wrap(mButton.createAccessibilityNodeInfo());
  }

  @Test
  public void touchExplorationCanReachEveryCategoryWithoutAnAutomaticTimeout()
  {
    Shadows.shadowOf(mManager).setTouchExplorationEnabled(true);
    assertTrue(mButton.performAccessibilityAction(AccessibilityNodeInfoCompat.ACTION_EXPAND, null));
    ShadowLooper.idleMainLooper(60, TimeUnit.SECONDS);
    assertEquals(View.VISIBLE, mCategories.getVisibility());
    assertTrue(info().getActionList().stream().anyMatch(a -> a.getId() == AccessibilityNodeInfoCompat.ACTION_COLLAPSE));
    assertEquals(View.IMPORTANT_FOR_ACCESSIBILITY_NO, mInterceptor.getImportantForAccessibility());
    assertTrue(mButton.performAccessibilityAction(AccessibilityNodeInfoCompat.ACTION_COLLAPSE, null));
    ShadowLooper.idleMainLooper(2, TimeUnit.SECONDS);
    assertEquals(View.INVISIBLE, mCategories.getVisibility());
  }

  @Test
  public void ordinaryTimeoutStillWorksAndEnablingExplorationPreventsPendingClose()
  {
    Shadows.shadowOf(mManager).setTouchExplorationEnabled(false);
    assertTrue(mButton.performAccessibilityAction(AccessibilityNodeInfoCompat.ACTION_EXPAND, null));
    ShadowLooper.idleMainLooper(7, TimeUnit.SECONDS);
    assertEquals(View.INVISIBLE, mCategories.getVisibility());
    assertTrue(mButton.performAccessibilityAction(AccessibilityNodeInfoCompat.ACTION_EXPAND, null));
    Shadows.shadowOf(mManager).setTouchExplorationEnabled(true);
    ShadowLooper.idleMainLooper(7, TimeUnit.SECONDS);
    assertEquals(View.VISIBLE, mCategories.getVisibility());
  }

  @Test
  public void selectedCategoryLabelsTheRealCancelAction()
  {
    mOption.setValue(SearchWheel.SearchOption.ATM);
    mWheel.refreshAccessibility();
    assertEquals(mButton.getContext().getString(R.string.navigation_search_cancel), info().getContentDescription());
    assertFalse(info().getActionList().contains(AccessibilityNodeInfoCompat.AccessibilityActionCompat.ACTION_EXPAND));
    mButton.performClick();
    assertEquals(1, mCancelled.get());
    mOption.setValue(null);
    SearchEngine.INSTANCE.setQuery("Museum");
    mWheel.refreshAccessibility();
    assertEquals(mButton.getContext().getString(R.string.navigation_search_cancel), info().getContentDescription());
  }

  @Test
  public void disabledButtonRejectsExpansion()
  {
    mButton.setEnabled(false);
    assertFalse(mButton.performAccessibilityAction(AccessibilityNodeInfoCompat.ACTION_EXPAND, null));
    assertEquals(View.INVISIBLE, mCategories.getVisibility());
  }
}
