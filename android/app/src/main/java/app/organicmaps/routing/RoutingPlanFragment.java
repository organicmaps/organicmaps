package app.organicmaps.routing;

import android.content.Context;
import android.content.res.Configuration;
import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.RadioGroup;
import android.widget.TextView;
import androidx.annotation.IdRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.graphics.Insets;
import androidx.core.view.ViewCompat;
import androidx.core.view.WindowInsetsCompat;
import androidx.fragment.app.Fragment;
import androidx.lifecycle.MediatorLiveData;
import androidx.lifecycle.Observer;
import androidx.lifecycle.ViewModelProvider;
import app.organicmaps.R;
import app.organicmaps.maplayer.MapButtonsController;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.routing.FollowTrackResult;
import app.organicmaps.sdk.routing.FollowedTrackInfo;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.routing.RoutingOptions;
import app.organicmaps.sdk.routing.TransitRouteInfo;
import app.organicmaps.settings.DrivingOptionsActivity;
import app.organicmaps.util.UiUtils;
import app.organicmaps.util.Utils;
import com.google.android.material.bottomsheet.BottomSheetBehavior;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;

public class RoutingPlanFragment extends Fragment implements View.OnLayoutChangeListener, RoutingBottomMenuListener
{
  public static final String TAG = RoutingPlanFragment.class.getSimpleName();

  private static final Router[] ROUTERS = Router.values();

  private RoutingPlanViewModel mViewModel;
  private View mChartPanel;
  private View mTransitStepsView;
  private ChartHeaderAdapter mChartHeaderAdapter;
  private View mDrivingOptionsBtn;
  private View mDrivingOptionsContainer;
  private View mReverseRouteBtn;
  private View mTransitButton;
  private View mRulerButton;
  private View mFrame;
  private View mRoutingRoot;
  private View mRoutingBottomContainer;
  private View mDownloaderContainer;
  private RadioGroup mRouterTypes;
  private RoutingBottomMenuController mRoutingBottomMenuController;
  private TextView mDrivingOptionsBadge;
  private View mSearchBtn;
  private View mBookmarkBtn;
  private View mRoutingContainer;
  private View mRoutingTypesContainer;
  private MapButtonsController.MapButtonClickListener mMapButtonClickListener;
  private RoutingPlanController mRoutingPlanController;
  private BottomSheetBehavior<View> mSheetBehavior;
  private int mBottomButtonsMaxHeight;
  private int mPeekHeightMargins;
  private int mSheetInsetBottom;
  private View mButtonsLayout;
  private int mTopInset;
  private boolean mRoutingContentActive = true;
  // The followed track whose built preview the panel shows: it stays on screen while that track rebuilds.
  @Nullable
  private Long mShownTrackPreviewId;

  // Show the requested planner sheet only when no place page, search, or point chooser covers it.
  private final MediatorLiveData<Boolean> mSheetVisible = new MediatorLiveData<>();
  private final Observer<Integer> mMenuUpdateObserver = trigger -> updateMenuInternal();
  private final Observer<int[]> mBuildProgressObserver = progress ->
  {
    if (progress != null)
      updateBuildProgress(progress[0], ROUTERS[progress[1]]);
  };
  private final Observer<Integer> mDrivingOptionsCountObserver = this::updateBadgeCount;
  private final Observer<Void> mDrivingOptionsErrorObserver = e -> onDrivingOptionsBuildError();

  @Override
  public void onAttach(@NonNull Context context)
  {
    super.onAttach(context);
    if (!(context instanceof MapButtonsController.MapButtonClickListener)
        || !(context instanceof RoutingPlanController))
      throw new IllegalStateException("Host activity must implement the routing plan callbacks");
    mMapButtonClickListener = (MapButtonsController.MapButtonClickListener) context;
    mRoutingPlanController = (RoutingPlanController) context;
  }

  @Nullable
  @Override
  public View onCreateView(@NonNull LayoutInflater inflater, @Nullable ViewGroup container,
                           @Nullable Bundle savedInstanceState)
  {
    mChartPanel = inflater.inflate(R.layout.altitude_chart_panel, container, false);
    return inflater.inflate(R.layout.routing_bottom_sheet, container, false);
  }

  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);
    mViewModel = new ViewModelProvider(requireActivity()).get(RoutingPlanViewModel.class);
    mFrame = view.findViewById(R.id.routing_sheet_frame);
    mRoutingTypesContainer = mFrame.findViewById(R.id.routing_types_frame);
    mRouterTypes = mFrame.findViewById(R.id.route_type);
    mPeekHeightMargins = getResources().getDimensionPixelSize(R.dimen.routing_margin_peek_height);
    mBottomButtonsMaxHeight = getResources().getDimensionPixelSize(R.dimen.routing_bottom_buttons_max_height);

    setupRouterButtons();

    mChartHeaderAdapter = new ChartHeaderAdapter(mChartPanel);
    mRoutingContainer = requireActivity().findViewById(R.id.routing_container);
    mButtonsLayout = view.findViewById(R.id.routing_bottom_buttons);

    mRoutingBottomMenuController =
        RoutingBottomMenuController.newInstance(requireActivity(), mFrame, mChartPanel, mChartHeaderAdapter, this);
    mRoutingBottomMenuController.setVisibilityChangedCallback(this::updateSheetLayout);
    mRoutingRoot = view.findViewById(R.id.routing_root);
    mRoutingBottomContainer = view.findViewById(R.id.routing_bottom_container);
    mDownloaderContainer = requireActivity().findViewById(R.id.onmap_downloader_container);

    mTransitStepsView = mChartPanel.findViewById(R.id.transit_recycler_view);
    mDrivingOptionsBadge = mChartPanel.findViewById(R.id.driving_options_badge);
    mDrivingOptionsBtn = mChartPanel.findViewById(R.id.driving_options_btn_img);
    mDrivingOptionsContainer = mChartPanel.findViewById(R.id.driving_options_btn_container);
    mDrivingOptionsBtn.setOnClickListener(v -> DrivingOptionsActivity.start(requireActivity()));
    mReverseRouteBtn = mChartPanel.findViewById(R.id.reverse_route_btn);
    mReverseRouteBtn.setOnClickListener(v -> onReverseClicked());

    mTransitButton = mRouterTypes.findViewById(R.id.transit);
    mRulerButton = mRouterTypes.findViewById(R.id.ruler);

    mSearchBtn = mRoutingRoot.findViewById(R.id.routing_btn_search);
    mBookmarkBtn = mButtonsLayout.findViewById(R.id.routing_btn_bookmarks);
    mSearchBtn.setOnClickListener(
        v -> mMapButtonClickListener.onMapButtonClick(MapButtonsController.MapButtons.search));
    mBookmarkBtn.setOnClickListener(
        v -> mMapButtonClickListener.onMapButtonClick(MapButtonsController.MapButtons.bookmarks));
    updateTrackFollowMode();

    final View closeButton = mRoutingTypesContainer.findViewById(R.id.back);
    closeButton.setOnClickListener(v -> mRoutingPlanController.handleBackPress());
    // Keep the toolbar layout unchanged while providing a 48 dp touch target.
    final int touchInset = getResources().getDimensionPixelSize(R.dimen.margin_half_plus);
    closeButton.addOnLayoutChangeListener((v, left, top, right, bottom, oldLeft, oldTop, oldRight, oldBottom) -> {
      UiUtils.expandTouchAreaForView(v, touchInset, touchInset, touchInset, touchInset);
    });

    setInsets();
    setupBottomSheetBehavior();

    mSheetVisible.addSource(mViewModel.getShowRoutingBottomSheet(), show -> updateSheetVisible());
    mSheetVisible.addSource(mViewModel.getIsPlacePageActive(), active -> updateSheetVisible());
    mSheetVisible.addSource(mViewModel.getIsSearchActive(), active -> updateSheetVisible());
    mSheetVisible.addSource(mViewModel.getIsPointChooserActive(), active -> updateSheetVisible());
    mSheetVisible.observe(getViewLifecycleOwner(), this::showSheet);
    mViewModel.getMenuUpdateTrigger().observe(getViewLifecycleOwner(), mMenuUpdateObserver);
    mViewModel.getBuildProgress().observe(getViewLifecycleOwner(), mBuildProgressObserver);
    mViewModel.getDrivingOptionsCount().observe(getViewLifecycleOwner(), mDrivingOptionsCountObserver);
    mViewModel.getDrivingOptionsError().observe(getViewLifecycleOwner(), mDrivingOptionsErrorObserver);

    if (savedInstanceState != null)
      restoreRoutingPanelState(savedInstanceState);

    updateRoutingOptions(RoutingController.get().getLastRouterType());
    mRoutingContainer.addOnLayoutChangeListener(this);
  }

  private void setInsets()
  {
    ViewCompat.setOnApplyWindowInsetsListener(mRoutingRoot, (v, insets) -> {
      final int safeAreaTypes = WindowInsetsCompat.Type.systemBars() | WindowInsetsCompat.Type.displayCutout();
      final Insets safeAreaInsets = insets.getInsets(safeAreaTypes);
      final int leftInset = safeAreaInsets.left;
      final int rightInset = safeAreaInsets.right;
      // Below API 30 the IME lands in the system-window insets, and the sheet pads itself with them
      // (paddingBottomSystemWindowInsets), so an open keyboard would inflate the height its offsets come from.
      final Insets systemBars = insets.getInsets(WindowInsetsCompat.Type.systemBars());
      final int stableBarsBottom = insets.getInsetsIgnoringVisibility(WindowInsetsCompat.Type.systemBars()).bottom;
      final int stableSafeBottom = insets.getInsetsIgnoringVisibility(safeAreaTypes).bottom;
      final int bottomInset = Math.min(safeAreaInsets.bottom, stableSafeBottom);
      mTopInset = safeAreaInsets.top;
      mRoutingRoot.setPadding(0, mTopInset, 0, 0);
      mRoutingBottomContainer.setPadding(leftInset, mRoutingBottomContainer.getPaddingTop(), rightInset, 0);
      mButtonsLayout.setPadding(0, 0, 0, bottomInset);
      return ViewCompat.onApplyWindowInsets(v,
                                            new WindowInsetsCompat.Builder(insets)
                                                .setInsets(WindowInsetsCompat.Type.systemBars(),
                                                           Insets.of(systemBars.left, systemBars.top, systemBars.right,
                                                                     Math.min(systemBars.bottom, stableBarsBottom)))
                                                .build());
    });
  }

  private void setupBottomSheetBehavior()
  {
    mSheetBehavior = BottomSheetBehavior.from(mFrame);
    mSheetBehavior.setHideable(true);
    mSheetBehavior.setFitToContents(true);
    mSheetBehavior.setShouldRemoveExpandedCorners(false);
    mSheetBehavior.addBottomSheetCallback(new BottomSheetBehavior.BottomSheetCallback() {
      @Override
      public void onStateChanged(@NonNull View bottomSheet, int newState)
      {
        if (newState != BottomSheetBehavior.STATE_SETTLING && newState != BottomSheetBehavior.STATE_DRAGGING
            && newState != BottomSheetBehavior.STATE_HIDDEN)
          mViewModel.setBottomSheetState(newState);
        if (newState == BottomSheetBehavior.STATE_HIDDEN)
          UiUtils.hide(mButtonsLayout);
      }

      @Override
      public void onSlide(@NonNull View bottomSheet, float slideOffset)
      {
        mViewModel.setRoutingBottomDistanceToTop(bottomSheet.getTop());
      }
    });
  }

  @Override
  public void onDestroyView()
  {
    updateDownloaderPosition(false);
    super.onDestroyView();
    mRoutingContainer.removeOnLayoutChangeListener(this);
  }

  private void updateMenuInternal()
  {
    final RoutingController controller = RoutingController.get();

    if (controller.isPlanning())
    {
      setRoutingContentActive(controller.isBuilt() || isTrackRebuilding(controller));
      updateTrackFollowMode();
      mRoutingBottomMenuController.refreshManageRoute();
      mViewModel.setShowRoutingBottomSheet(true);
    }
    else
    {
      mShownTrackPreviewId = null;
      if (controller.isBuilt())
        setRoutingContentActive(true);
    }
  }

  private void updateSheetVisible()
  {
    final boolean show = Boolean.TRUE.equals(mViewModel.getShowRoutingBottomSheet().getValue());
    final boolean placePageActive = Boolean.TRUE.equals(mViewModel.getIsPlacePageActive().getValue());
    final boolean searchActive = Boolean.TRUE.equals(mViewModel.getIsSearchActive().getValue());
    final boolean pointChooserActive = Boolean.TRUE.equals(mViewModel.getIsPointChooserActive().getValue());
    mSheetVisible.setValue(show && !placePageActive && !searchActive && !pointChooserActive);
  }

  private void showSheet(boolean show)
  {
    updateDownloaderPosition(show);
    if (show)
    {
      UiUtils.show(mButtonsLayout, mFrame);
      mFrame.post(() -> {
        // The view may be destroyed, or visibility may have flipped back to hidden (e.g. a place page
        // opened), before this runs; bail out instead of reopening the sheet over whatever is on top.
        if (getView() == null || !Boolean.TRUE.equals(mSheetVisible.getValue()))
          return;
        mSheetBehavior.setHideable(false);
        mSheetBehavior.setState(mViewModel.getBottomSheetState());
        mRoutingBottomMenuController.restoreElevationActivePoint();
      });
    }
    else
    {
      mSheetBehavior.setHideable(true);
      mSheetBehavior.setState(BottomSheetBehavior.STATE_HIDDEN);
      // A sheet that is already hidden, or not yet laid out after a state restore, never reaches the
      // STATE_HIDDEN callback. One that is on screen does, after sliding the anchored buttons out with it.
      if (!mFrame.isShown() || mSheetBehavior.getState() == BottomSheetBehavior.STATE_HIDDEN)
        UiUtils.hide(mButtonsLayout);
    }
  }

  private void updateDownloaderPosition(boolean show)
  {
    if (!show || getResources().getConfiguration().orientation != Configuration.ORIENTATION_LANDSCAPE)
    {
      mDownloaderContainer.setPaddingRelative(0, 0, 0, 0);
      return;
    }

    // The prompt already applies system insets. Fit it between the sheet and the map controls.
    final int controlsWidth = getResources().getDimensionPixelSize(R.dimen.map_button_size)
                            + 2 * getResources().getDimensionPixelSize(R.dimen.nav_frame_padding);
    mDownloaderContainer.setPaddingRelative(mFrame.getWidth(), 0, controlsWidth, 0);
  }

  private void setRoutingContentActive(boolean active)
  {
    mRoutingContentActive = active;
    final RoutingController controller = RoutingController.get();
    updateRoutingOptions(controller.getLastRouterType());
    final FollowedTrackInfo track = controller.getFollowedTrackInfo();
    final boolean canReverse =
        active && (track == null || (controller.isPlanning() && controller.isBuilt() && track.canReverse()));
    mReverseRouteBtn.setEnabled(canReverse);
    mReverseRouteBtn.setAlpha(active && !canReverse ? 0.38f : 1.0f);
    ViewCompat.setStateDescription(mReverseRouteBtn,
                                   track == null ? null : getString(RoutePointLabels.trackDestination(track)));
    mChartPanel.setAlpha(active ? 1.0f : 0.2f);
  }

  public void updateSheetLayout()
  {
    if (mFrame.getTop() == 0)
      return;
    updateSheetHeights();
    resettleOnInsetChange();
    final int newDistanceTop = mFrame.getTop();
    mViewModel.setRoutingBottomDistanceToTop(newDistanceTop);
  }

  private void updateSheetHeights()
  {
    final View parent = (View) mFrame.getParent();
    final int parentHeight = parent == null ? 0 : parent.getHeight();
    if (parentHeight > 0)
      mSheetBehavior.setMaxHeight(parentHeight);
    // Peek excludes the scrollable steps/list: it ends at the steps' top (or the full header when there are
    // none), while setMaxHeight caps a long list to scroll inside the sheet instead of covering the map.
    final boolean stepsVisible = mTransitStepsView.getVisibility() == View.VISIBLE;
    final int chartHeader = stepsVisible ? getTransitStepsTop() : mChartPanel.getHeight();
    final int peekHeight =
        mRoutingTypesContainer.getHeight() + chartHeader + mBottomButtonsMaxHeight + mPeekHeightMargins;
    mSheetBehavior.setPeekHeight(peekHeight);
  }

  // The behavior starts listening for insets on the sheet's first layout, so the first slide-in starts before the
  // bottom inset pads the sheet and raises its target. A settle keeps its old target: redirect it to the new one.
  private void resettleOnInsetChange()
  {
    final int insetBottom = mFrame.getPaddingBottom();
    if (insetBottom == mSheetInsetBottom)
      return;
    mSheetInsetBottom = insetBottom;
    if (mSheetBehavior.getState() == BottomSheetBehavior.STATE_SETTLING
        && Boolean.TRUE.equals(mSheetVisible.getValue()))
      mSheetBehavior.setState(mViewModel.getBottomSheetState());
  }

  // The steps are nested in the transit summary tile, so their top is relative to it, not to the chart panel.
  private int getTransitStepsTop()
  {
    int top = mTransitStepsView.getTop();
    for (View v = (View) mTransitStepsView.getParent(); v != mChartPanel; v = (View) v.getParent())
      top += v.getTop();
    return top;
  }

  private void setupRouterButtons()
  {
    setRouterClick(R.id.vehicle, Router.Vehicle);
    setRouterClick(R.id.pedestrian, Router.Pedestrian);
    setRouterClick(R.id.transit, Router.Transit);
    setRouterClick(R.id.bicycle, Router.Bicycle);
    setRouterClick(R.id.ruler, Router.Ruler);
  }

  private void updateTrackFollowMode()
  {
    final RoutingController controller = RoutingController.get();
    final boolean followsTrack = controller.isFollowingTrack();
    UiUtils.showIf(!followsTrack, mTransitButton, mRulerButton, mDrivingOptionsContainer, mSearchBtn, mBookmarkBtn);
    // Check the follow profile: the user's own Transit or Ruler pick may still be checked, and its radio is hidden now.
    if (followsTrack)
      mRouterTypes.check(routerToButtonId(controller.getLastRouterType()));
    mRoutingBottomMenuController.updateSaveButton();
  }

  private void setRouterClick(@IdRes int buttonId, @NonNull Router router)
  {
    mRouterTypes.findViewById(buttonId).setOnClickListener(v -> onRouterButtonClicked(router));
  }

  private void onRouterButtonClicked(@NonNull Router router)
  {
    final RoutingController controller = RoutingController.get();
    if (!controller.isFollowingTrack())
    {
      controller.setRouterType(router);
      // A partial plan has no calculation callback to refresh its settings controls.
      updateRoutingOptions(router);
      return;
    }
    // While following a track the picker switches the follow profile instead.
    final FollowTrackResult result = controller.setFollowTrackProfile(router);
    if (result != FollowTrackResult.Ok)
      Utils.showFollowTrackError(requireContext(), result);
    // The tap has already checked the radio: re-sync with the profile actually in effect, so a
    // refused switch snaps the picker back (a successful one is a no-op here).
    updateTrackFollowMode();
  }

  private void onReverseClicked()
  {
    final RoutingController controller = RoutingController.get();
    if (!controller.isFollowingTrack())
    {
      controller.reverseRoute();
      return;
    }
    final FollowTrackResult result = controller.reverseFollowedTrack();
    if (result != FollowTrackResult.Ok)
      Utils.showFollowTrackError(requireContext(), result);
  }

  @IdRes
  private static int routerToButtonId(@NonNull Router router)
  {
    return switch (router)
    {
      case Vehicle -> R.id.vehicle;
      case Pedestrian -> R.id.pedestrian;
      case Transit -> R.id.transit;
      case Bicycle -> R.id.bicycle;
      case Ruler -> R.id.ruler;
    };
  }

  private void updateProgressLabels()
  {
    mRoutingBottomMenuController.updateSaveButton();
    final RoutingController controller = RoutingController.get();
    rememberShownTrackPreview(controller);
    if (controller.getBuildState() != RoutingController.BuildState.BUILT)
    {
      mRoutingBottomMenuController.hideAltitudeChartAndRoutingDetails();
      return;
    }

    if (controller.isTransitType())
    {
      TransitRouteInfo info = controller.getCachedTransitInfo();
      if (info != null)
        mRoutingBottomMenuController.showTransitInfo(info);
      return;
    }

    if (controller.isRulerRouterType())
    {
      RoutingInfo routingInfo = controller.getCachedRoutingInfo();
      if (routingInfo != null)
        mRoutingBottomMenuController.showRulerInfo(Framework.nativeGetRoutePoints(), routingInfo.distToTarget);
      return;
    }

    mRoutingBottomMenuController.setStartState(RoutingBottomMenuController.StartState.ENABLED);
    mRoutingBottomMenuController.showAltitudeChartAndRoutingDetails();
  }

  private void updateBadgeCount(int count)
  {
    if (count > 0)
    {
      UiUtils.show(mDrivingOptionsBadge);
      mDrivingOptionsBadge.setText(String.valueOf(count));
    }
    else
    {
      UiUtils.hide(mDrivingOptionsBadge);
    }
  }

  private void updateRoutingOptions(@NonNull Router router)
  {
    final boolean hasSettings = RoutingOptions.hasSettings(router);
    mDrivingOptionsBtn.setEnabled(mRoutingContentActive && hasSettings);
    mDrivingOptionsContainer.setAlpha(hasSettings ? 1.0f : 0.5f);
    mViewModel.setDrivingOptionsCount(RoutingOptions.getActiveRoadTypes(router).size());
  }

  private void updateBuildProgress(int progress, @NonNull Router router)
  {
    if (getView() == null)
      return;

    mRouterTypes.check(routerToButtonId(router));
    updateRoutingOptions(router);
    final RoutingController controller = RoutingController.get();
    // A track rebuild keeps the previous preview, but Start still waits for the new route.
    if (!isTrackRebuilding(controller))
      updateProgressLabels();
    if (controller.isBuilding())
    {
      mRoutingBottomMenuController.setStartState(RoutingBottomMenuController.StartState.BUILDING);
      mRoutingBottomMenuController.setBuildProgress(progress);
    }
    else if (!controller.isBuilt())
      // ERROR / NONE / cancelled: clear the progress fill that BUILDING left behind.
      mRoutingBottomMenuController.setStartState(RoutingBottomMenuController.StartState.DISABLED);
  }

  // A followed track builds without a road graph almost instantly: hiding or dimming the previously
  // built route meanwhile would only make the panel flash.
  private boolean isTrackRebuilding(@NonNull RoutingController controller)
  {
    if (mShownTrackPreviewId == null || !controller.isBuilding())
      return false;
    final FollowedTrackInfo track = controller.getFollowedTrackInfo();
    return track != null && track.getTrackId() == mShownTrackPreviewId;
  }

  private void rememberShownTrackPreview(@NonNull RoutingController controller)
  {
    final FollowedTrackInfo track = controller.isBuilt() ? controller.getFollowedTrackInfo() : null;
    mShownTrackPreviewId = track == null ? null : track.getTrackId();
  }

  public void onBuildStarted()
  {
    if (mRoutingBottomMenuController != null)
      mRoutingBottomMenuController.resetBuildProgress();
  }

  @Override
  public void onSaveInstanceState(@NonNull Bundle outState)
  {
    super.onSaveInstanceState(outState);
    outState.putInt(TAG + "_bottom_sheet_state", mViewModel.getBottomSheetState());
    if (mRoutingBottomMenuController != null)
      mRoutingBottomMenuController.saveRoutingPanelState(outState);
  }

  private void restoreRoutingPanelState(@NonNull Bundle state)
  {
    mViewModel.setBottomSheetState(state.getInt(TAG + "_bottom_sheet_state", BottomSheetBehavior.STATE_COLLAPSED));
    if (mRoutingBottomMenuController != null)
      mRoutingBottomMenuController.restoreRoutingPanelState(state);
    rememberShownTrackPreview(RoutingController.get());
    updateRoutingOptions(RoutingController.get().getLastRouterType());
  }

  @Override
  public void onLayoutChange(View v, int left, int top, int right, int bottom, int oldLeft, int oldTop, int oldRight,
                             int oldBottom)
  {
    updateSheetLayout();
    updateDownloaderPosition(Boolean.TRUE.equals(mSheetVisible.getValue()));
  }

  @Override
  public void onRoutingStart()
  {
    if (!mRoutingPlanController.showStartPointNotice())
    {
      mRoutingPlanController.setFullscreen(false);
      return;
    }

    if (!mRoutingPlanController.showRoutingDisclaimer())
      return;

    mRoutingPlanController.closeFloatingPanels();
    mRoutingPlanController.setFullscreen(false);
    RoutingController.get().start();
  }

  private void onDrivingOptionsBuildError()
  {
    new MaterialAlertDialogBuilder(requireContext(), R.style.MwmTheme_AlertDialog)
        .setTitle(R.string.unable_to_calc_alert_title)
        .setMessage(R.string.unable_to_calc_alert_subtitle)
        .setPositiveButton(R.string.settings, (dialog, which) -> DrivingOptionsActivity.start(requireActivity()))
        .setNegativeButton(R.string.cancel, null)
        .show();
  }
}
