package app.organicmaps.car;

import android.content.Intent;
import android.content.res.Configuration;
import android.location.Location;
import androidx.annotation.CallSuper;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.Session;
import androidx.car.app.SessionInfo;
import androidx.lifecycle.DefaultLifecycleObserver;
import androidx.lifecycle.Lifecycle;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.screens.NavigationScreen;
import app.organicmaps.car.screens.PlaceScreen;
import app.organicmaps.car.screens.download.DownloadMapsScreen;
import app.organicmaps.car.screens.download.DownloadMapsScreenBuilder;
import app.organicmaps.car.screens.download.DownloaderHelpers;
import app.organicmaps.car.util.IntentUtils;
import app.organicmaps.car.util.ThemeUtils;
import app.organicmaps.car.util.UserActionRequired;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.MapsReadiness;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.PlacePageActivationListener;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.car.CarSensorsManager;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.car.renderer.RendererFactory;
import app.organicmaps.sdk.car.screens.BaseMapScreen;
import app.organicmaps.sdk.display.DisplayManager;
import app.organicmaps.sdk.display.DisplayType;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.location.LocationListener;
import app.organicmaps.sdk.location.LocationState;
import app.organicmaps.sdk.location.LocationUtils;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.sdk.util.log.Logger;
import app.organicmaps.sdk.widget.placepage.PlacePageData;
import java.util.ArrayDeque;
import java.util.Objects;
import java.util.Queue;

public abstract class CarAppSessionBase
    extends Session implements DefaultLifecycleObserver, LocationState.ModeChangeListener, PlacePageActivationListener
{
  @NonNull
  private static final String TAG = CarAppSessionBase.class.getSimpleName();

  @NonNull
  protected final OrganicMaps mOrganicMapsContext;
  @NonNull
  protected final SessionInfo mSessionInfo;
  @NonNull
  protected final DisplayManager mDisplayManager;
  protected final boolean mIsDebug;
  @SuppressWarnings("NotNullFieldNotInitialized")
  @NonNull
  protected ScreenManager mScreenManager;
  @SuppressWarnings("NotNullFieldNotInitialized")
  @NonNull
  protected Renderer mSurfaceRenderer;
  @SuppressWarnings("NotNullFieldNotInitialized")
  @NonNull
  private CarSensorsManager mSensorsManager;

  @NonNull
  private final LocationListener mSpeedLocationListener = this::updateSpeed;
  private boolean mSpeedLimitSignTypeInitialized;
  private boolean mCarDisplayActive;
  @NonNull
  private final MapsReadiness mMapsReadiness;
  private final Queue<Intent> mPendingIntents = new ArrayDeque<>();
  @Nullable
  private MapObject mPendingPlace;
  private boolean mRestoreRoutePending;
  @SuppressWarnings("NotNullFieldNotInitialized")
  @NonNull
  private CarRegionDownloadPrompt mRegionDownloadPrompt;
  @NonNull
  private final Runnable mCarDisplayWhenReady = this::onCarDisplayReady;
  @NonNull
  private final Runnable mIntentWhenReady = this::processPendingIntents;
  @NonNull
  private final Runnable mPlaceWhenReady = this::showPendingPlace;
  @NonNull
  private final RoutingController.NavigationStateListener mNavigationStateListener =
      active -> onNavigationStateChanged();
  private final DefaultLifecycleObserver mScreenClosedObserver = new DefaultLifecycleObserver() {
    @Override
    public void onDestroy(@NonNull LifecycleOwner owner)
    {
      // Screen result callbacks can finish or push another screen during removal.
      UiThread.runLater(CarAppSessionBase.this::resumeAfterScreenClosed);
    }
  };

  public CarAppSessionBase(@NonNull OrganicMaps organicMapsContext, @NonNull DisplayManager displayManager,
                           @NonNull SessionInfo sessionInfo, boolean isDebug)
  {
    mOrganicMapsContext = organicMapsContext;
    mMapsReadiness = organicMapsContext.getMapsReadiness();
    mSessionInfo = sessionInfo;
    mDisplayManager = displayManager;
    mIsDebug = isDebug;
    getLifecycle().addObserver(this);
  }

  @CallSuper
  @Override
  public void onCreate(@NonNull LifecycleOwner owner)
  {
    Logger.d(TAG);
    mScreenManager = getCarContext().getCarService(ScreenManager.class);
    mRegionDownloadPrompt = new CarRegionDownloadPrompt(
        getCarContext(), mOrganicMapsContext, mDisplayManager,
        () -> isCarDisplayReady() && mMapsReadiness.isReady() && !mRestoreRoutePending, mScreenClosedObserver);
    // A car surface can report its first viewport before the host starts the session.
    setViewportObservationEnabled(mDisplayManager.isCarDisplayUsed());
    mSurfaceRenderer =
        RendererFactory.create(getCarContext(), mDisplayManager, mOrganicMapsContext.getLocationHelper(), owner);
    mSensorsManager = new CarSensorsManager(getCarContext(), mOrganicMapsContext.getSensorHelper(),
                                            mOrganicMapsContext.getLocationHelper());
    RoutingController.get().addNavigationStateListener(mNavigationStateListener);
  }

  @CallSuper
  @Override
  public void onDestroy(@NonNull LifecycleOwner owner)
  {
    setViewportObservationEnabled(false);
    RoutingController.get().removeNavigationStateListener(mNavigationStateListener);
  }

  @CallSuper
  @Override
  public void onCarConfigurationChanged(@NonNull Configuration newConfiguration)
  {
    Logger.d(TAG, "New configuration: " + newConfiguration);
    if (mDisplayManager.isCarDisplayUsed())
      ThemeUtils.update(getCarContext(), mSurfaceRenderer.isRenderingActive());
  }

  @NonNull
  @Override
  public final Screen onCreateScreen(@NonNull Intent intent)
  {
    Logger.d(TAG);

    Logger.i(TAG, "Session info: " + mSessionInfo);
    Logger.i(TAG, "API Level: " + getCarContext().getCarAppApiLevel());
    Logger.i(TAG, "Supported templates: " + mSessionInfo.getSupportedTemplates(getCarContext().getCarAppApiLevel()));
    Logger.i(TAG, "Host info: " + getCarContext().getHostInfo());
    Logger.i(TAG, "Car configuration: " + getCarContext().getResources().getConfiguration());

    return prepareScreens();
  }

  @Override
  public final void onNewIntent(@NonNull Intent intent)
  {
    Logger.d(TAG, intent.toString());
    mPendingIntents.add(intent);
    if (IntentUtils.requiresCarDisplay(intent))
      mDisplayManager.changeDisplay(DisplayType.Car);
    if (isStarted())
      mMapsReadiness.runWhenReady(mIntentWhenReady);
  }

  private void processPendingIntents()
  {
    while (isStarted() && !mPendingIntents.isEmpty() && !observeRequiredScreenIfPresent())
    {
      final Intent intent = mPendingIntents.element();
      if (IntentUtils.requiresCarDisplay(intent) && !isCarDisplayReady())
        return;
      mPendingIntents.remove();
      IntentUtils.processIntent(getCarContext(), mOrganicMapsContext, mSurfaceRenderer, intent);
    }
  }

  @CallSuper
  @Override
  public void onStart(@NonNull LifecycleOwner owner)
  {
    Logger.d(TAG);
    onCarDisplayAvailable();
  }

  @CallSuper
  @Override
  public void onStop(@NonNull LifecycleOwner owner)
  {
    Logger.d(TAG);
    mMapsReadiness.cancel(mIntentWhenReady);
    deactivateCarDisplay();
  }

  protected final void setViewportObservationEnabled(boolean enabled)
  {
    mRegionDownloadPrompt.setEnabled(enabled);
  }

  /**
   * Returns true if the caller must wait for a required screen to close.
   * Observing one is enough because the retry checks the entire stack again.
   */
  private boolean observeRequiredScreenIfPresent()
  {
    // Download progress or an error can sit above the required screen.
    for (final Screen screen : mScreenManager.getScreenStack())
    {
      if (screen instanceof UserActionRequired)
      {
        screen.getLifecycle().addObserver(mScreenClosedObserver);
        return true;
      }
    }
    return false;
  }

  private void resumeAfterScreenClosed()
  {
    if (!isStarted())
      return;
    if (mRestoreRoutePending)
      onCarDisplayReady();
    else
      mRegionDownloadPrompt.scheduleOffer();
    if (mPendingPlace != null)
      showPendingPlace();
    if (!mPendingIntents.isEmpty())
      processPendingIntents();
  }

  private void onCarDisplayReady()
  {
    if (!isCarDisplayReady() || observeRequiredScreenIfPresent())
      return;
    if (DownloaderHelpers.isWorldMapsDownloadNeeded(mOrganicMapsContext.getFlavor()))
    {
      final Screen world = new DownloadMapsScreenBuilder(getCarContext(), mOrganicMapsContext)
                               .setDownloaderType(DownloadMapsScreenBuilder.DownloaderType.FirstLaunch)
                               .build();
      world.getLifecycle().addObserver(mScreenClosedObserver);
      mScreenManager.push(world);
      return;
    }
    mRestoreRoutePending = false;
    onRestoreRoute();
    mRegionDownloadPrompt.scheduleOffer();
  }

  protected final void onCarDisplayAvailable()
  {
    activateCarDisplay();
    if (!isStarted())
      return;
    if (isCarDisplayReady())
      mMapsReadiness.runWhenReady(mCarDisplayWhenReady);
    if (!mPendingIntents.isEmpty())
      mMapsReadiness.runWhenReady(mIntentWhenReady);
  }

  private void activateCarDisplay()
  {
    if (mCarDisplayActive || !isStarted() || !mDisplayManager.isCarDisplayUsed()
        || !mSurfaceRenderer.isRenderingActive())
      return;

    mCarDisplayActive = true;
    mRestoreRoutePending = true;
    mSpeedLimitSignTypeInitialized = false;
    // addListener immediately replays a saved fix.
    final LocationHelper location = mOrganicMapsContext.getLocationHelper();
    if (location.getSavedLocation() == null)
      updateSpeed(null);
    location.addListener(mSpeedLocationListener);
    LocationState.nativeSetListener(this);
    Framework.nativePlacePageActivationListener(this);
    startSensorsIfPermitted();
    ThemeUtils.update(getCarContext(), true);
  }

  protected final void deactivateCarDisplay()
  {
    if (!mCarDisplayActive)
      return;
    mMapsReadiness.cancel(mCarDisplayWhenReady);
    mMapsReadiness.cancel(mPlaceWhenReady);
    mCarDisplayActive = false;
    mRestoreRoutePending = false;
    mPendingPlace = null;
    mOrganicMapsContext.getLocationHelper().removeListener(mSpeedLocationListener);
    mSensorsManager.onStop();
    LocationState.nativeRemoveListener();
    Framework.nativeRemovePlacePageActivationListener(this);
  }

  protected final void startSensorsIfPermitted()
  {
    if (isCarDisplayReady() && LocationUtils.checkFineLocationPermission(getCarContext()))
      mSensorsManager.onStart();
  }

  private boolean isStarted()
  {
    return getLifecycle().getCurrentState().isAtLeast(Lifecycle.State.STARTED);
  }

  private boolean isCarDisplayReady()
  {
    // Display ownership can change before the handoff callback runs.
    return mCarDisplayActive && mDisplayManager.isCarDisplayUsed();
  }

  @NonNull
  protected abstract Screen prepareScreens();

  private void updateSpeed(@Nullable Location location)
  {
    if (location != null && !mSpeedLimitSignTypeInitialized)
    {
      mSurfaceRenderer.setSpeedLimitSignType(
          Framework.nativeGetSpeedLimitSignType(location.getLatitude(), location.getLongitude()));
      mSpeedLimitSignTypeInitialized = true;
    }
    mSurfaceRenderer.setCurrentSpeed(
        StringUtils.nativeFormatSpeed(location != null && location.hasSpeed() ? location.getSpeed() : 0),
        StringUtils.nativeGetLocalizedSpeedUnits());
  }

  @Override
  public final void onMyPositionModeChanged(int newMode)
  {
    if (!isCarDisplayReady())
      return;
    final Screen screen = mScreenManager.getTop();
    if (screen instanceof BaseMapScreen)
      screen.invalidate();
  }

  @Override
  public final void onPlacePageActivated(@NonNull PlacePageData data)
  {
    if (!isCarDisplayReady())
      return;
    mPendingPlace = (MapObject) data;
    mMapsReadiness.runWhenReady(mPlaceWhenReady);
  }

  private void showPendingPlace()
  {
    if (observeRequiredScreenIfPresent())
      return;
    final MapObject mapObject = Objects.requireNonNull(mPendingPlace);
    mPendingPlace = null;
    if (!isCarDisplayReady())
      return;
    // A place queued during startup can be delivered while a download prompt is visible.
    if (DownloadMapsScreen.MARKER.equals(mScreenManager.getTop().getMarker()))
      return;

    // Don't display the PlaceScreen for 'MY_POSITION', during navigation or while the phone follows a track
    // TODO (AndrewShkrob): Implement the 'Add stop' functionality
    final RoutingController routing = RoutingController.get();
    if (mapObject.isMyPosition() || routing.isNavigating() || routing.isFollowingTrack())
    {
      Framework.nativeDeactivatePopup();
      return;
    }
    final PlaceScreen placeScreen = new PlaceScreen.Builder(getCarContext(), mOrganicMapsContext, mSurfaceRenderer)
                                        .setDebugMode(mIsDebug)
                                        .setMapObject(mapObject)
                                        .build();
    mScreenManager.popToRoot();
    mScreenManager.push(placeScreen);
  }

  @Override
  public final void onPlacePageDeactivated()
  {
    mPendingPlace = null;
    mMapsReadiness.cancel(mPlaceWhenReady);
    // Selection also closes while a route is planned (e.g. late after a refused navigation start);
    // the plan's PlaceScreen stays until Back or cancellation.
    if (!isCarDisplayReady() || !(mScreenManager.getTop() instanceof PlaceScreen)
        || RoutingController.get().isPlanning())
      return;

    // Do NOT cancel routing here. This callback fires synchronously from the C++ tap handler
    // (Framework::OnTapEvent → DeactivateMapSelection → m_onPlacePageClose), including the Ruler
    // "extend route by tap" path which wipes the Finish mark mid-handler and aborts when the
    // stack unwinds back to ContinueRouteToPoint. User-initiated close goes through
    // PlaceScreen.onBackPressed(), which already calls RoutingController.cancel() explicitly.
    mScreenManager.popToRoot();
  }

  // A phone track preview has no car screen attached to the routing controller, so entering navigation
  // and returning to the preview are presented from here. cancel() notifies while the core still follows
  // the track; the attached NavigationScreen closes itself in onNavigationCancelled().
  private void onNavigationStateChanged()
  {
    final RoutingController routing = RoutingController.get();
    if (isCarDisplayReady())
    {
      if (routing.isFollowingTrack() && (routing.isNavigating() || routing.isPlanning()))
        onRestoreRoute();
    }
    else if (!mDisplayManager.isCarDisplayUsed() && !routing.isNavigating())
    {
      // After Continue on phone the car guidance below the placeholder no longer gets routing callbacks.
      // Removing it keeps the placeholder on top and ends the guidance on the car displays.
      final Screen navigationScreen = findScreenByMarker(NavigationScreen.MARKER);
      if (navigationScreen != null)
        navigationScreen.finish();
    }
  }

  // A route that waited for a required setup screen is shown once that screen has closed.
  protected final void onRequiredSetupFinished()
  {
    if (!isCarDisplayReady() || !mMapsReadiness.isReady())
      return;

    if (mRestoreRoutePending)
      onCarDisplayReady();
    else
      onRestoreRoute();
  }

  private void onRestoreRoute()
  {
    // A required setup screen, e.g. the location permission request, is not dropped for a route.
    if (observeRequiredScreenIfPresent())
      return;

    final RoutingController routingController = RoutingController.get();
    if (routingController.isVehicleNavigation())
    {
      showNavigationScreen();
      return;
    }

    // Track previews and non-car navigation stay on the phone.
    if (!routingController.isFollowingTrack() && !routingController.isNavigating()
        && (routingController.isPlanning() || routingController.hasSavedRoute()))
    {
      final PlaceScreen placeScreen = new PlaceScreen.Builder(getCarContext(), mOrganicMapsContext, mSurfaceRenderer)
                                          .setMapObject(routingController.getEndPoint())
                                          .setDebugMode(mIsDebug)
                                          .build();
      mScreenManager.popToRoot();
      mScreenManager.push(placeScreen);
    }
    // Other route screens are stale; download and settings screens stay.
    else
      finishRouteScreens();
  }

  private void showNavigationScreen()
  {
    // Pops to the root when there is no navigation screen to reuse.
    mScreenManager.popTo(NavigationScreen.MARKER);
    if (mScreenManager.getTop() instanceof NavigationScreen)
      return;
    mScreenManager.push(new NavigationScreen.Builder(getCarContext(), mOrganicMapsContext, mSurfaceRenderer)
                            .setDebugMode(mIsDebug)
                            .build());
  }

  @Nullable
  protected final Screen findScreenByMarker(@NonNull String marker)
  {
    for (final Screen screen : mScreenManager.getScreenStack())
    {
      if (marker.equals(screen.getMarker()))
        return screen;
    }
    return null;
  }

  private void finishRouteScreens()
  {
    for (final Screen screen : mScreenManager.getScreenStack())
    {
      if (screen instanceof PlaceScreen || NavigationScreen.MARKER.equals(screen.getMarker()))
        screen.finish();
    }
  }
}
