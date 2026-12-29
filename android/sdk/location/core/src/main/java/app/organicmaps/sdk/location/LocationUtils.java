package app.organicmaps.sdk.location;

import static android.Manifest.permission.ACCESS_COARSE_LOCATION;
import static android.Manifest.permission.ACCESS_FINE_LOCATION;
import static android.content.pm.PackageManager.PERMISSION_GRANTED;

import android.content.Context;
import android.location.Location;
import android.location.LocationManager;
import android.os.Build;
import android.provider.Settings;
import android.view.Surface;
import androidx.annotation.NonNull;
import androidx.core.content.ContextCompat;
import java.util.Objects;
import java.util.concurrent.TimeUnit;

public class LocationUtils
{
  private LocationUtils() {}

  private static final double DEFAULT_SPEED_MPS = 5;
  // A live measurement should survive a few polling intervals. The separate update timeout reports acquisition loss.
  private static final long MIN_LIVE_MEASUREMENT_AGE_MS = 5000;
  private static final long LIVE_MEASUREMENT_INTERVALS = 3;
  public static final String FUSED_PROVIDER = "fused";

  /**
   * Correct compass angles due to display orientation.
   */
  public static double correctCompassAngle(int displayOrientation, double angle)
  {
    double correction = 0;
    switch (displayOrientation)
    {
    case Surface.ROTATION_0 ->
    {
      return angle;
    }
    case Surface.ROTATION_90 -> correction = Math.PI / 2.0;
    case Surface.ROTATION_180 -> correction = Math.PI;
    case Surface.ROTATION_270 -> correction = (3.0 * Math.PI / 2.0);
    }

    return correctAngle(angle, correction);
  }

  public static double correctAngle(double angle, double correction)
  {
    double res = angle + correction;

    final double twoPI = 2.0 * Math.PI;
    res %= twoPI;

    // normalize angle into [0, 2PI]
    if (res < 0.0)
      res += twoPI;

    return res;
  }

  public static double getTimeDiff(@NonNull Location lastLocation, @NonNull Location newLocation)
  {
    return (newLocation.getElapsedRealtimeNanos() - lastLocation.getElapsedRealtimeNanos()) * 1.0E-9;
  }

  public static boolean isFromGpsProvider(@NonNull Location location)
  {
    return LocationManager.GPS_PROVIDER.equals(location.getProvider());
  }

  public static boolean isFromFusedProvider(@NonNull Location location)
  {
    return FUSED_PROVIDER.equals(location.getProvider());
  }

  public static boolean isAccuracySatisfied(@NonNull Location location)
  {
    // If it's a gps location then we completely ignore an accuracy checking,
    // because there are cases on some devices (https://jira.mail.ru/browse/MAPSME-3789)
    // when location is good, but it doesn't contain an accuracy for some reasons.
    if (isFromGpsProvider(location))
      return true;

    // Other providers must report positive horizontal accuracy.
    return location.getAccuracy() > 0.0f;
  }

  /** Compares fixes assuming equal provider names identify the same acquisition source. */
  public static boolean isLocationBetterThanLast(@NonNull Location newLocation, @NonNull Location lastLocation)
  {
    return isLocationBetterThanLast(newLocation, lastLocation,
                                    Objects.equals(newLocation.getProvider(), lastLocation.getProvider()));
  }

  static boolean isLocationBetterThanLast(@NonNull Location newLocation, @NonNull Location lastLocation,
                                          boolean sameSource)
  {
    final double timeDiff = getTimeDiff(lastLocation, newLocation);
    if (sameSource && timeDiff < 0)
      return false;

    // As described in isAccuracySatisfied, GPS may have zero accuracy "for some reasons".
    if (isFromGpsProvider(lastLocation) && lastLocation.getAccuracy() == 0.0f)
      return true;

    double speed = Math.max(DEFAULT_SPEED_MPS, (newLocation.getSpeed() + lastLocation.getSpeed()) / 2.0);
    double lastAccuracy = lastLocation.getAccuracy() + speed * Math.max(0, timeDiff);
    return newLocation.getAccuracy() < lastAccuracy;
  }

  static long liveMeasurementAgeNanos(long interval)
  {
    return TimeUnit.MILLISECONDS.toNanos(Math.max(MIN_LIVE_MEASUREMENT_AGE_MS, LIVE_MEASUREMENT_INTERVALS * interval));
  }

  static boolean isLocationFresh(@NonNull Location location, long nowNanos, long liveUntilNanos)
  {
    final long observedAt = location.getElapsedRealtimeNanos();
    return observedAt > 0 && observedAt <= nowNanos && nowNanos < liveUntilNanos;
  }

  public static boolean areLocationServicesTurnedOn(@NonNull Context context)
  {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P)
    {
      final LocationManager lm = (LocationManager) context.getSystemService(Context.LOCATION_SERVICE);
      return lm.isLocationEnabled();
    }

    try
    {
      return Settings.Secure.getInt(context.getContentResolver(), Settings.Secure.LOCATION_MODE)
   != Settings.Secure.LOCATION_MODE_OFF;
    }
    catch (Settings.SettingNotFoundException e)
    {
      e.printStackTrace();
      return false;
    }
  }

  public static boolean checkFineLocationPermission(@NonNull Context context)
  {
    return ContextCompat.checkSelfPermission(context, ACCESS_FINE_LOCATION) == PERMISSION_GRANTED;
  }

  /**
   * Checks if the app has location permissions granted.
   * Returns true if either:
   * Only ACCESS_COARSE_LOCATION is granted
   * Both ACCESS_COARSE_LOCATION and ACCESS_FINE_LOCATION are granted
   */
  public static boolean checkLocationPermission(@NonNull Context context)
  {
    return ContextCompat.checkSelfPermission(context, ACCESS_COARSE_LOCATION) == PERMISSION_GRANTED;
  }
}
