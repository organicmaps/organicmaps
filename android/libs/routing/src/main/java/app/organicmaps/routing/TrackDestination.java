package app.organicmaps.routing;

import androidx.annotation.NonNull;
import androidx.annotation.StringRes;
import app.organicmaps.sdk.routing.FollowedTrackInfo;

public final class TrackDestination
{
  private TrackDestination() {}

  @StringRes
  public static int getLabel(@NonNull FollowedTrackInfo track)
  {
    if (track.endsAtGap())
      return track.isReversed() ? R.string.navigate_track_section_start : R.string.navigate_track_section_finish;
    return track.isReversed() ? R.string.navigate_track_start : R.string.navigate_track_finish;
  }
}
