package app.organicmaps.editor;

import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.CheckBox;
import android.widget.CompoundButton;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.util.KeyValue;
import app.organicmaps.sdk.util.StringUtils;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

public class CuisineAdapter extends RecyclerView.Adapter<CuisineAdapter.ViewHolder>
{
  private final KeyValue[] mCuisines = Editor.nativeGetCuisines();
  private final List<KeyValue> mItems = new ArrayList<>(Arrays.asList(mCuisines));
  private final Set<String> mSelectedKeys = new HashSet<>(Arrays.asList(Editor.nativeGetSelectedCuisines()));
  private String mFilter = "";

  public void setFilter(@NonNull String filter)
  {
    filter = filter.trim();
    if (filter.equals(mFilter))
      return;
    mFilter = filter;
    mItems.clear();
    for (KeyValue cuisine : mCuisines)
      if (filter.isEmpty() || StringUtils.nativeContainsNormalized(cuisine.getKey(), filter)
          || StringUtils.nativeContainsNormalized(cuisine.getValue(), filter))
        mItems.add(cuisine);
    notifyDataSetChanged();
  }

  @Override
  public ViewHolder onCreateViewHolder(ViewGroup parent, int viewType)
  {
    return new ViewHolder(LayoutInflater.from(parent.getContext()).inflate(R.layout.item_cuisine, parent, false));
  }

  @Override
  public void onBindViewHolder(ViewHolder holder, int position)
  {
    holder.bind(position);
  }

  @Override
  public int getItemCount()
  {
    return mItems.size();
  }

  public String[] getCuisines()
  {
    return mSelectedKeys.toArray(new String[mSelectedKeys.size()]);
  }

  protected class ViewHolder extends RecyclerView.ViewHolder implements CompoundButton.OnCheckedChangeListener
  {
    final TextView cuisine;
    final CheckBox selected;

    public ViewHolder(View itemView)
    {
      super(itemView);
      cuisine = itemView.findViewById(R.id.cuisine);
      selected = itemView.findViewById(R.id.selected);
      selected.setOnCheckedChangeListener(this);
      itemView.setOnClickListener(v -> selected.toggle());
    }

    public void bind(int position)
    {
      final KeyValue item = mItems.get(position);
      cuisine.setText(item.getValue());
      selected.setOnCheckedChangeListener(null);
      selected.setChecked(mSelectedKeys.contains(item.getKey()));
      selected.setOnCheckedChangeListener(this);
    }

    @Override
    public void onCheckedChanged(CompoundButton buttonView, boolean isChecked)
    {
      final String key = mItems.get(getBindingAdapterPosition()).getKey();
      if (isChecked)
        mSelectedKeys.add(key);
      else
        mSelectedKeys.remove(key);
    }
  }
}
