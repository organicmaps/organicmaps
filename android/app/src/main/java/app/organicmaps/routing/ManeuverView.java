package app.organicmaps.routing;

import android.content.Context;
import android.graphics.drawable.GradientDrawable;
import android.text.TextUtils;
import android.util.AttributeSet;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.content.ContextCompat;
import androidx.core.view.ViewCompat;
import app.organicmaps.R;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.util.Distance;
import app.organicmaps.sdk.widget.roadshield.RoadShieldUtils;
import app.organicmaps.sdk.widgets.lanes.LanesView;
import app.organicmaps.util.UiUtils;
import app.organicmaps.util.Utils;

/**
 * Navigation maneuver card: the turn arrow with the distance and the street beside it, the lane
 * strip below, and a tab hanging below the card with the maneuver after this one
 * (see {@link RoutingInfo#hasNextNextTurn()}).
 */
public class ManeuverView extends LinearLayout implements ManeuverPanel
{
  private final ImageView mTurnImage;
  private final TextView mDistance;
  private final TextView mStreet;
  private final LanesView mLanes;
  private final GradientDrawable mCardBackground = new GradientDrawable();
  private final float mCornerRadius;
  private final View mNextNextTurnFrame;
  private final ImageView mNextNextTurnImage;
  private final TextView mNextNextTurnStreet;

  public ManeuverView(@NonNull Context context, @Nullable AttributeSet attrs)
  {
    super(context, attrs);
    setOrientation(VERTICAL);
    // The children cast the shadows, and they fall outside this view.
    setClipChildren(false);
    setClipToPadding(false);
    LayoutInflater.from(context).inflate(R.layout.view_maneuver, this, true);
    mCornerRadius = getResources().getDimension(R.dimen.corner_radius_large);
    // Dark in both themes: the on_nav_card foreground colors are white regardless of the theme.
    mCardBackground.setColor(ContextCompat.getColor(context, R.color.nav_card_bg));
    ViewCompat.requireViewById(this, R.id.maneuver_card).setBackground(mCardBackground);
    mTurnImage = ViewCompat.requireViewById(this, R.id.maneuver_turn);
    mDistance = ViewCompat.requireViewById(this, R.id.maneuver_distance);
    mStreet = ViewCompat.requireViewById(this, R.id.maneuver_street);
    mLanes = ViewCompat.requireViewById(this, R.id.maneuver_lanes);
    mNextNextTurnFrame = ViewCompat.requireViewById(this, R.id.maneuver_next_next_turn_frame);
    mNextNextTurnImage = ViewCompat.requireViewById(mNextNextTurnFrame, R.id.maneuver_next_next_turn);
    mNextNextTurnStreet = ViewCompat.requireViewById(mNextNextTurnFrame, R.id.maneuver_next_next_turn_street);
    updateCardShape();
  }

  @Override
  public void onRtlPropertiesChanged(int layoutDirection)
  {
    super.onRtlPropertiesChanged(layoutDirection);
    updateCardShape();
  }

  /** Square bottom-start corner above the tab. */
  private void updateCardShape()
  {
    final float bottomStart = UiUtils.isVisible(mNextNextTurnFrame) ? 0 : mCornerRadius;
    final boolean isRtl = getLayoutDirection() == LAYOUT_DIRECTION_RTL;
    final float bottomLeft = isRtl ? mCornerRadius : bottomStart;
    final float bottomRight = isRtl ? bottomStart : mCornerRadius;
    mCardBackground.setCornerRadii(new float[] {mCornerRadius, mCornerRadius, mCornerRadius, mCornerRadius, bottomRight,
                                                bottomRight, bottomLeft, bottomLeft});
  }

  @Override
  public void updateVehicle(@NonNull RoutingInfo info)
  {
    mLanes.setLanes(info.lanes, info.lanesTrimmedLeft, info.lanesTrimmedRight);
    mTurnImage.setImageResource(info.carDirection.getTurnRes(info.exitNum));

    final boolean showNextNextTurn = info.hasNextNextTurn();
    showNextNextTurnFrame(showNextNextTurn);
    if (showNextNextTurn)
    {
      mNextNextTurnImage.setImageResource(info.nextCarDirection.getTurnRes());
      // A second maneuver that stays on the same street still needs its arrow, just not the name again.
      final boolean showStreet =
          !TextUtils.isEmpty(info.nextNextStreet) && !info.nextNextStreet.equals(info.nextStreet);
      UiUtils.showIf(showStreet, mNextNextTurnStreet);
      if (showStreet)
        mNextNextTurnStreet.setText(RoadShieldUtils.createStreetTextWithShields(
            info.nextNextStreet, info.nextNextStreetRoadShields, mNextNextTurnStreet.getTextSize()));
    }

    updateCommon(info);
  }

  @Override
  public void updatePedestrian(@NonNull RoutingInfo info)
  {
    mLanes.setLanes(null);
    mTurnImage.setImageResource(info.pedestrianDirection.getTurnRes());
    showNextNextTurnFrame(false);
    updateCommon(info);
  }

  /** The card's corner above the tab follows the tab, so reshape only when it appears or goes. */
  private void showNextNextTurnFrame(boolean show)
  {
    if (UiUtils.isVisible(mNextNextTurnFrame) == show)
      return;
    UiUtils.showIf(show, mNextNextTurnFrame);
    updateCardShape();
  }

  private void updateCommon(@NonNull RoutingInfo info)
  {
    // Off the route or while it is being rebuilt the core reports neither a turn nor street names,
    // so only the distance to the destination is left to show.
    final Distance distance = info.distToTurn.isValid() ? info.distToTurn : info.distToTarget;
    mDistance.setText(Utils.formatDistance(getContext(), distance));

    // The turn's target street, left blank when it is unnamed: the current road under a turn arrow
    // would read as the road to turn onto.
    final boolean hasStreet = !TextUtils.isEmpty(info.nextStreet);
    // INVISIBLE, not GONE: keeps the row height so the card doesn't jump between maneuvers.
    UiUtils.visibleIf(hasStreet, mStreet);
    if (hasStreet)
      mStreet.setText(RoadShieldUtils.createStreetTextWithShields(info.nextStreet, info.nextStreetRoadShields,
                                                                  mStreet.getTextSize()));
  }
}
