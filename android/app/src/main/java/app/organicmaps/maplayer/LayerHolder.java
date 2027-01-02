package app.organicmaps.maplayer;

import android.view.View;
import android.widget.ImageView;
import android.widget.TextView;
import androidx.annotation.DrawableRes;
import androidx.annotation.NonNull;
import androidx.annotation.StringRes;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;

class LayerHolder extends RecyclerView.ViewHolder
{
  @NonNull
  private final ImageView mIcon;
  @NonNull
  private final TextView mTitle;
  @NonNull
  final View mNewMarker;

  LayerHolder(@NonNull View root)
  {
    super(root);
    mTitle = root.findViewById(R.id.name);
    mNewMarker = root.findViewById(R.id.marker);
    mIcon = root.findViewById(R.id.btn);
  }

  void setLayer(@StringRes int title, @DrawableRes int icon)
  {
    mTitle.setText(title);
    mIcon.setBackgroundResource(icon);
  }
}
