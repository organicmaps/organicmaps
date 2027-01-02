package app.organicmaps.sdk.api;

import androidx.annotation.Keep;
import androidx.annotation.NonNull;

/**
 * A {@code geo:} URI parsed by the core like geo links, see {@code geo::GeoURLInfo}.
 */
// Used by JNI.
@Keep
@SuppressWarnings("unused")
public final class ParsedGeoUrl
{
  /** Latitude in degrees, or NaN if the URI has no position. */
  public final double mLat;
  /** Longitude in degrees, or NaN if the URI has no position. */
  public final double mLon;
  /** The searched place from {@code q=}, or empty if there is none or {@code q=} holds the position. */
  @NonNull
  public final String mQuery;
  /** The name of the place, e.g. from {@code geo:0,0?q=lat,lon(name)}, or empty. */
  @NonNull
  public final String mLabel;

  public ParsedGeoUrl(double lat, double lon, @NonNull String query, @NonNull String label)
  {
    this.mLat = lat;
    this.mLon = lon;
    this.mQuery = query;
    this.mLabel = label;
  }
}
