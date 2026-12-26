package app.organicmaps.sdk.car;

import android.graphics.Bitmap;
import android.text.TextUtils;
import android.text.style.CharacterStyle;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.CarContext;
import androidx.car.app.model.CarColor;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.CarIconSpan;
import androidx.car.app.navigation.model.Destination;
import androidx.car.app.navigation.model.Lane;
import androidx.car.app.navigation.model.Step;
import androidx.car.app.navigation.model.TravelEstimate;
import androidx.car.app.navigation.model.Trip;
import androidx.core.graphics.drawable.IconCompat;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.routing.LaneInfo;
import app.organicmaps.sdk.routing.LaneWay;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.util.Distance;
import app.organicmaps.sdk.util.Graphics;
import app.organicmaps.sdk.widget.roadshield.RoadShieldDrawable;
import app.organicmaps.sdk.widget.roadshield.RoadShieldUtils;
import app.organicmaps.sdk.widgets.lanes.LanesDrawable;
import java.time.ZonedDateTime;
import java.util.Objects;

public final class RoutingUtils
{
  private RoutingUtils() {}

  @NonNull
  public static Trip createTrip(@NonNull final CarContext context, @Nullable final RoutingInfo info,
                                @Nullable MapObject endPoint, @Nullable Destination trackDestination,
                                @NonNull CarColor distanceColor)
  {
    final Trip.Builder builder = new Trip.Builder();

    // Off a followed track the core keeps the destination estimate but drops the maneuver.
    // A road route without a maneuver is still being built.
    final boolean hasManeuver = info != null && info.distToTurn.isValid();
    if (info == null || !info.distToTarget.isValid() || (!hasManeuver && trackDestination == null))
    {
      builder.setLoading(true);
      return builder.build();
    }

    builder.setCurrentRoad(info.currentStreet);

    builder.addDestination(trackDestination != null ? trackDestination : createRoadDestination(endPoint),
                           createTravelEstimate(info.distToTarget, info.totalTimeInSeconds, distanceColor));
    if (!hasManeuver)
      return builder.build();

    // TODO (AndrewShkrob): Use real distance and time estimates
    builder.addStep(createCurrentStep(context, info), createTravelEstimate(info.distToTurn, 0, distanceColor));
    if (!TextUtils.isEmpty(info.nextStreet))
      builder.addStep(createNextStep(context, info), createTravelEstimate(Distance.EMPTY, 0, distanceColor));
    return builder.build();
  }

  @NonNull
  private static Destination createRoadDestination(@Nullable MapObject endPoint)
  {
    final Destination.Builder builder = new Destination.Builder();
    if (endPoint != null)
    {
      builder.setName(endPoint.getName());
      builder.setAddress(Objects.requireNonNullElse(endPoint.getAddress(), ""));
    }
    else
      builder.setName(" ");
    return builder.build();
  }

  @NonNull
  private static Step createCurrentStep(@NonNull final CarContext context, @NonNull RoutingInfo info)
  {
    final Step.Builder builder = new Step.Builder();
    builder.setCue(RoadShieldUtils.createStreetTextWithShields(RoutingUtils::createRoadShieldSpan, info.nextStreet,
                                                               info.nextStreetRoadShields, 40f, /* drawOutline */
                                                               false));
    builder.setRoad(info.nextStreet);
    builder.setManeuver(RoutingHelpers.createManeuver(context, info.carDirection, info.exitNum));
    if (info.lanes != null)
    {
      for (final LaneInfo laneInfo : info.lanes)
        builder.addLane(createLane(laneInfo));
      final LanesDrawable lanesDrawable = new LanesDrawable(context, info.lanes);
      final Bitmap lanesBitmap = Graphics.drawableToBitmap(lanesDrawable);
      builder.setLanesImage(new CarIcon.Builder(IconCompat.createWithBitmap(lanesBitmap)).build());
    }

    return builder.build();
  }

  @NonNull
  static Lane createLane(@NonNull LaneInfo laneInfo)
  {
    final Lane.Builder builder = new Lane.Builder();
    final LaneWay activeWay = laneInfo.mActiveLaneWay;
    // An unrestricted lane has no tagged direction; the core supplies its recommended turn separately.
    if (activeWay != LaneWay.None
        && (laneInfo.mLaneWays.length == 0
            || (laneInfo.mLaneWays.length == 1 && laneInfo.mLaneWays[0] == LaneWay.None)))
      return builder.addDirection(RoutingHelpers.createLaneDirection(activeWay, /* isRecommended */ true)).build();

    for (final LaneWay laneWay : laneInfo.mLaneWays)
      builder.addDirection(RoutingHelpers.createLaneDirection(
          laneWay, /* isRecommended */ activeWay != LaneWay.None && laneWay == activeWay));
    return builder.build();
  }

  @NonNull
  private static Step createNextStep(@NonNull final CarContext context, @NonNull RoutingInfo info)
  {
    final Step.Builder builder = new Step.Builder();
    builder.setCue(RoadShieldUtils.createStreetTextWithShields(RoutingUtils::createRoadShieldSpan, info.nextNextStreet,
                                                               info.nextNextStreetRoadShields, 40f,
                                                               /* drawOutline */ false));
    builder.setManeuver(RoutingHelpers.createManeuver(context, info.nextCarDirection, 0));

    return builder.build();
  }

  @SuppressWarnings("NewApi") // ZonedDateTime is backported for Android versions below 8.0.
  @NonNull
  private static TravelEstimate createTravelEstimate(@NonNull Distance distance, int time,
                                                     @NonNull CarColor distanceColor)
  {
    return new TravelEstimate.Builder(RoutingHelpers.createDistance(distance), ZonedDateTime.now().plusSeconds(time))
        .setRemainingTimeSeconds(time)
        .setRemainingDistanceColor(distanceColor)
        .build();
  }

  @NonNull
  private static CharacterStyle createRoadShieldSpan(@NonNull RoadShieldDrawable roadShieldDrawable)
  {
    final CarIcon carIcon =
        new CarIcon.Builder(IconCompat.createWithBitmap(Graphics.drawableToBitmap(roadShieldDrawable))).build();
    return CarIconSpan.create(carIcon, CarIconSpan.ALIGN_BOTTOM);
  }
}
