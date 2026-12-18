package app.organicmaps.routing;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.content.Context;
import android.content.res.Resources;
import android.graphics.Typeface;
import android.graphics.drawable.Drawable;
import android.os.Bundle;
import android.text.Spannable;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.TextUtils;
import android.text.style.AbsoluteSizeSpan;
import android.text.style.ForegroundColorSpan;
import android.text.style.StyleSpan;
import android.text.style.TypefaceSpan;
import android.view.View;
import android.widget.TextView;
import android.widget.Toast;
import androidx.annotation.IdRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.content.ContextCompat;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.MwmActivity;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.bookmarks.data.DistanceAndAzimut;
import app.organicmaps.sdk.routing.FollowTrackResult;
import app.organicmaps.sdk.routing.FollowedTrackInfo;
import app.organicmaps.sdk.routing.RouteAltitudeData;
import app.organicmaps.sdk.routing.RouteMarkData;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.routing.TransitRouteInfo;
import app.organicmaps.sdk.routing.TransitStepInfo;
import app.organicmaps.sdk.util.Distance;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.util.ThemeUtils;
import app.organicmaps.util.UiUtils;
import app.organicmaps.util.Utils;
import app.organicmaps.widget.RoutingProgressButton;
import app.organicmaps.widget.recycler.DotDividerItemDecoration;
import app.organicmaps.widget.recycler.MultilineLayoutManager;
import com.google.android.material.progressindicator.LinearProgressIndicator;
import java.util.LinkedList;
import java.util.List;

final class RoutingBottomMenuController
{
  enum StartState
  {
    ENABLED,
    DISABLED,
    BUILDING
  }

  private static final String STATE_ALTITUDE_CHART_SHOWN = "altitude_chart_shown";
  private static final String STATE_ERROR = "error";
  private static final float SAVE_BUTTON_DISABLED_ALPHA = 0.5f;

  @NonNull
  private final Activity mContext;
  @NonNull
  private final View mTimeElevationLine;
  @NonNull
  private final View mAltitudeChartFrame;
  @NonNull
  private final View mTransitTime;
  @NonNull
  private final TextView mError;
  @NonNull
  private final RoutingProgressButton mStart;
  @NonNull
  private final View mWaterProgressContainer;
  @NonNull
  private final LinearProgressIndicator mWaterProgress;
  @NonNull
  private final View mAltitudeChart;
  @NonNull
  private final RouteElevationChartController mRouteElevationChartController;
  @NonNull
  private final TextView mTime;
  @NonNull
  private final TextView mAltitudeDifference;
  @NonNull
  private final TextView mTimeVehicle;
  @NonNull
  private final TextView mTimeRuler;

  @Nullable
  private final TextView mArrival;
  @NonNull
  private final DotDividerItemDecoration mTransitViewDecorator;
  @NonNull
  private final TransitStepAdapter mTransitAdapter;
  // Compact leg-badge strip; tapping it (or the summary row above) opens the full-screen per-leg details.
  @NonNull
  private final RecyclerView mTransitRecyclerView;
  @NonNull
  private final View mSaveButton;
  @Nullable
  private final View mManageRoutePanel;
  @Nullable
  private ManageRouteController mManageRouteController;

  @NonNull
  private final RoutingBottomMenuListener mListener;
  @Nullable
  private Runnable mVisibilityChangedCallback;
  @NonNull
  private StartState mStartState = StartState.DISABLED;

  @NonNull
  static RoutingBottomMenuController newInstance(@NonNull Activity activity, @NonNull View frame,
                                                 @NonNull View chartPanel,
                                                 @Nullable RecyclerView.Adapter<?> headerAdapter,
                                                 @NonNull RoutingBottomMenuListener listener)
  {
    // Chart-related ids live inside the chartPanel view tree (it is inflated standalone and hosted by the
    // route-list ConcatAdapter header), so they must be resolved from chartPanel rather than from frame.
    View timeElevationLine = chartPanel.findViewById(R.id.time_elevation_line);
    View transitTime = chartPanel.findViewById(R.id.transit_time);
    TextView rulerTime = chartPanel.findViewById(R.id.time_ruler);
    TextView error = (TextView) getViewById(activity, frame, R.id.error);
    RoutingProgressButton start = (RoutingProgressButton) getViewById(activity, frame, R.id.start);
    View waterProgressContainer = getViewById(activity, frame, R.id.water_progress_container);
    View altitudeChart = chartPanel.findViewById(R.id.altitude_chart);
    TextView time = chartPanel.findViewById(R.id.time);
    TextView timeVehicle = chartPanel.findViewById(R.id.time_vehicle);
    TextView altitudeDifference = chartPanel.findViewById(R.id.altitude_difference);
    TextView arrival = (TextView) getViewById(activity, frame, R.id.arrival);
    View saveButton = getViewById(activity, frame, R.id.btn__save);
    return new RoutingBottomMenuController(activity, chartPanel, timeElevationLine, transitTime, rulerTime, error,
                                           start, waterProgressContainer, altitudeChart, time, altitudeDifference,
                                           timeVehicle, arrival, saveButton, headerAdapter, listener);
  }

  @NonNull
  private static View getViewById(@NonNull Activity activity, @NonNull View frame, @IdRes int resourceId)
  {
    View view = frame.findViewById(resourceId);
    return view == null ? activity.findViewById(resourceId) : view;
  }

  private RoutingBottomMenuController(@NonNull Activity context, @NonNull View altitudeChartFrame,
                                      @NonNull View timeElevationLine, @NonNull View transitTime,
                                      @NonNull TextView rulerTime, @NonNull TextView error,
                                      @NonNull RoutingProgressButton start, @NonNull View waterProgressContainer,
                                      @NonNull View altitudeChart, @NonNull TextView time,
                                      @NonNull TextView altitudeDifference, @NonNull TextView timeVehicle,
                                      @Nullable TextView arrival, @NonNull View saveButton,
                                      @Nullable RecyclerView.Adapter<?> headerAdapter,
                                      @NonNull RoutingBottomMenuListener listener)
  {
    mContext = context;
    mAltitudeChartFrame = altitudeChartFrame;
    mTimeElevationLine = timeElevationLine;
    mTransitTime = transitTime;
    mTimeRuler = rulerTime;
    mError = error;
    mStart = start;
    mWaterProgressContainer = waterProgressContainer;
    mWaterProgress = waterProgressContainer.findViewById(R.id.water_progress);
    mAltitudeChart = altitudeChart;
    mRouteElevationChartController = new RouteElevationChartController(mAltitudeChart);
    mRouteElevationChartController.setListener(new RouteElevationChartController.ElevationSelectionListener() {
      @Override
      public void onElevationPointSelected(double distanceMeters)
      {
        Framework.nativeRouteSetElevationActivePoint(distanceMeters, true /* keepInView */);
      }

      @Override
      public void onElevationPointDeselected()
      {
        Framework.nativeRouteRemoveElevationActivePoint();
      }

      @Override
      public void onElevationSelectionFinished(double distanceMeters)
      {
        if (RoutingController.get().isFollowingTrack())
          updateFollowedTrackEntry(distanceMeters);
      }
    });
    mTime = time;
    mAltitudeDifference = altitudeDifference;
    mTimeVehicle = timeVehicle;
    mArrival = arrival;
    mSaveButton = saveButton;
    mListener = listener;
    int dividerRes = ThemeUtils.getResource(mContext, R.attr.transitStepDivider);
    Drawable dividerDrawable = ContextCompat.getDrawable(mContext, dividerRes);
    Resources res = mContext.getResources();
    mTransitViewDecorator =
        new DotDividerItemDecoration(dividerDrawable, res.getDimensionPixelSize(R.dimen.margin_base),
                                     res.getDimensionPixelSize(R.dimen.margin_half));
    mManageRoutePanel = mContext.findViewById(R.id.manage_route_panel);
    if (mManageRoutePanel != null)
    {
      mManageRouteController =
          new ManageRouteController(mManageRoutePanel, headerAdapter, new ManageRouteController.ManageRouteCallback() {
            @Override
            public void onAddStop()
            {
              final RoutingController controller = RoutingController.get();
              if (controller.getStartPoint() == null || controller.getEndPoint() == null)
                return;
              if (Framework.nativeIsRoutePointsLimitReached())
              {
                ((MwmActivity) mContext).onStopPointLimitReached();
                return;
              }
              controller.waitForPoiPickToAppend();
              openSearchForRoutePick();
            }
            @Override
            public void onOpenRouteSearch()
            {
              openSearchForRoutePick();
            }
          });
    }
    mSaveButton.setOnClickListener(v -> saveRoute());
    mStart.setEnabled(false);
    mStart.setOnClickListener(v -> {
      // Ignore the event if the back and start buttons are pressed at the same time.
      // https://github.com/organicmaps/organicmaps/issues/6628
      if (RoutingController.get().isPlanning())
        mListener.onRoutingStart();
    });
    mTransitRecyclerView = altitudeChartFrame.findViewById(R.id.transit_recycler_view);
    mTransitAdapter = new TransitStepAdapter();
    mTransitRecyclerView.setLayoutManager(new MultilineLayoutManager(mAltitudeChartFrame.getLayoutDirection()));
    mTransitRecyclerView.setNestedScrollingEnabled(false);
    mTransitRecyclerView.addItemDecoration(mTransitViewDecorator);
    mTransitRecyclerView.setAdapter(mTransitAdapter);
    // Clickable only for public transport; ruler routes reuse the tile without per-leg details.
    mTransitTime.setOnClickListener(v -> TransitDetailsActivity.start(mContext));
    mTransitTime.setClickable(false);
  }

  private void openSearchForRoutePick()
  {
    ((MwmActivity) mContext).showSearch("");
  }

  void setVisibilityChangedCallback(@Nullable Runnable callback)
  {
    mVisibilityChangedCallback = callback;
  }

  private void notifyVisibilityChanged()
  {
    if (mVisibilityChangedCallback != null)
      mVisibilityChangedCallback.run();
  }

  void showAltitudeChartAndRoutingDetails()
  {
    UiUtils.hide(mError, mAltitudeChart, mTimeElevationLine);

    final RoutingController controller = RoutingController.get();
    // A followed track keeps its altitudes with every profile.
    if (controller.isFollowingTrack() || (!controller.isVehicleRouterType() && !controller.isMeasurementRouterType()))
      showRouteAltitudeChart();
    showRoutingDetails();
    UiUtils.show(mAltitudeChartFrame);
    notifyVisibilityChanged();
    refreshManageRoute();
  }

  void updateSaveButton()
  {
    // A followed track is already a saved track: don't offer saving it as another one (the core
    // guards SaveRoute anyway).
    UiUtils.showIf(!RoutingController.get().isFollowingTrack(), mSaveButton);
    setSaveButtonEnabled(RoutingController.get().isBuilt() && !RoutingController.get().isRouteSaved());
  }

  // Keeps the enabled flag and the dimming in sync so a saved (disabled) button is always restored on rebuild.
  private void setSaveButtonEnabled(boolean enabled)
  {
    mSaveButton.setEnabled(enabled);
    mSaveButton.setAlpha(enabled ? 1.0f : SAVE_BUTTON_DISABLED_ALPHA);
  }

  void refreshManageRoute()
  {
    if (mManageRouteController != null)
      mManageRouteController.refresh();
  }

  void hideAltitudeChartAndRoutingDetails()
  {
    UiUtils.hide(mAltitudeChart, mTimeVehicle, mTimeElevationLine, mTransitTime, mTimeRuler, mTransitRecyclerView);
    notifyVisibilityChanged();
  }

  @SuppressLint("SetTextI18n")
  void showTransitInfo(@NonNull TransitRouteInfo info)
  {
    refreshManageRoute();
    hideAltitudeChartAndRoutingDetails();
    UiUtils.hide(mError, mTimeElevationLine, mTimeVehicle);
    setStartState(StartState.DISABLED);

    // The whole tile is one tap target that opens the details: total duration, walking distance, leg strip.
    mTransitAdapter.setItems(info.getTransitSteps());
    ((TextView) mTransitTime.findViewById(R.id.total_time))
        .setText(StringUtils.nativeFormatRoutingDuration(info.getTotalTime()));
    TextView walkView = mTransitTime.findViewById(R.id.total_walk_distance);
    UiUtils.showIf(info.getTotalPedestrianTimeInSec() > 0, walkView, mTransitTime.findViewById(R.id.pedestrian_icon));
    walkView.setText(info.getTotalPedestrianDistance() + " " + info.getTotalPedestrianDistanceUnits());
    mTransitTime.setClickable(true);
    UiUtils.show(mTransitTime, mTransitRecyclerView, mTransitTime.findViewById(R.id.transit_topline));

    notifyVisibilityChanged();
  }

  @SuppressLint("SetTextI18n")
  void showRulerInfo(@NonNull RouteMarkData[] points, Distance totalLength)
  {
    mTimeRuler.setSingleLine(true);
    refreshManageRoute();
    UiUtils.hide(mError, mTimeVehicle, mTimeElevationLine, mAltitudeChart);
    setStartState(StartState.DISABLED);
    hideAltitudeChartAndRoutingDetails();
    UiUtils.show(mAltitudeChartFrame, mTimeRuler);

    // The tile is shared with public transport routing, but a straight-line ruler route has no per-leg
    // details, so make it inert and hide the summary top line. Only the (waypoint) strip is meaningful.
    mTransitTime.setClickable(false);
    UiUtils.hide(mTransitTime.findViewById(R.id.transit_topline));

    if (points.length > 2)
    {
      UiUtils.show(mTransitTime, mTransitRecyclerView);
      mTransitAdapter.setItems(pointsToRulerSteps(points));
    }
    else
      UiUtils.hide(mTransitTime, mTransitRecyclerView); // Show only distance between start and finish
    mTimeRuler.setText(mContext.getString(R.string.placepage_distance) + ": " + totalLength.mDistanceStr + " "
                       + totalLength.getUnitsStr(mContext));
    notifyVisibilityChanged();
  }

  void showWaterInfo()
  {
    refreshManageRoute();
    hideAltitudeChartAndRoutingDetails();
    UiUtils.hide(mError);
    setStartState(StartState.DISABLED);
    final Distance[] distances = app.organicmaps.sdk.routing.WaterRouting.getDistances();
    if (distances == null)
      return;
    String text = mContext.getString(R.string.water_distance, distances[0].toString(mContext));
    if (distances[1].mDistance > 0)
      text += "\n" + mContext.getString(R.string.water_land_gaps, distances[1].toString(mContext)) + "\n"
            + mContext.getString(R.string.water_total_distance, distances[2].toString(mContext));
    mTimeRuler.setSingleLine(false);
    if (!app.organicmaps.sdk.routing.WaterRouting.isShortestConfirmed())
      text += "\n" + mContext.getString(R.string.water_shortest_unconfirmed);
    mTimeRuler.setMaxLines(5);
    mTimeRuler.setText(text);
    UiUtils.show(mAltitudeChartFrame, mTimeRuler);
    notifyVisibilityChanged();
  }

  private List<TransitStepInfo> pointsToRulerSteps(RouteMarkData[] points)
  {
    List<TransitStepInfo> transitSteps = new LinkedList<>();
    for (int i = 1; i < points.length; i++)
    {
      RouteMarkData segmentStart = points[i - 1];
      RouteMarkData segmentEnd = points[i];
      DistanceAndAzimut dist = Framework.nativeGetDistanceAndAzimuthFromLatLon(segmentStart.mLat, segmentStart.mLon,
                                                                               segmentEnd.mLat, segmentEnd.mLon, 0);
      if (i > 1)
        transitSteps.add(TransitStepInfo.intermediatePoint(i - 2));
      transitSteps.add(
          TransitStepInfo.ruler(dist.getDistance().mDistanceStr, dist.getDistance().getUnitsStr(mContext)));
    }

    return transitSteps;
  }

  // Single entry point for the Start button state and Water calculation indicator.
  void setStartState(@NonNull StartState state)
  {
    updateModeControls();
    if (state == mStartState)
      return;
    resetBuildProgress();
    mStartState = state;
    mStart.setEnabled(state == StartState.ENABLED);
    notifyVisibilityChanged();
  }

  void updateModeControls()
  {
    final RoutingController controller = RoutingController.get();
    UiUtils.showIf(!controller.isWaterRouterType(), mStart);
    UiUtils.showIf(controller.isWaterRouterType() && controller.isBuilding(), mWaterProgressContainer);
  }

  void setBuildProgress(int progress)
  {
    mStart.setBuildProgress(progress);
    if (progress > 0)
    {
      mWaterProgress.setIndeterminate(false);
      mWaterProgress.setProgressCompat(Math.min(progress, 99), false);
    }
  }

  // Explicit reset covers the rebuild-during-build case where setStartState(BUILDING) early-returns
  // (state unchanged) and would not zero the fill on its own.
  void resetBuildProgress()
  {
    mStart.setBuildProgress(0);
    UiUtils.hide(mWaterProgressContainer);
    mWaterProgress.setIndeterminate(false);
    mWaterProgress.setProgressCompat(0, false);
    mWaterProgress.setIndeterminate(true);
    updateModeControls();
  }

  private void showError(@NonNull String message)
  {
    UiUtils.hide(mAltitudeChartFrame);
    mError.setText(message);
    mError.setVisibility(View.VISIBLE);
    setStartState(StartState.DISABLED);
    notifyVisibilityChanged();
  }

  void saveRoutingPanelState(@NonNull Bundle outState)
  {
    outState.putBoolean(STATE_ALTITUDE_CHART_SHOWN, UiUtils.isVisible(mAltitudeChartFrame));
    if (UiUtils.isVisible(mError))
      outState.putString(STATE_ERROR, mError.getText().toString());
  }

  void restoreRoutingPanelState(@NonNull Bundle state)
  {
    if (state.getBoolean(STATE_ALTITUDE_CHART_SHOWN))
    {
      if (RoutingController.get().isTransitType())
      {
        TransitRouteInfo info = RoutingController.get().getCachedTransitInfo();
        if (info != null)
          showTransitInfo(info);
      }
      else if (RoutingController.get().isWaterRouterType())
      {
        showWaterInfo();
      }
      else if (RoutingController.get().isRulerRouterType())
      {
        RoutingInfo routingInfo = RoutingController.get().getCachedRoutingInfo();
        if (routingInfo != null)
          showRulerInfo(Framework.nativeGetRoutePoints(), routingInfo.distToTarget);
      }
      else if (RoutingController.get().isBuilt())
      {
        setStartState(StartState.ENABLED);
        showAltitudeChartAndRoutingDetails();
      }
    }

    String error = state.getString(STATE_ERROR);
    if (!TextUtils.isEmpty(error))
      showError(error);
  }

  private void showRouteAltitudeChart()
  {
    hideAltitudeChartAndRoutingDetails();
    final RouteAltitudeData data = Framework.nativeGetRouteAltitudeData();
    if (data == null || data.getSize() == 0)
    {
      mRouteElevationChartController.clearSelection();
      Framework.nativeRouteRemoveElevationActivePoint();
      mRouteElevationChartController.setData(null);
      UiUtils.hide(mAltitudeChart, mTimeElevationLine);
      return;
    }
    // Every pick on a track chart rebuilds the route, which resets the zoom, so a track preview offers none.
    mRouteElevationChartController.setZoomEnabled(!RoutingController.get().isFollowingTrack());
    mRouteElevationChartController.setData(data);
    final int formatResId =
        StringUtils.isRtl() ? R.string.route_ascent_descent_format_rtl : R.string.route_ascent_descent_format_ltr;
    final String ascent = Framework.nativeFormatAltitude(data.getTotalAscent());
    final String descent = Framework.nativeFormatAltitude(data.getTotalDescent());
    mAltitudeDifference.setText(mContext.getString(formatResId, ascent, descent));
    UiUtils.show(mAltitudeDifference, mAltitudeChart);
    restoreElevationActivePoint();
  }

  // A track preview selects the point the track is entered at. A closing place page deselects the map marker, so it is
  // set again whenever the panel is shown.
  void restoreElevationActivePoint()
  {
    if (!UiUtils.isVisible(mAltitudeChart))
      return;
    final FollowedTrackInfo track = RoutingController.get().getFollowedTrackInfo();
    final double distance;
    if (track != null && !mRouteElevationChartController.isUserSelecting())
    {
      // Keep the exact entry for the map because the chart highlight uses a float.
      distance = track.getEntryDistanceMeters();
      mRouteElevationChartController.select(distance);
    }
    else
      distance = mRouteElevationChartController.getSelectedDistance();
    if (!Double.isNaN(distance))
      Framework.nativeRouteSetElevationActivePoint(distance, false /* keepInView */);
  }

  private void updateFollowedTrackEntry(double distanceMeters)
  {
    final FollowTrackResult result = RoutingController.get().updateFollowedTrackEntryAt(distanceMeters);
    if (result == FollowTrackResult.Ok)
      return;
    Utils.showFollowTrackError(mContext, result);
    // A rejected point keeps the preview's entry: move the marker back onto it.
    restoreElevationActivePoint();
  }

  private void showRoutingDetails()
  {
    final RoutingInfo rinfo = RoutingController.get().getCachedRoutingInfo();
    if (rinfo == null)
    {
      UiUtils.hide(mTimeElevationLine, mTimeVehicle);
      return;
    }

    Spanned spanned = makeSpannedRoutingDetails(mContext, rinfo);
    // The elevation line carries the time next to the chart's ascent/descent; a route without elevation data, such as
    // a car route, uses the standalone line.
    if (!UiUtils.isVisible(mAltitudeChart))
    {
      hideAltitudeChartAndRoutingDetails();
      UiUtils.show(mTimeVehicle);
      mTimeVehicle.setText(spanned);
    }
    else
    {
      UiUtils.show(mTimeElevationLine);
      mTime.setText(spanned);
    }

    if (mArrival != null)
    {
      String arrivalTime = Utils.formatArrivalTime(mContext, rinfo.totalTimeInSeconds);
      mArrival.setText(arrivalTime);
    }
  }

  @NonNull
  private static Spanned makeSpannedRoutingDetails(@NonNull Context context, @NonNull RoutingInfo routingInfo)

  {
    String time = StringUtils.nativeFormatRoutingDuration(routingInfo.totalTimeInSeconds);

    SpannableStringBuilder builder = new SpannableStringBuilder();
    initTimeBuilderSequence(context, time, builder);

    String dot = "\u00A0• ";
    initDotBuilderSequence(context, dot, builder);

    initDistanceBuilderSequence(context, routingInfo.distToTarget.toString(context), builder);

    return builder;
  }

  private static void initTimeBuilderSequence(@NonNull Context context, @NonNull CharSequence time,
                                              @NonNull SpannableStringBuilder builder)
  {
    builder.append(time);

    builder.setSpan(new TypefaceSpan(context.getResources().getString(R.string.robotoMedium)), 0, builder.length(),
                    Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
    builder.setSpan(
        new AbsoluteSizeSpan(context.getResources().getDimensionPixelSize(R.dimen.text_size_routing_number)), 0,
        builder.length(), Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
    builder.setSpan(new StyleSpan(Typeface.BOLD), 0, builder.length(), Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
    builder.setSpan(new ForegroundColorSpan(ThemeUtils.getColor(context, android.R.attr.textColorPrimary)), 0,
                    builder.length(), Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
  }

  private static void initDotBuilderSequence(@NonNull Context context, @NonNull String dot,
                                             @NonNull SpannableStringBuilder builder)
  {
    builder.append(dot);
    builder.setSpan(new TypefaceSpan(context.getResources().getString(R.string.robotoMedium)),
                    builder.length() - dot.length(), builder.length(), Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
    builder.setSpan(
        new AbsoluteSizeSpan(context.getResources().getDimensionPixelSize(R.dimen.text_size_routing_number)),
        builder.length() - dot.length(), builder.length(), Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
    builder.setSpan(new ForegroundColorSpan(ThemeUtils.getColor(context, R.attr.secondary)),
                    builder.length() - dot.length(), builder.length(), Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
  }

  private static void initDistanceBuilderSequence(@NonNull Context context, @NonNull String arrivalTime,
                                                  @NonNull SpannableStringBuilder builder)
  {
    builder.append(arrivalTime);
    builder.setSpan(new TypefaceSpan(context.getResources().getString(R.string.robotoMedium)),
                    builder.length() - arrivalTime.length(), builder.length(), Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
    builder.setSpan(
        new AbsoluteSizeSpan(context.getResources().getDimensionPixelSize(R.dimen.text_size_routing_number)),
        builder.length() - arrivalTime.length(), builder.length(), Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
    builder.setSpan(new StyleSpan(Typeface.NORMAL), builder.length() - arrivalTime.length(), builder.length(),
                    Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
    builder.setSpan(new ForegroundColorSpan(ThemeUtils.getColor(context, android.R.attr.textColorPrimary)),
                    builder.length() - arrivalTime.length(), builder.length(), Spannable.SPAN_EXCLUSIVE_EXCLUSIVE);
  }

  private void saveRoute()
  {
    if (!RoutingController.get().isBuilt())
      return;
    // Clear elevation preview marker before saving.
    mRouteElevationChartController.clearSelection();
    Framework.nativeRouteRemoveElevationActivePoint();
    if (!Framework.nativeSaveRoute())
    {
      Toast.makeText(mContext, R.string.routing_save_route_error, Toast.LENGTH_SHORT).show();
      return;
    }
    RoutingController.get().setRouteSaved();
    setSaveButtonEnabled(false);
  }
}
