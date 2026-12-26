package app.organicmaps.sdk.routing;

import androidx.annotation.Keep;
import androidx.annotation.NonNull;

public final class LaneInfo
{
  public final LaneWay[] mLaneWays;
  public final LaneWay mActiveLaneWay;
  // The best of the active lanes if another turn follows closely.
  public final boolean mIsPreferred;

  // Called from JNI.
  @Keep
  @SuppressWarnings("unused")
  public LaneInfo(@NonNull LaneWay[] laneWays, LaneWay activeLane, boolean isPreferred)
  {
    mLaneWays = laneWays;
    mActiveLaneWay = activeLane;
    mIsPreferred = isPreferred;
  }

  @NonNull
  @Override
  public String toString()
  {
    StringBuilder sb = new StringBuilder();
    sb.append("LaneInfo{activeLaneWay=")
        .append(mActiveLaneWay.toString())
        .append(", isPreferred=")
        .append(mIsPreferred)
        .append(", laneWays=[");
    for (LaneWay i : mLaneWays)
      sb.append(" ").append(i);
    sb.append("]}");
    return sb.toString();
  }
}
