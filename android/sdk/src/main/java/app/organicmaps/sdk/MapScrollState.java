package app.organicmaps.sdk;

import androidx.annotation.Keep;

/** Actual WGS84 map center and screen displacement in pixels. */
@Keep
public final class MapScrollState
{
  public final double mLat;
  public final double mLon;
  public final double mDeltaX;
  public final double mDeltaY;

  public MapScrollState(double lat, double lon, double deltaX, double deltaY)
  {
    mLat = lat;
    mLon = lon;
    mDeltaX = deltaX;
    mDeltaY = deltaY;
  }
}
