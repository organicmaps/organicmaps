package app.organicmaps.maplayer;

import android.content.Context;
import android.util.AttributeSet;
import androidx.annotation.DrawableRes;
import app.organicmaps.R;
import com.google.android.material.floatingactionbutton.FloatingActionButton;

public class LayersButton extends FloatingActionButton
{
  private boolean mAreLayersActive = false;
  @DrawableRes
  private int mIconResId = R.drawable.ic_layers;

  public LayersButton(Context context)
  {
    super(context);
  }

  public LayersButton(Context context, AttributeSet attrs)
  {
    super(context, attrs);
  }

  public LayersButton(Context context, AttributeSet attrs, int defStyleAttr)
  {
    super(context, attrs, defStyleAttr);
  }

  @Override
  public int[] onCreateDrawableState(int extraSpace)
  {
    final int[] drawableState = super.onCreateDrawableState(extraSpace + 1);
    if (mAreLayersActive)
      mergeDrawableStates(drawableState, new int[] {R.attr.layers_enabled});
    return drawableState;
  }

  public void setHasActiveLayers(boolean areLayersActive)
  {
    mAreLayersActive = areLayersActive;
    refreshDrawableState();
  }

  public void updateState(boolean areLayersActive, boolean isSubwayEnabled, boolean isIsolinesOrOutdoorEnabled)
  {
    final int iconResId = resolveIconRes(isSubwayEnabled, isIsolinesOrOutdoorEnabled);
    if (mIconResId != iconResId)
    {
      mIconResId = iconResId;
      setImageResource(iconResId);
    }
    setHasActiveLayers(areLayersActive);
  }

  @DrawableRes
  public static int resolveIconRes(boolean isSubwayEnabled, boolean isIsolinesOrOutdoorEnabled)
  {
    if (isSubwayEnabled)
      return R.drawable.ic_layers_subway_active;
    if (isIsolinesOrOutdoorEnabled)
      return R.drawable.ic_layers_isolines_active;
    return R.drawable.ic_layers;
  }
}
