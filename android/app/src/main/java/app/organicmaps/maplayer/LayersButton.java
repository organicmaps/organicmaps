package app.organicmaps.maplayer;

import android.content.Context;
import android.util.AttributeSet;
import androidx.annotation.DrawableRes;
import androidx.annotation.Nullable;
import androidx.core.view.ViewCompat;
import app.organicmaps.R;
import app.organicmaps.sdk.maplayer.Mode;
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

  public void setActiveLayer(@Nullable Mode activeMode)
  {
    final int iconResId = resolveIconRes(activeMode);
    if (mIconResId != iconResId)
    {
      mIconResId = iconResId;
      setImageResource(iconResId);
    }
    final CharSequence stateDescription =
        activeMode == null ? null : getContext().getString(LayerBottomSheetItem.getTitleResId(activeMode));
    ViewCompat.setStateDescription(this, stateDescription);
    final boolean areLayersActive = activeMode != null;
    if (mAreLayersActive != areLayersActive)
    {
      mAreLayersActive = areLayersActive;
      refreshDrawableState();
    }
  }

  @DrawableRes
  private static int resolveIconRes(@Nullable Mode activeMode)
  {
    if (activeMode == null)
      return R.drawable.ic_layers;
    return switch (activeMode)
    {
      case SUBWAY -> R.drawable.ic_layers_subway_active;
      case ISOLINES, OUTDOORS, HIKING, CYCLING -> R.drawable.ic_layers_isolines_active;
      case TRAFFIC, SATELLITE -> R.drawable.ic_layers;
    };
  }
}
