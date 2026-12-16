package app.organicmaps.search;

import android.content.Context;
import androidx.annotation.NonNull;
import app.organicmaps.MwmApplication;

/** Local, optional key for the personal Google Places prototype. */
public final class GoogleMapsDemoKey
{
  public static final String PREF_KEY = "google_maps_demo_key";

  private GoogleMapsDemoKey() {}

  @NonNull
  public static String get(@NonNull Context context)
  {
    return MwmApplication.prefs(context).getString(PREF_KEY, "");
  }

  public static void set(@NonNull Context context, @NonNull String key)
  {
    final String trimmed = key.trim();
    if (trimmed.isEmpty())
      MwmApplication.prefs(context).edit().remove(PREF_KEY).apply();
    else
      MwmApplication.prefs(context).edit().putString(PREF_KEY, trimmed).apply();
  }
}
