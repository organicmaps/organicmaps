package app.organicmaps.routing;

import static android.Manifest.permission.ACCESS_FINE_LOCATION;
import static android.Manifest.permission.POST_NOTIFICATIONS;
import static android.content.pm.PackageManager.PERMISSION_GRANTED;
import static app.organicmaps.sdk.util.Constants.Vendor.XIAOMI;

import android.app.ForegroundServiceStartNotAllowedException;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.graphics.Bitmap;
import android.graphics.drawable.Drawable;
import android.location.Location;
import android.os.Build;
import android.os.IBinder;
import androidx.annotation.MainThread;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.RequiresPermission;
import androidx.appcompat.content.res.AppCompatResources;
import androidx.core.app.ActivityCompat;
import androidx.core.app.NotificationChannelCompat;
import androidx.core.app.NotificationCompat;
import androidx.core.app.NotificationManagerCompat;
import androidx.core.app.ServiceCompat;
import androidx.core.content.ContextCompat;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.location.LocationListener;
import app.organicmaps.sdk.location.LocationUtils;
import app.organicmaps.sdk.routing.CarDirection;
import app.organicmaps.sdk.routing.PedestrianDirection;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.sound.MediaPlayerWrapper;
import app.organicmaps.sdk.sound.TtsPlayer;
import app.organicmaps.sdk.util.Assert;
import app.organicmaps.sdk.util.Config;
import app.organicmaps.sdk.util.Distance;
import app.organicmaps.sdk.util.Graphics;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.sdk.util.log.Logger;
import app.organicmaps.sdk.wear.WearBridge;
import app.organicmaps.sdk.wear.WearTurnAlertTrigger;
import app.organicmaps.wear.protocol.WearDistance;
import app.organicmaps.wear.protocol.WearDistanceUnit;
import app.organicmaps.wear.protocol.WearNavigationDetails;
import app.organicmaps.wear.protocol.WearTurn;

public class NavigationService extends Service implements LocationListener
{
  private static final String TAG = NavigationService.class.getSimpleName();
  private static final String STOP_NAVIGATION = "STOP_NAVIGATION";

  private static final String CHANNEL_ID = "NAVIGATION";
  private static final int NOTIFICATION_ID = 12345678;

  private static OrganicMaps sOrganicMaps;
  // Run after RoutingController.start() finishes, and cancel if navigation ends or another start is requested.
  private static final Runnable sOnStartFailed = () -> RoutingController.get().onNavigationStartFailed();
  @Nullable
  private static NotificationCompat.Extender sCarNotificationExtender;
  @Nullable
  private static PendingIntent sOpenAppPendingIntent;

  @SuppressWarnings("NotNullFieldNotInitialized")
  @NonNull
  private MediaPlayerWrapper mPlayer;
  private final WearTurnAlertTrigger mWearTurnAlert = new WearTurnAlertTrigger();

  // Destroyed in onDestroy(). Uses application context to avoid leaking Activity.
  @Nullable
  private static NotificationCompat.Builder mNotificationBuilder;

  // Cached turn direction bitmap to avoid re-creating on every location update.
  private int mLastTurnResId;
  @Nullable
  private Bitmap mLastTurnBitmap;

  public static void setOrganicMaps(@NonNull OrganicMaps organicMaps)
  {
    sOrganicMaps = organicMaps;
  }

  public static void setCarNotificationExtender(@Nullable NotificationCompat.Extender carNotificationExtender)
  {
    sCarNotificationExtender = carNotificationExtender;
  }

  public static void setOpenAppPendingIntent(@NonNull PendingIntent openAppPendingIntent)
  {
    sOpenAppPendingIntent = openAppPendingIntent;
  }

  /**
   * Starts the foreground service that keeps navigation running in the background.
   *
   * @param context Context to start service from.
   */
  @RequiresPermission(value = ACCESS_FINE_LOCATION)
  @MainThread
  public static void startForegroundService(@NonNull Context context)
  {
    Logger.i(TAG);
    UiThread.cancelDelayedTasks(sOnStartFailed);
    try
    {
      ContextCompat.startForegroundService(context, new Intent(context, NavigationService.class));
    }
    catch (SecurityException | IllegalStateException e)
    {
      if (!isStartRefused(e))
        throw e;
      Logger.e(TAG, "The system refused to start the navigation service", e);
      UiThread.runLater(sOnStartFailed);
    }
  }

  /**
   * Stops the navigation foreground service.
   *
   * @param context Context to stop service from.
   */
  @MainThread
  public static void stopService(@NonNull Context context)
  {
    Logger.i(TAG);
    UiThread.cancelDelayedTasks(sOnStartFailed);
    context.stopService(new Intent(context, NavigationService.class));
  }

  private static boolean isStartRefused(@NonNull RuntimeException e)
  {
    // Android reports AppOps and while-in-use permission refusals as SecurityException.
    if (e instanceof SecurityException)
      return true;
    return Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && e instanceof ForegroundServiceStartNotAllowedException;
  }

  /**
   * Creates notification channel for navigation.
   *
   * @param context Context to create channel from.
   */
  public static void createNotificationChannel(@NonNull Context context)
  {
    Logger.i(TAG);

    final NotificationManagerCompat notificationManager = NotificationManagerCompat.from(context);
    final NotificationChannelCompat channel =
        new NotificationChannelCompat.Builder(CHANNEL_ID,
                                              NotificationManagerCompat.IMPORTANCE_LOW)
            .setName(context.getString(R.string.navigation_channel_name))
            .setLightsEnabled(false) // less annoying
            .setVibrationEnabled(false) // less annoying
            .build();
    notificationManager.createNotificationChannel(channel);
  }

  /**
   * See {@link android.app.Notification.Builder#setColorized(boolean) }
   */
  private static boolean isColorizedSupported()
  {
    // Nice colorized notifications should be supported on API=26 and later.
    // Nonetheless, even on API=32, Xiaomi uses their own legacy implementation that displays white-on-white instead.
    return Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && !XIAOMI.equalsIgnoreCase(Build.MANUFACTURER);
  }

  @NonNull
  public static NotificationCompat.Builder getNotificationBuilder(@NonNull Context context)
  {
    if (mNotificationBuilder != null)
      return mNotificationBuilder;

    final int FLAG_IMMUTABLE = Build.VERSION.SDK_INT < Build.VERSION_CODES.M ? 0 : PendingIntent.FLAG_IMMUTABLE;

    final Context appContext = context.getApplicationContext();
    final Intent exitIntent = new Intent(appContext, NavigationService.class);
    exitIntent.setAction(STOP_NAVIGATION);
    final PendingIntent exitPendingIntent =
        PendingIntent.getService(appContext, 0, exitIntent, PendingIntent.FLAG_UPDATE_CURRENT | FLAG_IMMUTABLE);

    mNotificationBuilder = new NotificationCompat.Builder(appContext, CHANNEL_ID)
                               .setCategory(NotificationCompat.CATEGORY_NAVIGATION)
                               .setVisibility(NotificationCompat.VISIBILITY_PUBLIC)
                               .setOngoing(true)
                               .setShowWhen(false)
                               .setOnlyAlertOnce(true)
                               .setSmallIcon(app.organicmaps.branding.R.drawable.ic_splash)
                               .addAction(0, context.getString(R.string.navigation_stop_button), exitPendingIntent)
                               .setColorized(isColorizedSupported())
                               .setColor(ContextCompat.getColor(context, R.color.notification));

    if (Build.VERSION.SDK_INT >= 24)
      mNotificationBuilder.setPriority(NotificationManager.IMPORTANCE_LOW);

    if (sOpenAppPendingIntent != null)
      mNotificationBuilder.setContentIntent(sOpenAppPendingIntent);

    return mNotificationBuilder;
  }

  @Override
  public void onCreate()
  {
    Logger.i(TAG);
    Assert.always(sOrganicMaps != null, "OrganicMaps instance must be set before starting NavigationService");

    mPlayer = new MediaPlayerWrapper(getApplicationContext());
  }

  @Override
  public void onDestroy()
  {
    Logger.i(TAG);

    mNotificationBuilder = null;
    WearBridge.invalidateDetails();
    sOrganicMaps.getLocationHelper().removeListener(this);
    TtsPlayer.INSTANCE.stop();

    // The notification is cancelled automatically by the system.

    mPlayer.release();
  }

  @Override
  public void onLowMemory()
  {
    Logger.d(TAG);
  }

  @Override
  public int onStartCommand(@NonNull Intent intent, int flags, int startId)
  {
    final String action = intent.getAction();
    if (action != null && action.equals(STOP_NAVIGATION))
    {
      RoutingController.get().cancel();
      stopSelf();
      return START_NOT_STICKY;
    }

    if (!sOrganicMaps.arePlatformAndCoreInitialized())
    {
      // Unattended route restoration can fail without a UI to handle route-building errors.
      // https://github.com/organicmaps/organicmaps/issues/6233
      Logger.w(TAG, "Application is not initialized");
      stopSelf();
      return START_NOT_STICKY;
    }

    if (!LocationUtils.checkFineLocationPermission(this))
    {
      // Permission may change before Android delivers a pending start command.
      Logger.w(TAG, "Permission ACCESS_FINE_LOCATION is not granted, skipping NavigationService");
      if (stopSelfResult(startId))
        UiThread.runLater(sOnStartFailed);
      return START_NOT_STICKY;
    }

    Logger.i(TAG, "Starting Navigation Foreground service");

    try
    {
      ServiceCompat.startForeground(this, NavigationService.NOTIFICATION_ID, getNotificationBuilder(this).build(),
                                    ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION);
    }
    catch (SecurityException | IllegalStateException e)
    {
      if (!isStartRefused(e))
        throw e;
      // Android 12+ can refuse background starts; 14+ also checks while-in-use location eligibility.
      Logger.e(TAG, "Failed to start foreground service, stopping the service", e);
      if (stopSelfResult(startId))
        UiThread.runLater(sOnStartFailed);
      return START_NOT_STICKY;
    }

    final LocationHelper locationHelper = sOrganicMaps.getLocationHelper();

    // Subscribe to location updates. This call is idempotent.
    locationHelper.addListener(this);

    // Restart the location with more frequent refresh interval for navigation.
    locationHelper.restartWithNewMode();

    return START_NOT_STICKY;
  }

  @Nullable
  @Override
  public IBinder onBind(Intent intent)
  {
    return null;
  }

  @Nullable
  private static WearDistance toWearDistance(@NonNull Distance distance)
  {
    if (!distance.isValid() || distance.mDistanceStr.isEmpty())
      return null;

    final WearDistanceUnit unit = switch (distance.mUnits)
    {
      case Meters -> WearDistanceUnit.METERS;
      case Kilometers -> WearDistanceUnit.KILOMETERS;
      case Feet -> WearDistanceUnit.FEET;
      case Miles -> WearDistanceUnit.MILES;
    };

    return new WearDistance(distance.mDistanceStr, unit);
  }

  private static double toMeters(@NonNull Distance distance)
  {
    return distance.mDistance * switch (distance.mUnits)
    {
      case Meters -> 1.0;
      case Kilometers -> 1000.0;
      case Feet -> 0.3048;
      case Miles -> 1609.344;
    };
  }

  @Nullable
  static WearTurn toWearTurn(@NonNull CarDirection carDirection, @NonNull PedestrianDirection pedestrianDirection,
                             boolean pedestrian, @Nullable WearDistance distToTurn)
  {
    // Without a distance to the turn there is no guidance: the route is rebuilding or the user is off the track.
    if (distToTurn == null)
      return null;

    if (pedestrian)
    {
      return switch (pedestrianDirection)
      {
        case NoTurn, GoStraight -> WearTurn.STRAIGHT;
        case TurnRight -> WearTurn.RIGHT;
        case TurnLeft -> WearTurn.LEFT;
        case ReachedYourDestination -> WearTurn.DESTINATION;
      };
    }

    return switch (carDirection)
    {
      case NoTurn, StartAtEndOfStreet -> null;
      case GoStraight -> WearTurn.STRAIGHT;
      case TurnRight -> WearTurn.RIGHT;
      case TurnSharpRight -> WearTurn.SHARP_RIGHT;
      case TurnSlightRight -> WearTurn.SLIGHT_RIGHT;
      case TurnLeft -> WearTurn.LEFT;
      case TurnSharpLeft -> WearTurn.SHARP_LEFT;
      case TurnSlightLeft -> WearTurn.SLIGHT_LEFT;
      case UTurnLeft -> WearTurn.U_TURN_LEFT;
      case UTurnRight -> WearTurn.U_TURN_RIGHT;
      case EnterRoundAbout, LeaveRoundAbout, StayOnRoundAbout -> WearTurn.ROUNDABOUT;
      case ReachedYourDestination -> WearTurn.DESTINATION;
      case ExitHighwayToLeft -> WearTurn.EXIT_HIGHWAY_LEFT;
      case ExitHighwayToRight -> WearTurn.EXIT_HIGHWAY_RIGHT;
    };
  }

  @Override
  public void onLocationUpdateTimeout()
  {
    WearBridge.invalidateDetails();
  }

  @Override
  public void onLocationDisabled()
  {
    WearBridge.invalidateDetails();
  }

  @Override
  public void onLocationResolutionRequired(@NonNull PendingIntent pendingIntent)
  {
    WearBridge.invalidateDetails();
  }

  @Override
  public void onLocationUpdated(@NonNull Location location)
  {
    // Ignore callbacks after navigation ends.
    final RoutingController routingController = RoutingController.get();
    if (!routingController.isNavigating())
    {
      WearBridge.invalidateDetails();
      return;
    }

    // Voice the turn notification first.
    final String[] turnNotifications = Framework.nativeGenerateNotifications(Config.TTS.getAnnounceStreets());
    if (turnNotifications != null)
      TtsPlayer.INSTANCE.playTurnNotifications(turnNotifications);

    // TODO: consider to create callback mechanism to transfer 'ROUTE_IS_FINISHED' event from
    // the core to the platform code (https://github.com/organicmaps/organicmaps/issues/3589),
    // because calling the native method 'nativeIsRouteFinished'
    // too often can result in poor UI performance.
    // This check should be done after playTurnNotifications() to play the last turn notification.
    if (Framework.nativeIsRouteFinished())
    {
      routingController.cancel();
      stopSelf();
      return;
    }

    final RoutingInfo routingInfo = Framework.nativeGetRouteFollowingInfo();
    if (routingInfo == null)
    {
      WearBridge.invalidateDetails();
      return;
    }

    final boolean pedestrian = Router.getRender() == Router.Pedestrian;
    final WearDistance distToTurn = toWearDistance(routingInfo.distToTurn);
    final WearTurn turn = toWearTurn(routingInfo.carDirection, routingInfo.pedestrianDirection, pedestrian, distToTurn);
    final WearNavigationDetails wearDetails = new WearNavigationDetails(
        distToTurn, routingInfo.nextStreet, toWearDistance(routingInfo.distToTarget), routingInfo.totalTimeInSeconds,
        turn, turn == WearTurn.ROUNDABOUT ? routingInfo.exitNum : null);
    WearBridge.publishDetails(wearDetails);
    if (mWearTurnAlert.shouldAlert(wearDetails, toMeters(routingInfo.distToTurn), location.getSpeed(), pedestrian))
      WearBridge.alertTurn();

    if (routingInfo.shouldPlayWarningSignal())
      mPlayer.playback(R.raw.speed_cams_beep);

    // Don't spend time on updating RemoteView if notifications are not allowed.
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU
        && ActivityCompat.checkSelfPermission(this, POST_NOTIFICATIONS) != PERMISSION_GRANTED)
      return;

    final NotificationCompat.Builder notificationBuilder = getNotificationBuilder(this)
                                                               .setContentTitle(routingInfo.distToTurn.toString(this))
                                                               .setContentText(routingInfo.nextStreet);

    final int turnResId = routingInfo.carDirection.getTurnRes(routingInfo.exitNum);
    if (turnResId != mLastTurnResId || mLastTurnBitmap == null)
    {
      final Drawable drawable = AppCompatResources.getDrawable(this, turnResId);
      if (drawable != null)
      {
        mLastTurnBitmap = isColorizedSupported()
                            ? Graphics.drawableToBitmap(drawable)
                            : Graphics.drawableToBitmapWithTint(
                                  drawable, ContextCompat.getColor(this, app.organicmaps.branding.R.color.base_accent));
        mLastTurnResId = turnResId;
      }
    }
    if (mLastTurnBitmap != null)
      notificationBuilder.setLargeIcon(mLastTurnBitmap);

    if (sCarNotificationExtender != null)
      notificationBuilder.extend(sCarNotificationExtender);

    // The notification object must be re-created for every update.
    NotificationManagerCompat.from(this).notify(NOTIFICATION_ID, notificationBuilder.build());
  }
}
