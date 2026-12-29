package app.organicmaps.maplayer;

import android.view.View;
import androidx.annotation.AttrRes;
import androidx.annotation.DrawableRes;
import androidx.annotation.NonNull;
import androidx.annotation.StringRes;
import app.organicmaps.R;
import app.organicmaps.adapter.OnItemClickListener;
import app.organicmaps.sdk.maplayer.Mode;
import app.organicmaps.util.ThemeUtils;

public class LayerBottomSheetItem
{
  @DrawableRes
  private final int mDrawableResId;
  @StringRes
  private final int mTitleResId;
  @NonNull
  private final Mode mMode;
  @NonNull
  private final OnItemClickListener<LayerBottomSheetItem> mItemClickListener;

  LayerBottomSheetItem(@DrawableRes int drawableResId, @StringRes int titleResId, @NonNull Mode mode,
                       @NonNull OnItemClickListener<LayerBottomSheetItem> itemClickListener)
  {
    mDrawableResId = drawableResId;
    mTitleResId = titleResId;
    mMode = mode;
    mItemClickListener = itemClickListener;
  }

  @StringRes
  static int getTitleResId(@NonNull Mode mode)
  {
    return switch (mode)
    {
      case OUTDOORS -> R.string.button_layer_outdoor;
      case SUBWAY -> R.string.button_layer_subway;
      case ISOLINES -> R.string.button_layer_terrain;
      case TRAFFIC -> R.string.button_layer_traffic;
      case HIKING -> R.string.button_layer_hiking;
      case CYCLING -> R.string.button_layer_cycling;
      case SATELLITE -> R.string.button_layer_satellite;
    };
  }

  public static LayerBottomSheetItem create(@NonNull Mode mode,
                                            @NonNull OnItemClickListener<LayerBottomSheetItem> layerItemClickListener)
  {
    @DrawableRes
    final int drawableResId = switch (mode)
    {
      case OUTDOORS -> R.drawable.ic_layers_outdoors;
      case SUBWAY -> R.drawable.ic_layers_subway;
      case ISOLINES -> R.drawable.ic_layers_isoline;
      case TRAFFIC -> R.drawable.ic_layers_traffic;
      case HIKING -> R.drawable.ic_layers_hiking;
      case CYCLING -> R.drawable.ic_layers_cycling;
      case SATELLITE -> R.drawable.ic_layers_satellite;
    };
    @StringRes
    final int buttonTextResource = getTitleResId(mode);
    return new LayerBottomSheetItem(drawableResId, buttonTextResource, mode, layerItemClickListener);
  }

  @NonNull
  public Mode getMode()
  {
    return mMode;
  }

  @DrawableRes
  public int getDrawable()
  {
    return mDrawableResId;
  }

  @StringRes
  public int getTitle()
  {
    return mTitleResId;
  }

  public void onClick(@NonNull View v, @NonNull LayerBottomSheetItem item)
  {
    mItemClickListener.onItemClick(v, item);
  }
}
