package app.organicmaps.car.screens;

import android.content.Context;
import android.location.Location;
import androidx.annotation.DrawableRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.StringRes;
import androidx.annotation.VisibleForTesting;
import androidx.car.app.CarContext;
import androidx.car.app.CarToast;
import androidx.car.app.model.Action;
import androidx.car.app.model.ActionStrip;
import androidx.car.app.model.CarColor;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.Template;
import androidx.car.app.navigation.NavigationManager;
import androidx.car.app.navigation.NavigationManagerCallback;
import androidx.car.app.navigation.model.Destination;
import androidx.car.app.navigation.model.NavigationTemplate;
import androidx.car.app.navigation.model.Step;
import androidx.car.app.navigation.model.TravelEstimate;
import androidx.car.app.navigation.model.Trip;
import androidx.core.graphics.drawable.IconCompat;
import androidx.lifecycle.Lifecycle;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.R;
import app.organicmaps.car.screens.settings.DrivingOptionsScreen;
import app.organicmaps.car.util.Colors;
import app.organicmaps.car.util.ThemeUtils;
import app.organicmaps.car.util.UiHelpers;
import app.organicmaps.routing.NavigationService;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.car.RoutingUtils;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.car.screens.BaseMapScreen;
import app.organicmaps.sdk.location.LocationUtils;
import app.organicmaps.sdk.routing.FollowedTrackInfo;
import app.organicmaps.sdk.routing.JunctionInfo;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.routing.RoutingInfoListener;
import app.organicmaps.sdk.sound.TtsPlayer;
import app.organicmaps.sdk.util.Assert;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.sdk.util.log.Logger;
import java.util.List;
import java.util.Objects;

public class NavigationScreen extends BaseMapScreen implements RoutingController.Container, NavigationManagerCallback
{
  private static final String TAG = NavigationScreen.class.getSimpleName();

  public static final String MARKER = NavigationScreen.class.getSimpleName();

  private final boolean mIsDebug;
  @NonNull
  private final RoutingController mRoutingController;
  @NonNull
  private final NavigationManager mNavigationManager;
  @NonNull
  private final RoutingInfoListener mRoutingInfoListener = this::onRoutingInfoUpdated;
  @NonNull
  private final Runnable mTtsStateListener = this::invalidate;

  @NonNull
  private Trip mTrip = new Trip.Builder().setLoading(true).build();

  // This value is used to decide whether to display the "trip finished" toast or not
  // False: trip is finished -> show toast
  // True: navigation is cancelled by the user or host -> don't show toast
  private boolean mNavigationCancelled = false;

  private boolean mRouteSimulationEnabled = false;

  private NavigationScreen(@NonNull Builder builder)
  {
    super(builder.mCarContext, builder.mOrganicMapsContext, builder.mSurfaceRenderer);
    mIsDebug = builder.mIsDebug;
    mRoutingController = RoutingController.get();
    mNavigationManager = builder.mCarContext.getCarService(NavigationManager.class);
    setMarker(MARKER);
  }

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
    final NavigationTemplate.Builder builder = new NavigationTemplate.Builder();
    builder.setBackgroundColor(Colors.NAVIGATION_TEMPLATE_BACKGROUND);
    builder.setActionStrip(createActionStrip());
    builder.setMapActionStrip(
        UiHelpers.createMapActionStrip(getCarContext(), getSurfaceRenderer(), getLocationHelper()));

    final TravelEstimate destinationTravelEstimate = getDestinationTravelEstimate();
    if (destinationTravelEstimate != null)
      builder.setDestinationTravelEstimate(destinationTravelEstimate);

    final NavigationTemplate.NavigationInfo navigationInfo = getNavigationInfo();
    if (navigationInfo != null)
      builder.setNavigationInfo(navigationInfo);
    return builder.build();
  }

  @Override
  public void onStopNavigation()
  {
    // The host has already ended its navigation, so a location update must not reach updateTrip().
    mRoutingController.removeRoutingInfoListener(mRoutingInfoListener);
    // AndroidX also reports Stop while the session is destroyed; the phone keeps navigating then.
    UiThread.runLater(() -> {
      if (getLifecycle().getCurrentState() != Lifecycle.State.DESTROYED)
        stopNavigation(false);
    });
  }

  // A cached Stop action can outlive its screen, the trip that showed it and the session. AndroidX delivers
  // clicks regardless of the lifecycle; only the top screen is started.
  private void onStopClicked()
  {
    if (getLifecycle().getCurrentState().isAtLeast(Lifecycle.State.STARTED))
      stopNavigation(true);
  }

  // The host's Stop can arrive after the phone has taken over routing.
  private void stopNavigation(boolean deleteSavedRoute)
  {
    mNavigationCancelled = true;
    if (isTrackLeftToPhone())
    {
      finish();
      return;
    }
    mRoutingController.removeRoutingInfoListener(mRoutingInfoListener);
    mRoutingController.cancel(deleteSavedRoute);
    updateSpeedLimit(null);
  }

  /**
   * To verify your app's navigation functionality when you submit it to the Google Play Store, your app must implement
   * the NavigationManagerCallback.onAutoDriveEnabled callback. When this callback is called, your app must simulate
   * navigation to the chosen destination when the user begins navigation. Your app can exit this mode whenever
   * the lifecycle of the current Session reaches the Lifecycle.Event.ON_DESTROY state.
   * <a href="https://developer.android.com/training/cars/apps/navigation#simulating-navigation">More info</a>
   */
  @Override
  public void onAutoDriveEnabled()
  {
    // A track returned to the phone has no car route to simulate.
    if (isTrackLeftToPhone())
      return;
    Logger.i(TAG);
    if (mRouteSimulationEnabled)
      return;

    /// @todo Pass maxDistM from RouteSimulationProvider?
    /// Result speed between points will be in range (25, 50] km/h (for 1 second update interval).
    final double kMaxDistM = 13.9; // 13.9 m/s == 50 km/h
    final JunctionInfo[] points = Framework.nativeGetRouteJunctionPoints(kMaxDistM);
    if (points == null)
    {
      Logger.w(TAG, "Navigation has not started yet");
      return;
    }

    getLocationHelper().startNavigationSimulation(points);
    mRouteSimulationEnabled = true;
  }

  private void onAutodriveDisabled()
  {
    Logger.i(TAG);
    getLocationHelper().stopNavigationSimulation();
    mRouteSimulationEnabled = false;
  }

  @Override
  public void onNavigationCancelled()
  {
    if (!mNavigationCancelled)
      CarToast.makeText(getCarContext(), getCarContext().getString(R.string.trip_finished), CarToast.LENGTH_LONG)
          .show();
    finish();
  }

  @Override
  public void onNavigationStartFailed()
  {
    CarToast.makeText(getCarContext(), R.string.navigation_start_error, CarToast.LENGTH_LONG).show();
    getScreenManager().popToRoot();
    getScreenManager().push(new PlaceScreen.Builder(getCarContext(), getOrganicMapsContext(), getSurfaceRenderer())
                                .setMapObject(mRoutingController.getEndPoint())
                                .setAutoStart(false)
                                .setDebugMode(mIsDebug)
                                .build());
  }

  @Override
  public void onCreate(@NonNull LifecycleOwner owner)
  {
    super.onCreate(owner);
    Assert.debug(!isTrackLeftToPhone(), "Car navigation screen created for a track left to the phone");
    mRoutingController.attach(this);
    ThemeUtils.update(getCarContext(), getSurfaceRenderer().isRenderingActive());
    // The host's Stop is delivered inline: AndroidX ends its navigation before a posted callback runs.
    mNavigationManager.setNavigationManagerCallback(Runnable::run, this);
    mNavigationManager.navigationStarted();

    updateSpeedLimitSignType();
    mRoutingController.addRoutingInfoListener(mRoutingInfoListener);
    TtsPlayer.addStateChangedListener(mTtsStateListener);
    if (LocationUtils.checkFineLocationPermission(getCarContext()))
      NavigationService.startForegroundService(getCarContext());
    updateTrip(mRoutingController.getCachedRoutingInfo());
  }

  @Override
  public void onResume(@NonNull LifecycleOwner owner)
  {
    super.onResume(owner);
    if (isTrackLeftToPhone())
    {
      finish();
      return;
    }
    mRoutingController.attach(this);
    mRoutingController.restore();
  }

  @Override
  public void onDestroy(@NonNull LifecycleOwner owner)
  {
    super.onDestroy(owner);
    if (mRouteSimulationEnabled)
      onAutodriveDisabled();
    mRoutingController.removeRoutingInfoListener(mRoutingInfoListener);
    TtsPlayer.removeStateChangedListener(mTtsStateListener);

    if (mRoutingController.isNavigating())
      mRoutingController.onSaveState(this);
    mRoutingController.detach(this);
    // With the car renderer disabled the phone shows the map and updates the shared map style itself.
    if (getSurfaceRenderer().isRenderingActive())
      ThemeUtils.update(getCarContext(), true);
    mNavigationManager.navigationEnded();
    mNavigationManager.clearNavigationManagerCallback();
    updateSpeedLimit(null);
  }

  @NonNull
  private ActionStrip createActionStrip()
  {
    final Action.Builder stopActionBuilder = new Action.Builder();
    stopActionBuilder.setIcon(
        new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), R.drawable.ic_close)).build());
    stopActionBuilder.setOnClickListener(this::onStopClicked);

    final ActionStrip.Builder builder = new ActionStrip.Builder();
    if (mIsDebug)
      builder.addAction(createSimulateRouteAction());
    builder.addAction(createTtsAction());
    builder.addAction(UiHelpers.createSettingsActionForResult(this, getSurfaceRenderer(), this::onSettingsResult));
    builder.addAction(stopActionBuilder.build());
    return builder.build();
  }

  @Nullable
  private TravelEstimate getDestinationTravelEstimate()
  {
    if (mTrip.isLoading())
      return null;

    List<TravelEstimate> travelEstimates = mTrip.getDestinationTravelEstimates();
    if (travelEstimates.size() != 1)
      throw new RuntimeException("TravelEstimates size must be 1");

    return travelEstimates.get(0);
  }

  // Off a followed track the trip has no maneuver to show.
  @Nullable
  private NavigationTemplate.NavigationInfo getNavigationInfo()
  {
    final androidx.car.app.navigation.model.RoutingInfo.Builder builder =
        new androidx.car.app.navigation.model.RoutingInfo.Builder();

    if (mTrip.isLoading())
    {
      builder.setLoading(true);
      return builder.build();
    }

    final List<Step> steps = mTrip.getSteps();
    final List<TravelEstimate> stepsEstimates = mTrip.getStepTravelEstimates();
    if (steps.isEmpty())
      return null;

    builder.setCurrentStep(steps.get(0), Objects.requireNonNull(stepsEstimates.get(0).getRemainingDistance()));
    if (steps.size() > 1)
      builder.setNextStep(steps.get(1));

    return builder.build();
  }

  private void onSettingsResult(@Nullable Object result)
  {
    if (result == null || result != DrivingOptionsScreen.DRIVING_OPTIONS_RESULT_CHANGED)
      return;

    // TODO (AndrewShkrob): Need to rebuild the route with updated driving options
    Logger.d(TAG, "Driving options changed");
  }

  @NonNull
  private Action createTtsAction()
  {
    final TtsPlayer.State state = TtsPlayer.getState();

    @DrawableRes
    final int imgRes = state == TtsPlayer.State.READY_ON ? R.drawable.ic_voice_on : R.drawable.ic_voice_off;
    final CarIcon.Builder iconBuilder = new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), imgRes));
    if (!state.isReady())
      iconBuilder.setTint(CarColor.SECONDARY);

    return new Action.Builder().setIcon(iconBuilder.build()).setOnClickListener(this::onTtsActionClicked).build();
  }

  private void onTtsActionClicked()
  {
    switch (TtsPlayer.getState())
    {
    case READY_ON:
    case READY_OFF: TtsPlayer.setEnabled(!TtsPlayer.isEnabled()); return;
    case UNAVAILABLE:
    case NEEDS_LANGUAGE: showVoiceUnavailableToast(); return;
    default:
      // INITIALIZING — transient, silent.
    }
  }

  // The car can't open phone settings, so surface the recovery hint as a toast.
  private void showVoiceUnavailableToast()
  {
    CarToast.makeText(getCarContext(), R.string.pref_tts_unavailable, CarToast.LENGTH_SHORT).show();
  }

  @NonNull
  private Action createSimulateRouteAction()
  {
    final Action.Builder simulateRouteActionBuilder = new Action.Builder();
    simulateRouteActionBuilder.setTitle(mRouteSimulationEnabled ? "Stop simulation" : "Simulate Route");
    simulateRouteActionBuilder.setBackgroundColor(CarColor.RED);
    simulateRouteActionBuilder.setFlags(Action.FLAG_PRIMARY);
    simulateRouteActionBuilder.setOnClickListener(() -> {
      if (mRouteSimulationEnabled)
        onAutodriveDisabled();
      else
        onAutoDriveEnabled();
      invalidate();
    });
    return simulateRouteActionBuilder.build();
  }

  private void onRoutingInfoUpdated(@Nullable RoutingInfo info)
  {
    if (info != null)
      updateTrip(info);
    else if (!isTrackLeftToPhone())
      updateSpeedLimit(null); // Guidance stays visible during a temporary location outage.
  }

  private void updateTrip(@Nullable RoutingInfo info)
  {
    // A guidance callback can arrive after the phone takes over routing.
    if (isTrackLeftToPhone())
      return;
    mTrip = RoutingUtils.createTrip(getCarContext(), info, mRoutingController.getEndPoint(), getTrackDestination(),
                                    Colors.DISTANCE);
    mNavigationManager.updateTrip(mTrip);
    updateSpeedLimit(info);
    invalidate();
  }

  @Nullable
  private Destination getTrackDestination()
  {
    final FollowedTrackInfo track = mRoutingController.getFollowedTrackInfo();
    return track == null ? null : createTrackDestination(getCarContext(), track);
  }

  // A followed track has no Finish mark to name the destination. The endpoint label tells
  // a reversed or section-ended track apart, so the track name goes to the address.
  @VisibleForTesting
  @NonNull
  static Destination createTrackDestination(@NonNull Context context, @NonNull FollowedTrackInfo track)
  {
    return new Destination.Builder()
        .setName(context.getString(getTrackEndpointLabel(track)))
        .setAddress(track.getName())
        .build();
  }

  // Keep in sync with RoutePointLabels.trackDestination(), the endpoint label of the phone's route planner.
  @VisibleForTesting
  @StringRes
  static int getTrackEndpointLabel(@NonNull FollowedTrackInfo track)
  {
    if (track.endsAtGap())
      return track.isReversed() ? R.string.navigate_track_section_start : R.string.navigate_track_section_finish;
    return track.isReversed() ? R.string.navigate_track_start : R.string.navigate_track_finish;
  }

  // Track previews and walking or cycling tracks are not shown on the car.
  private boolean isTrackLeftToPhone()
  {
    return mRoutingController.isFollowingTrack() && !mRoutingController.isVehicleNavigation();
  }

  private void updateSpeedLimit(@Nullable RoutingInfo info)
  {
    updateSpeedLimit(getSurfaceRenderer(), mRoutingController.isNavigating(), info);
  }

  private void updateSpeedLimitSignType()
  {
    final Location location = getLocationHelper().getSavedLocation();
    @Framework.SpeedLimitSignType
    int type = Framework.SpeedLimitSignType.VIENNA;
    if (location != null)
      type = Framework.nativeGetSpeedLimitSignType(location.getLatitude(), location.getLongitude());
    else
    {
      final MapObject startPoint = mRoutingController.getStartPoint();
      if (startPoint != null)
        type = Framework.nativeGetSpeedLimitSignType(startPoint.getLat(), startPoint.getLon());
    }
    getSurfaceRenderer().setSpeedLimitSignType(type);
  }

  @VisibleForTesting
  static void updateSpeedLimit(@NonNull Renderer renderer, boolean navigating, @Nullable RoutingInfo info)
  {
    renderer.setCurrentSpeed(StringUtils.nativeFormatSpeed(
                                 navigating && info != null && info.currentSpeedMps >= 0 ? info.currentSpeedMps : 0),
                             StringUtils.nativeGetLocalizedSpeedUnits());
    renderer.setSpeedLimit(navigating && info != null && info.speedLimitMps > 0
                               ? StringUtils.nativeFormatSpeed(info.speedLimitMps)
                               : null);
    renderer.setAlertForced(navigating && info != null && info.isSpeedCamLimitExceeded());
  }

  /**
   * A builder of {@link NavigationScreen}.
   */
  public static final class Builder
  {
    @NonNull
    private final CarContext mCarContext;
    @NonNull
    private final OrganicMaps mOrganicMapsContext;
    @NonNull
    private final Renderer mSurfaceRenderer;
    private boolean mIsDebug;

    public Builder(@NonNull final CarContext carContext, @NonNull OrganicMaps organicMapsContext,
                   @NonNull final Renderer surfaceRenderer)
    {
      mCarContext = carContext;
      mOrganicMapsContext = organicMapsContext;
      mSurfaceRenderer = surfaceRenderer;
    }

    @NonNull
    public Builder setDebugMode(boolean isDebug)
    {
      mIsDebug = isDebug;
      return this;
    }

    @NonNull
    public NavigationScreen build()
    {
      return new NavigationScreen(this);
    }
  }
}
