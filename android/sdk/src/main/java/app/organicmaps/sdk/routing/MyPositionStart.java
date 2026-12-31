package app.organicmaps.sdk.routing;

import android.location.Location;
import androidx.annotation.NonNull;
import app.organicmaps.sdk.Map;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.location.LocationListener;
import app.organicmaps.sdk.location.LocationState;
import app.organicmaps.sdk.util.concurrency.UiThread;

/**
 * Starts the planned route at My Position. The core learns the position from the renderer after the location
 * listeners, so a route planned before, e.g. by a voice command at startup, waits for it instead of failing to build.
 * Waiting ends once the position is known, or with {@link #stop()}.
 */
@androidx.annotation.UiThread
public final class MyPositionStart implements LocationListener
{
  @NonNull
  private final LocationHelper mLocationHelper;
  private boolean mWaiting;

  public MyPositionStart(@NonNull LocationHelper locationHelper)
  {
    mLocationHelper = locationHelper;
  }

  /**
   * Waits for My Position if the planned route has no start yet, and then starts the route there.
   */
  public void waitForStart()
  {
    final RoutingController routing = RoutingController.get();
    if (routing.isPlanning() && !routing.isFollowingTrack() && routing.getStartPoint() == null)
      startWaiting();
  }

  /**
   * Waits for the core to learn My Position if the planned route starts there, and then builds the route again.
   * Call it on a build error: its result code doesn't always tell a missing position, e.g. with driving options.
   *
   * @return whether the route is built again once the position is known, so the error needn't be shown
   */
  public boolean waitAfterBuildError()
  {
    final RoutingController routing = RoutingController.get();
    final MapObject start = routing.getStartPoint();
    if (!routing.isPlanning() || routing.isFollowingTrack() || start == null || !start.isMyPosition()
        || hasCorePosition())
      return false;
    startWaiting();
    return true;
  }

  /**
   * Stops waiting, e.g. when the screen of the planned route closes.
   */
  public void stop()
  {
    if (!mWaiting)
      return;
    mWaiting = false;
    mLocationHelper.removeListener(this);
  }

  @Override
  public void onLocationUpdated(@NonNull Location location)
  {
    // The renderer posts the task setting the core position after changing the mode, so it runs before this one.
    if (hasCorePosition())
      UiThread.runLater(this::onCorePosition);
  }

  private void startWaiting()
  {
    if (mWaiting)
      return;
    mWaiting = true;
    mLocationHelper.addListener(this);
  }

  private void onCorePosition()
  {
    final MapObject myPosition = mLocationHelper.getMyPosition();
    // Location can stop before this task runs, e.g. in the background.
    if (!mWaiting || myPosition == null)
      return;
    stop();
    final RoutingController routing = RoutingController.get();
    // A track preview opened meanwhile has no start to set.
    if (!routing.isPlanning() || routing.isFollowingTrack())
      return;
    final MapObject start = routing.getStartPoint();
    if (start == null)
      routing.setStartPoint(myPosition);
    else if (start.isMyPosition() && routing.isErrorEncountered())
      routing.checkAndBuildRoute();
  }

  private static boolean hasCorePosition()
  {
    if (!Map.isEngineCreated())
      return false;
    final int mode = LocationState.getMode();
    return mode != LocationState.PENDING_POSITION && mode != LocationState.NOT_FOLLOW_NO_POSITION;
  }
}
