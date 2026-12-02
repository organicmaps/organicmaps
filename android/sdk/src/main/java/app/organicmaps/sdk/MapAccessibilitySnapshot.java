package app.organicmaps.sdk;

import androidx.annotation.Keep;
import androidx.annotation.NonNull;

/** Renderer snapshot and reference position, read only while accessibility is enabled. */
@Keep
public final class MapAccessibilitySnapshot
{
  @NonNull
  public final MapAccessibleObject[] mObjects;
  @NonNull
  public final String mRuler;
  public final double mBearing;
  public final double mReferenceLat;
  public final double mReferenceLon;
  public final boolean mUserReference;

  public MapAccessibilitySnapshot(@NonNull MapAccessibleObject[] objects, @NonNull String ruler, double bearing,
                                  double referenceLat, double referenceLon, boolean userReference)
  {
    mObjects = objects;
    mRuler = ruler;
    mBearing = bearing;
    mReferenceLat = referenceLat;
    mReferenceLon = referenceLon;
    mUserReference = userReference;
  }
}
