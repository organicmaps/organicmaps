package app.organicmaps.maplayer;

import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import androidx.annotation.NonNull;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.adapter.OnItemClickListener;
import app.organicmaps.sdk.maplayer.Mode;
import app.organicmaps.sdk.util.SharedPropertiesUtils;
import app.organicmaps.util.UiUtils;
import java.util.List;

class LayersAdapter extends RecyclerView.Adapter<LayerHolder>
{
  private final List<Mode> mModes;
  private final OnItemClickListener<Mode> mListener;

  LayersAdapter(@NonNull List<Mode> modes, @NonNull OnItemClickListener<Mode> listener)
  {
    mModes = modes;
    mListener = listener;
  }

  @NonNull
  @Override
  public LayerHolder onCreateViewHolder(ViewGroup parent, int viewType)
  {
    LayoutInflater inflater = LayoutInflater.from(parent.getContext());
    View root = inflater.inflate(R.layout.item_layer, parent, false);
    return new LayerHolder(root);
  }

  @Override
  public void onBindViewHolder(LayerHolder holder, int position)
  {
    final Mode mode = mModes.get(position);
    holder.itemView.setSelected(mode.isEnabled(holder.itemView.getContext()));
    holder.itemView.setOnClickListener(v -> mListener.onItemClick(v, mode));
    UiUtils.showIf(SharedPropertiesUtils.shouldShowNewMarkerForLayerMode(mode), holder.mNewMarker);
    switch (mode)
    {
    case OUTDOORS -> holder.setLayer(R.string.button_layer_outdoor, R.drawable.ic_layers_outdoors);
    case SUBWAY -> holder.setLayer(R.string.button_layer_subway, R.drawable.ic_layers_subway);
    case ISOLINES -> holder.setLayer(R.string.button_layer_terrain, R.drawable.ic_layers_isoline);
    case TRAFFIC -> holder.setLayer(R.string.button_layer_traffic, R.drawable.ic_layers_traffic);
    case HIKING -> holder.setLayer(R.string.button_layer_hiking, R.drawable.ic_layers_hiking);
    case CYCLING -> holder.setLayer(R.string.button_layer_cycling, R.drawable.ic_layers_cycling);
    case SATELLITE -> holder.setLayer(R.string.button_layer_satellite, R.drawable.ic_layers_satellite);
    }
  }

  @Override
  public int getItemCount()
  {
    return mModes.size();
  }
}
