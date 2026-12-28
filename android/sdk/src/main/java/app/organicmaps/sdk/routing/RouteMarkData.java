package app.organicmaps.sdk.routing;

import androidx.annotation.Keep;
import androidx.annotation.Nullable;

/**
 * Represents RouteMarkData from core.
 */
// Called from JNI.
@Keep
@SuppressWarnings("unused")
public final class RouteMarkData
{
  public final long mMarkId;
  @Nullable
  public final String mTitle;
  @Nullable
  public final String mSubtitle;
  public RouteMarkType mPointType;
  public int mIntermediateIndex;
  public final boolean mIsVisible;
  public final boolean mIsMyPosition;
  public final boolean mIsPassed;
  public final double mLat;
  public final double mLon;

  private RouteMarkData(long markId, @Nullable String title, @Nullable String subtitle, int pointType,
                        int intermediateIndex, boolean isVisible, boolean isMyPosition, boolean isPassed, double lat,
                        double lon)
  {
    this(markId, title, subtitle, RouteMarkType.values()[pointType], intermediateIndex, isVisible, isMyPosition,
         isPassed, lat, lon);
  }

  public RouteMarkData(long markId, @Nullable String title, @Nullable String subtitle, RouteMarkType pointType,
                       int intermediateIndex, boolean isVisible, boolean isMyPosition, boolean isPassed, double lat,
                       double lon)
  {
    mMarkId = markId;
    mTitle = title;
    mSubtitle = subtitle;
    mPointType = pointType;
    mIntermediateIndex = intermediateIndex;
    mIsVisible = isVisible;
    mIsMyPosition = isMyPosition;
    mIsPassed = isPassed;
    mLat = lat;
    mLon = lon;
  }
}
