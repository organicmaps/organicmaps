package app.organicmaps.settings;

import static app.organicmaps.settings.StorageProfilesFragment.resolveThemeColor;

import android.content.Context;
import android.content.res.ColorStateList;
import android.text.format.DateFormat;
import android.util.TypedValue;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ImageButton;
import android.widget.TextView;
import androidx.annotation.AttrRes;
import androidx.annotation.NonNull;
import androidx.core.content.ContextCompat;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import com.google.android.material.bottomsheet.BottomSheetDialog;
import java.util.Collections;
import java.util.Date;
import java.util.List;

public class StorageProfilesAdapter extends RecyclerView.Adapter<StorageProfilesAdapter.ViewHolder>
{
  public interface Listener
  {
    void onViewProfile(@NonNull StorageProfile profile);
    void onSyncProfile(@NonNull StorageProfile profile);
    void onTestProfile(@NonNull StorageProfile profile);
    void onToggleAutoSync(@NonNull StorageProfile profile, int position);
    void onEditProfile(@NonNull StorageProfile profile, int position);
    void onDeleteProfile(@NonNull StorageProfile profile, int position);
    void onStartDrag(@NonNull RecyclerView.ViewHolder viewHolder);
  }

  private final List<StorageProfile> mItems;
  private final Listener mListener;

  public StorageProfilesAdapter(@NonNull List<StorageProfile> items, @NonNull Listener listener)
  {
    mItems = items;
    mListener = listener;
  }

  @NonNull
  @Override
  public ViewHolder onCreateViewHolder(@NonNull ViewGroup parent, int viewType)
  {
    View view = LayoutInflater.from(parent.getContext()).inflate(R.layout.item_storage_profile, parent, false);
    return new ViewHolder(view);
  }

  @Override
  public void onBindViewHolder(@NonNull ViewHolder holder, int position)
  {
    StorageProfile item = mItems.get(position);
    Context context = holder.itemView.getContext();

    holder.nameView.setText(item.name);

    String typeText = context.getString(item.type.titleRes);

    StringBuilder subtitle = new StringBuilder(typeText);

    if (item.lastSync > 0)
    {
      Date syncDate = new Date(item.lastSync);
      String dateStr = DateFormat.getDateFormat(context).format(syncDate);
      String timeStr = DateFormat.getTimeFormat(context).format(syncDate);
      subtitle.append(" ")
          .append(context.getString(R.string.storage_last_sync))
          .append(": ")
          .append(dateStr)
          .append(" ")
          .append(timeStr);
    }

    holder.typeView.setText(subtitle.toString());

    int tintColor = item.autoSync ? ContextCompat.getColor(context, app.organicmaps.branding.R.color.base_accent)
                                  : resolveThemeColor(context, android.R.attr.textColorSecondary);
    holder.autoSyncBtn.setImageTintList(ColorStateList.valueOf(tintColor));

    holder.autoSyncBtn.setOnClickListener(v -> {
      int pos = holder.getBindingAdapterPosition();
      if (pos != RecyclerView.NO_POSITION)
        mListener.onToggleAutoSync(item, pos);
    });

    holder.moreBtn.setOnClickListener(v -> {
      int pos = holder.getBindingAdapterPosition();
      if (pos != RecyclerView.NO_POSITION)
        showBottomSheet(context, item, pos);
    });

    holder.moreBtn.setOnLongClickListener(v -> {
      mListener.onStartDrag(holder);
      return true;
    });

    holder.itemView.setOnClickListener(v -> mListener.onViewProfile(item));
  }

  public void onItemMove(int fromPosition, int toPosition)
  {
    if (fromPosition < toPosition)
    {
      for (int i = fromPosition; i < toPosition; i++)
        Collections.swap(mItems, i, i + 1);
    }
    else
    {
      for (int i = fromPosition; i > toPosition; i--)
        Collections.swap(mItems, i, i - 1);
    }
    notifyItemMoved(fromPosition, toPosition);
  }

  private void showBottomSheet(@NonNull Context context, @NonNull StorageProfile item, int position)
  {
    BottomSheetDialog dialog = new BottomSheetDialog(context, R.style.MwmTheme_BottomSheetDialog);
    View sheetView = LayoutInflater.from(context).inflate(R.layout.bottom_sheet_storage_profile, null);
    dialog.setContentView(sheetView);

    TextView titleView = sheetView.findViewById(R.id.sheet_title);
    titleView.setText(item.name);

    TextView syncAction = sheetView.findViewById(R.id.action_sync);
    TextView testAction = sheetView.findViewById(R.id.action_test);
    TextView editAction = sheetView.findViewById(R.id.action_edit);
    TextView deleteAction = sheetView.findViewById(R.id.action_delete);

    String foldersSummary = StorageProfilesManager.formatFoldersSummary(item, context);
    if (!foldersSummary.isEmpty())
    {
      syncAction.setVisibility(View.VISIBLE);
      syncAction.setOnClickListener(v -> {
        dialog.dismiss();
        mListener.onSyncProfile(item);
      });
    }
    else
    {
      syncAction.setVisibility(View.GONE);
    }

    testAction.setOnClickListener(v -> {
      dialog.dismiss();
      mListener.onTestProfile(item);
    });

    editAction.setOnClickListener(v -> {
      dialog.dismiss();
      mListener.onEditProfile(item, position);
    });

    deleteAction.setOnClickListener(v -> {
      dialog.dismiss();
      mListener.onDeleteProfile(item, position);
    });

    dialog.setOnShowListener(dialogInterface -> {
      com.google.android.material.bottomsheet.BottomSheetDialog d =
          (com.google.android.material.bottomsheet.BottomSheetDialog) dialogInterface;
      android.widget.FrameLayout bottomSheet = d.findViewById(com.google.android.material.R.id.design_bottom_sheet);
      if (bottomSheet != null)
      {
        com.google.android.material.bottomsheet.BottomSheetBehavior<android.widget.FrameLayout> behavior =
            com.google.android.material.bottomsheet.BottomSheetBehavior.from(bottomSheet);
        behavior.setState(com.google.android.material.bottomsheet.BottomSheetBehavior.STATE_EXPANDED);
        behavior.setSkipCollapsed(true);
      }
    });

    dialog.show();
  }

  @Override
  public int getItemCount()
  {
    return mItems.size();
  }

  static class ViewHolder extends RecyclerView.ViewHolder
  {
    final ImageButton autoSyncBtn;
    final ImageButton moreBtn;
    final View textContainer;
    final TextView nameView;
    final TextView typeView;

    ViewHolder(@NonNull View itemView)
    {
      super(itemView);
      autoSyncBtn = itemView.findViewById(R.id.btn_auto_sync);
      moreBtn = itemView.findViewById(R.id.btn_more);
      textContainer = itemView.findViewById(R.id.text_container);
      nameView = itemView.findViewById(R.id.profile_name);
      typeView = itemView.findViewById(R.id.profile_type);
    }
  }
}
