package app.organicmaps.sdk.widgets.lanes;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.Paint;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;
import androidx.annotation.ColorInt;
import androidx.annotation.ColorRes;
import androidx.annotation.DrawableRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.content.res.AppCompatResources;
import androidx.core.content.ContextCompat;
import app.organicmaps.sdk.routing.LaneInfo;
import app.organicmaps.sdk.routing.LaneWay;
import app.organicmaps.sdk.util.Assert;
import java.util.Objects;

public class LanesDrawable extends Drawable
{
  @ColorRes
  private static final int ACTIVE_LANE_TINT_RES = R.color.white_primary;
  @ColorRes
  private static final int INACTIVE_LANE_TINT_RES = R.color.white_38;

  // The preferred lane is a dark arrow on a bright tile.
  @ColorRes
  private static final int PREFERRED_LANE_ARROW_RES = R.color.lane_preferred_arrow;
  @ColorRes
  private static final int PREFERRED_LANE_TILE_RES = R.color.lane_preferred_tile;
  private static final float TILE_CORNER_RATIO = 0.2f;

  private static class TintColorInfo
  {
    @ColorInt
    public final int mActiveLaneTint;
    @ColorInt
    public final int mInactiveLaneTint;

    public TintColorInfo(@ColorInt int activeLaneTint, @ColorInt int inactiveLaneTint)
    {
      mActiveLaneTint = activeLaneTint;
      mInactiveLaneTint = inactiveLaneTint;
    }
  }

  private static class LaneDrawable
  {
    private final Drawable mDrawable;
    @Nullable
    private final Paint mTilePaint;

    private LaneDrawable(@NonNull final Context context, @NonNull LaneInfo laneInfo, int horizontalOffset,
                         TintColorInfo colorInfo)
    {
      final boolean isActive = laneInfo.mActiveLaneWay != LaneWay.None;
      @DrawableRes
      final int turnRes = isActive ? laneInfo.mActiveLaneWay.mTurnRes : laneInfo.mLaneWays[0].mTurnRes;
      // Other drawables of the same resource must keep their tint.
      mDrawable = Objects.requireNonNull(AppCompatResources.getDrawable(context, turnRes)).mutate();

      final int width = mDrawable.getIntrinsicWidth();
      final int height = mDrawable.getIntrinsicHeight();

      mDrawable.setBounds(horizontalOffset, 0, horizontalOffset + width, height);
      if (laneInfo.mIsPreferred)
      {
        mDrawable.setTint(ContextCompat.getColor(context, PREFERRED_LANE_ARROW_RES));
        mTilePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
        mTilePaint.setColor(ContextCompat.getColor(context, PREFERRED_LANE_TILE_RES));
      }
      else
      {
        mTilePaint = null;
        mDrawable.setTint(isActive ? colorInfo.mActiveLaneTint : colorInfo.mInactiveLaneTint);
      }
    }

    private void draw(@NonNull final Canvas canvas)
    {
      if (mTilePaint != null)
      {
        final RectF tile = new RectF(mDrawable.getBounds());
        final float radius = tile.height() * TILE_CORNER_RATIO;
        canvas.drawRoundRect(tile, radius, radius, mTilePaint);
      }
      mDrawable.draw(canvas);
    }
  }

  @NonNull
  private final LaneDrawable[] mLanes;

  private int mWidth;
  private int mHeight;

  public LanesDrawable(@NonNull final Context context, @NonNull LaneInfo[] lanes)
  {
    final TintColorInfo tintColorInfo = new TintColorInfo(ContextCompat.getColor(context, ACTIVE_LANE_TINT_RES),
                                                          ContextCompat.getColor(context, INACTIVE_LANE_TINT_RES));
    mLanes = createLaneDrawables(context, lanes, tintColorInfo);
  }

  public LanesDrawable(@NonNull final Context context, @NonNull LaneInfo[] lanes, @ColorInt int activeLaneTint,
                       @ColorInt int inactiveLaneTint)
  {
    final TintColorInfo tintColorInfo = new TintColorInfo(activeLaneTint, inactiveLaneTint);
    mLanes = createLaneDrawables(context, lanes, tintColorInfo);
  }

  @Override
  public int getIntrinsicWidth()
  {
    return mWidth;
  }

  @Override
  public int getIntrinsicHeight()
  {
    return mHeight;
  }

  @Override
  public void setBounds(int left, int top, int right, int bottom)
  {
    final int width = right - left;
    final int height = bottom - top;
    final float widthRatio = (float) width / mWidth;
    final float heightRatio = (float) height / mHeight;
    final float ratio = Math.min(widthRatio, heightRatio);

    final float widthForOneLane = ((float) mWidth / mLanes.length) * ratio;
    final float heightForOneLane = mHeight * ratio;

    mWidth = (int) (widthForOneLane * mLanes.length);
    mHeight = (int) heightForOneLane;

    float offsetX = (float) Math.abs(mWidth - width) / 2 + left;
    float offsetY = (float) Math.abs(mHeight - height) / 2 + top;
    for (final LaneDrawable drawable : mLanes)
    {
      final Rect bounds = drawable.mDrawable.getBounds();
      bounds.offsetTo((int) offsetX, (int) offsetY);
      bounds.right = (int) (bounds.left + widthForOneLane);
      bounds.bottom = (int) (bounds.top + heightForOneLane);
      offsetX += widthForOneLane;
    }

    super.setBounds(mLanes[0].mDrawable.getBounds().left, mLanes[0].mDrawable.getBounds().top,
                    mLanes[mLanes.length - 1].mDrawable.getBounds().right, mLanes[0].mDrawable.getBounds().bottom);
  }

  @Override
  public void draw(@NonNull Canvas canvas)
  {
    for (final LaneDrawable drawable : mLanes)
      drawable.draw(canvas);
  }

  @Override
  public void setAlpha(int alpha)
  {}

  @Override
  public void setColorFilter(@Nullable ColorFilter colorFilter)
  {}

  @Override
  public int getOpacity()
  {
    return PixelFormat.UNKNOWN;
  }

  @NonNull
  private LaneDrawable[] createLaneDrawables(@NonNull Context context, @NonNull LaneInfo[] lanes,
                                             @NonNull TintColorInfo tintColorInfo)
  {
    Assert.debug(lanes.length > 0, "lanes must contain at least one element");

    final LaneDrawable[] laneDrawables = new LaneDrawable[lanes.length];

    int totalWidth = 0;
    for (int i = 0; i < lanes.length; ++i)
    {
      laneDrawables[i] = new LaneDrawable(context, lanes[i], totalWidth, tintColorInfo);
      totalWidth += laneDrawables[i].mDrawable.getBounds().width();
    }

    mWidth = totalWidth;
    mHeight = laneDrawables[0].mDrawable.getBounds().height();
    return laneDrawables;
  }
}
