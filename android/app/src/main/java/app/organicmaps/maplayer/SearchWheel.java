package app.organicmaps.maplayer;

import android.animation.Animator;
import android.animation.AnimatorInflater;
import android.content.Context;
import android.os.Build;
import android.os.Bundle;
import android.text.TextUtils;
import android.util.DisplayMetrics;
import android.view.View;
import android.view.WindowManager;
import android.view.accessibility.AccessibilityManager;
import android.widget.ImageView;
import androidx.annotation.DrawableRes;
import androidx.annotation.IdRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.StringRes;
import androidx.core.view.AccessibilityDelegateCompat;
import androidx.core.view.ViewCompat;
import androidx.core.view.accessibility.AccessibilityNodeInfoCompat;
import app.organicmaps.R;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.search.SearchEngine;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.search.SearchPageViewModel;
import app.organicmaps.util.Graphics;
import app.organicmaps.util.UiUtils;

public class SearchWheel implements View.OnClickListener
{
  private final View mFrame;

  private View mSearchLayout;
  private final ImageView mSearchButton;
  @Nullable
  private final View mTouchInterceptor;

  private boolean mIsExpanded;
  private final AccessibilityManager mAccessibilityManager;
  @NonNull
  private final View.OnClickListener mOnSearchPressedListener;
  @NonNull
  private final View.OnClickListener mOnSearchCanceledListener;
  private final MapButtonsViewModel mMapButtonsViewModel;
  private final SearchPageViewModel mSearchPageViewModel;

  private static final long CLOSE_DELAY_MILLIS = 5000L;
  private final Runnable mCloseRunnable = new Runnable() {
    @Override
    public void run()
    {
      // if the search bar is already closed, i.e. nothing should be done here.
      if (!mIsExpanded || mAccessibilityManager.isTouchExplorationEnabled())
        return;
      if (mSearchLayout != null && mSearchLayout.hasFocus())
      {
        scheduleClose();
        return;
      }

      toggleSearchLayout();
    }
  };

  public enum SearchOption
  {
    FUEL(R.id.search_fuel, R.drawable.ic_routing_fuel_off, R.string.category_fuel),
    PARKING(R.id.search_parking, R.drawable.ic_routing_parking_off, R.string.category_parking),
    EAT(R.id.search_eat, R.drawable.ic_routing_eat_off, R.string.category_eat),
    FOOD(R.id.search_food, R.drawable.ic_routing_food_off, R.string.category_food),
    ATM(R.id.search_atm, R.drawable.ic_routing_atm_off, R.string.category_atm);

    @IdRes
    private final int mResId;
    @DrawableRes
    private final int mDrawableOff;
    @StringRes
    private final int mQueryId;

    SearchOption(@IdRes int resId, @DrawableRes int drawableOff, @StringRes int queryId)
    {
      this.mResId = resId;
      this.mDrawableOff = drawableOff;
      this.mQueryId = queryId;
    }

    @NonNull
    public static SearchOption fromResId(@IdRes int resId)
    {
      for (SearchOption searchOption : SearchOption.values())
      {
        if (searchOption.mResId == resId)
          return searchOption;
      }
      throw new IllegalArgumentException("No navigation search for id " + resId);
    }
  }

  public SearchWheel(View frame, @NonNull View.OnClickListener onSearchPressedListener,
                     @NonNull View.OnClickListener onSearchCanceledListener, MapButtonsViewModel mapButtonsViewModel,
                     SearchPageViewModel searchPageViewModel)
  {
    mFrame = frame;
    mAccessibilityManager = (AccessibilityManager) frame.getContext().getSystemService(Context.ACCESSIBILITY_SERVICE);
    mMapButtonsViewModel = mapButtonsViewModel;
    mSearchPageViewModel = searchPageViewModel;
    mOnSearchPressedListener = onSearchPressedListener;
    mOnSearchCanceledListener = onSearchCanceledListener;
    mTouchInterceptor = mFrame.findViewById(R.id.touch_interceptor);
    if (mTouchInterceptor != null)
    {
      mTouchInterceptor.setOnClickListener(this);
      mTouchInterceptor.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
      mTouchInterceptor.setFocusable(false);
    }
    mSearchButton = mFrame.findViewById(R.id.btn_search);
    mSearchButton.setOnClickListener(this);
    ViewCompat.setAccessibilityDelegate(mSearchButton, new AccessibilityDelegateCompat() {
      @Override
      public void onInitializeAccessibilityNodeInfo(View host, AccessibilityNodeInfoCompat info)
      {
        super.onInitializeAccessibilityNodeInfo(host, info);
        info.setContentDescription(host.getContext().getString(searchActionLabel()));
        if (mIsExpanded)
          info.addAction(new AccessibilityNodeInfoCompat.AccessibilityActionCompat(
              AccessibilityNodeInfoCompat.ACTION_COLLAPSE,
              host.getContext().getString(R.string.navigation_search_close)));
        else if (canExpand())
          info.addAction(AccessibilityNodeInfoCompat.AccessibilityActionCompat.ACTION_EXPAND);
      }

      @Override
      public boolean performAccessibilityAction(View host, int action, @Nullable Bundle args)
      {
        if (action != AccessibilityNodeInfoCompat.ACTION_EXPAND
            && action != AccessibilityNodeInfoCompat.ACTION_COLLAPSE)
          return super.performAccessibilityAction(host, action, args);
        if (!host.isEnabled())
          return false;
        if ((action == AccessibilityNodeInfoCompat.ACTION_EXPAND && canExpand())
            || (action == AccessibilityNodeInfoCompat.ACTION_COLLAPSE && mIsExpanded))
        {
          toggleSearchLayout();
          return true;
        }
        return false;
      }
    });
    refreshSearchVisibility();
  }

  private boolean initSearchLayout()
  {
    if (mSearchLayout != null)
      return true;

    mSearchLayout = mFrame.findViewById(R.id.search_frame);
    if (mSearchLayout == null)
      return false;

    DisplayMetrics displayMetrics = new DisplayMetrics();
    WindowManager windowmanager = (WindowManager) mFrame.getContext().getSystemService(Context.WINDOW_SERVICE);
    windowmanager.getDefaultDisplay().getMetrics(displayMetrics);
    // Get available screen height in DP
    int height = Math.round(displayMetrics.heightPixels / displayMetrics.density);
    // If height is less than 400dp, the search wheel in a straight line
    // In this case, move the pivot for the animation
    if (height < 400)
    {
      UiUtils.waitLayout(mSearchLayout, () -> {
        mSearchLayout.setPivotX(0);
        mSearchLayout.setPivotY(mSearchLayout.getMeasuredHeight() / 2f);
      });
    }
    for (SearchOption searchOption : SearchOption.values())
      mFrame.findViewById(searchOption.mResId).setOnClickListener(this);
    return true;
  }

  public void show(boolean show)
  {
    UiUtils.showIf(show, mSearchButton);
    if (!show)
      UiThread.cancelDelayedTasks(mCloseRunnable);
    else
      scheduleClose();
    if (initSearchLayout())
      UiUtils.showIf(show && mIsExpanded, mSearchLayout);
  }

  public void reset()
  {
    mIsExpanded = false;
    resetSearchButtonImage();
    refreshSearchVisibility();
  }

  public void onResume()
  {
    refreshAccessibility();
    scheduleClose();
    if (mMapButtonsViewModel.getSearchOption().getValue() != null)
    {
      refreshSearchButtonImage();
      return;
    }

    final String query = SearchEngine.INSTANCE.getQuery();
    if (TextUtils.isEmpty(query))
    {
      resetSearchButtonImage();
      return;
    }

    if (RoutingController.get().isNavigating())
      refreshSearchButtonImage();
    else
      resetSearchButtonImage();
  }

  private void toggleSearchLayout()
  {
    if (initSearchLayout())
    {
      final int animRes;
      if (mIsExpanded)
      {
        animRes = R.animator.show_zoom_out_alpha;
      }
      else
      {
        animRes = R.animator.show_zoom_in_alpha;
        UiUtils.show(mSearchLayout);
      }
      mIsExpanded = !mIsExpanded;
      refreshAccessibility();
      final Animator animator = AnimatorInflater.loadAnimator(mSearchLayout.getContext(), animRes);
      animator.setTarget(mSearchLayout);
      animator.start();
      if (mTouchInterceptor != null)
        UiUtils.visibleIf(mIsExpanded, mTouchInterceptor);
      animator.addListener(new UiUtils.SimpleAnimatorListener() {
        @Override
        public void onAnimationEnd(Animator animation)
        {
          refreshSearchVisibility();
        }
      });
    }
  }

  private void refreshSearchVisibility()
  {
    if (initSearchLayout())
    {
      for (SearchOption searchOption : SearchOption.values())
        UiUtils.visibleIf(mIsExpanded, mSearchLayout.findViewById(searchOption.mResId));

      if (mTouchInterceptor != null)
        UiUtils.visibleIf(mIsExpanded, mSearchLayout, mTouchInterceptor);

      scheduleClose();
      refreshAccessibility();
    }
  }

  private boolean canExpand()
  {
    return !mIsExpanded && RoutingController.get().isNavigating()
 && !Boolean.TRUE.equals(mSearchPageViewModel.getSearchEnabled().getValue())
 && mMapButtonsViewModel.getSearchOption().getValue() == null && TextUtils.isEmpty(SearchEngine.INSTANCE.getQuery());
  }

  private int searchActionLabel()
  {
    boolean enabled = Boolean.TRUE.equals(mSearchPageViewModel.getSearchEnabled().getValue());
    boolean cancel = RoutingController.get().isNavigating()
                       ? mMapButtonsViewModel.getSearchOption().getValue() != null
                             || !TextUtils.isEmpty(SearchEngine.INSTANCE.getQuery()) || (!mIsExpanded && enabled)
                       : enabled;
    return cancel ? R.string.navigation_search_cancel
                  : (canExpand() ? R.string.navigation_search_categories : R.string.search);
  }

  public void refreshAccessibility()
  {
    mSearchButton.setContentDescription(mFrame.getContext().getString(searchActionLabel()));
    mSearchButton.sendAccessibilityEvent(android.view.accessibility.AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED);
  }

  private void scheduleClose()
  {
    UiThread.cancelDelayedTasks(mCloseRunnable);
    if (!mIsExpanded || mAccessibilityManager.isTouchExplorationEnabled())
      return;
    int timeout = (int) CLOSE_DELAY_MILLIS;
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q)
      timeout = mAccessibilityManager.getRecommendedTimeoutMillis(timeout, AccessibilityManager.FLAG_CONTENT_CONTROLS);
    UiThread.runLater(mCloseRunnable, timeout);
  }

  public void onStop()
  {
    UiThread.cancelDelayedTasks(mCloseRunnable);
  }

  private void resetSearchButtonImage()
  {
    mSearchButton.setImageDrawable(Graphics.tint(mSearchButton.getContext(), R.drawable.ic_search));
    refreshAccessibility();
  }

  private void refreshSearchButtonImage()
  {
    final SearchOption searchOption = mMapButtonsViewModel.getSearchOption().getValue();
    mSearchButton.setImageDrawable(Graphics.tint(
        mSearchButton.getContext(), searchOption == null ? R.drawable.ic_routing_search_off : searchOption.mDrawableOff,
        androidx.appcompat.R.attr.colorAccent));
    refreshAccessibility();
  }

  @Override
  public void onClick(View v)
  {
    final int id = v.getId();
    if (id == R.id.btn_search)
      onSearchButtonClick(v);
    else if (id == R.id.touch_interceptor)
      toggleSearchLayout();
    else if (id == R.id.search_fuel || id == R.id.search_parking || id == R.id.search_eat || id == R.id.search_food
             || id == R.id.search_atm)
      startSearch(SearchOption.fromResId(id));
  }

  private void onSearchButtonClick(View v)
  {
    Boolean searchEnabled = mSearchPageViewModel.getSearchEnabled().getValue();
    boolean enabled = searchEnabled != null && searchEnabled;
    if (!RoutingController.get().isNavigating())
    {
      if (!enabled)
        showSearchInParent();
      else
        mOnSearchCanceledListener.onClick(v);
      return;
    }

    if (mMapButtonsViewModel.getSearchOption().getValue() != null
        || !TextUtils.isEmpty(SearchEngine.INSTANCE.getQuery()))
    {
      mOnSearchCanceledListener.onClick(v);
      refreshSearchVisibility();
      return;
    }

    if (mIsExpanded)
    {
      showSearchInParent();
      return;
    }

    if (!enabled)
      toggleSearchLayout();
    else
      mOnSearchCanceledListener.onClick(v);
  }

  private void showSearchInParent()
  {
    mOnSearchPressedListener.onClick(mSearchButton);
    mIsExpanded = false;
    refreshSearchVisibility();
    mMapButtonsViewModel.setSearchOption(null);
  }

  private void startSearch(SearchOption searchOption)
  {
    mMapButtonsViewModel.setSearchOption(searchOption);
    final String query = mFrame.getContext().getString(searchOption.mQueryId);
    // Category request from navigation search wheel.
    SearchEngine.INSTANCE.searchInteractive(mFrame.getContext(), query, true, System.nanoTime(), false);
    SearchEngine.INSTANCE.setQuery(query);
    refreshSearchButtonImage();
    toggleSearchLayout();
  }
}
