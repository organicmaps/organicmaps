package app.organicmaps.maplayer;

import android.content.Context;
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

  public static LayerBottomSheetItem create(@NonNull Context mContext, Mode mode,
                                            @NonNull OnItemClickListener<LayerBottomSheetItem> layerItemClickListener)
  {
    @DrawableRes
    int drawableResId = 0;
    @StringRes
    final int buttonTextResource = getTitleResId(mode);
    switch (mode)
    {
    case OUTDOORS: drawableResId = R.drawable.ic_layers_outdoors; break;
    case SUBWAY: drawableResId = R.drawable.ic_layers_subway; break;
    case ISOLINES: drawableResId = R.drawable.ic_layers_isoline; break;
    case TRAFFIC: drawableResId = R.drawable.ic_layers_traffic; break;
    case HIKING: drawableResId = R.drawable.ic_layers_hiking; break;
    case CYCLING: drawableResId = R.drawable.ic_layers_cycling; break;
    case SATELLITE: drawableResId = R.drawable.ic_layers_satellite; break;
    }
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
