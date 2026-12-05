package app.organicmaps.routing;

import android.content.Context;
import android.text.TextUtils;
import android.view.View;
import androidx.annotation.Nullable;
import androidx.core.view.ViewCompat;
import app.organicmaps.R;
import app.organicmaps.sdk.routing.CarDirection;
import app.organicmaps.sdk.routing.LaneInfo;
import app.organicmaps.sdk.routing.LaneWay;
import app.organicmaps.sdk.routing.PedestrianDirection;
import java.util.ArrayList;
import java.util.List;

final class NavigationInstructionsAccessibility
{
  private NavigationInstructionsAccessibility() {}

  static void group(View view)
  {
    ViewCompat.setScreenReaderFocusable(view, true);
    view.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
    if (view instanceof android.view.ViewGroup group)
      for (int i = 0; i < group.getChildCount(); ++i)
        group.getChildAt(i).setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
  }

  static String maneuver(Context context, CarDirection direction, int exit)
  {
    int label = switch (direction)
    {
      case NoTurn, StartAtEndOfStreet -> R.string.navigation_continue;
      case GoStraight -> R.string.navigation_go_straight;
      case TurnRight -> R.string.navigation_turn_right;
      case TurnSharpRight -> R.string.navigation_turn_sharp_right;
      case TurnSlightRight -> R.string.navigation_turn_slight_right;
      case TurnLeft -> R.string.navigation_turn_left;
      case TurnSharpLeft -> R.string.navigation_turn_sharp_left;
      case TurnSlightLeft -> R.string.navigation_turn_slight_left;
      case UTurnLeft -> R.string.navigation_uturn_left;
      case UTurnRight -> R.string.navigation_uturn_right;
      case EnterRoundAbout -> R.string.navigation_roundabout_enter;
      case LeaveRoundAbout -> R.string.navigation_roundabout_leave;
      case StayOnRoundAbout -> R.string.navigation_roundabout_stay;
      case ReachedYourDestination -> R.string.navigation_arrived;
      case ExitHighwayToLeft -> R.string.navigation_exit_left;
      case ExitHighwayToRight -> R.string.navigation_exit_right;
    };
    String description = context.getString(label);
    return CarDirection.isRoundAbout(direction) && exit > 0
      ? context.getString(R.string.navigation_roundabout_exit, description, exit)
      : description;
  }

  static String maneuver(Context context, PedestrianDirection direction)
  {
    return context.getString(switch (direction)
    {
      case NoTurn -> R.string.navigation_continue;
      case GoStraight -> R.string.navigation_go_straight;
      case TurnRight -> R.string.navigation_turn_right;
      case TurnLeft -> R.string.navigation_turn_left;
      case ReachedYourDestination -> R.string.navigation_arrived;
    });
  }

  static String laneWay(Context context, LaneWay way)
  {
    return context.getString(switch (way)
    {
      case None -> R.string.navigation_lane_unknown;
      case ReverseLeft -> R.string.navigation_direction_uturn_left;
      case ReverseRight -> R.string.navigation_direction_uturn_right;
      case SharpLeft -> R.string.navigation_direction_sharp_left;
      case Left -> R.string.navigation_direction_left;
      case MergeToLeft -> R.string.navigation_lane_merge_left;
      case SlightLeft -> R.string.navigation_direction_slight_left;
      case Through -> R.string.navigation_direction_straight;
      case SlightRight -> R.string.navigation_direction_slight_right;
      case MergeToRight -> R.string.navigation_lane_merge_right;
      case Right -> R.string.navigation_direction_right;
      case SharpRight -> R.string.navigation_direction_sharp_right;
    });
  }

  @Nullable
  static String lanes(Context context, @Nullable LaneInfo[] lanes)
  {
    if (lanes == null || lanes.length == 0)
      return null;
    List<String> descriptions = new ArrayList<>();
    for (int i = 0; i < lanes.length; ++i)
    {
      LaneInfo lane = lanes[i];
      List<String> ways = new ArrayList<>();
      for (LaneWay way : lane.mLaneWays)
        ways.add(laneWay(context, way));
      String text = ways.isEmpty() ? context.getString(R.string.navigation_lane_unknown) : TextUtils.join(", ", ways);
      if (lane.mActiveLaneWay != LaneWay.None)
      {
        if (lane.mLaneWays.length == 1 && lane.mLaneWays[0] == lane.mActiveLaneWay)
          text = context.getString(R.string.navigation_lane_recommended, text);
        else
          text += ". "
                + context.getString(R.string.navigation_lane_recommended_direction,
                                    laneWay(context, lane.mActiveLaneWay));
      }
      descriptions.add(context.getString(R.string.navigation_lane, i + 1, text));
    }
    return context.getString(R.string.navigation_lanes, lanes.length, TextUtils.join("; ", descriptions));
  }
}
