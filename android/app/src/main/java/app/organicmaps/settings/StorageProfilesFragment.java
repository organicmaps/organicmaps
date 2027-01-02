package app.organicmaps.settings;

import android.content.Context;
import android.os.Bundle;
import android.util.TypedValue;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import android.widget.Toast;
import androidx.annotation.AttrRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.appcompat.widget.Toolbar;
import androidx.core.content.ContextCompat;
import androidx.core.view.ViewCompat;
import androidx.recyclerview.widget.DividerItemDecoration;
import androidx.recyclerview.widget.ItemTouchHelper;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmFragment;
import app.organicmaps.util.WindowInsetUtils.ScrollableContentInsetsListener;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import java.util.List;

public class StorageProfilesFragment
    extends BaseMwmFragment implements StorageProfilesAdapter.Listener, StorageProfilesManager.ProfilesUpdatedListener
{
  private StorageProfilesAdapter mAdapter;
  private View mListContainer;
  private RecyclerView mRecyclerView;
  private TextView mEmptyView;
  private TextView mToggleAllBtn;
  private ItemTouchHelper mItemTouchHelper;

  @Override
  public void onStart()
  {
    super.onStart();
    StorageProfilesManager.getInstance().addProfilesUpdatedListener(this);
  }

  @Override
  public void onStop()
  {
    StorageProfilesManager.getInstance().removeProfilesUpdatedListener(this);
    super.onStop();
  }

  @Override
  public void onStorageProfilesUpdated()
  {
    if (mAdapter != null)
    {
      mAdapter.notifyDataSetChanged();
      updateUiState();
    }
  }

  @Override
  public void onResume()
  {
    super.onResume();
    Toolbar toolbar = requireActivity().findViewById(R.id.toolbar);
    if (toolbar != null)
      toolbar.setTitle(R.string.prefs_storage_profiles);

    StorageProfilesManager.getInstance().reloadFromNative();
    if (mAdapter != null)
    {
      mAdapter.notifyDataSetChanged();
      updateUiState();
    }
  }

  public static int resolveThemeColor(@NonNull Context context, @AttrRes int attrRes)
  {
    TypedValue typedValue = new TypedValue();
    context.getTheme().resolveAttribute(attrRes, typedValue, true);
    return typedValue.data;
  }

  @Override
  public View onCreateView(@NonNull LayoutInflater inflater, ViewGroup container, Bundle savedInstanceState)
  {
    View root = inflater.inflate(R.layout.fragment_storage_profiles, container, false);

    mListContainer = root.findViewById(R.id.list_container);
    mRecyclerView = root.findViewById(R.id.profiles_list);
    mEmptyView = root.findViewById(R.id.empty_view);
    mToggleAllBtn = root.findViewById(R.id.btn_toggle_all);
    mEmptyView.setText(R.string.no_storage_profiles);

    DividerItemDecoration divider = new DividerItemDecoration(requireContext(), DividerItemDecoration.VERTICAL);
    mRecyclerView.addItemDecoration(divider);

    List<StorageProfile> profiles = StorageProfilesManager.getInstance(requireContext()).getProfiles();
    mAdapter = new StorageProfilesAdapter(profiles, this);
    mRecyclerView.setAdapter(mAdapter);

    setupDragAndDrop();

    mToggleAllBtn.setOnClickListener(v -> toggleAllProfiles());

    root.findViewById(R.id.btn_add_profile)
        .setOnClickListener(
            v
            -> ((SettingsActivity) requireActivity())
                   .stackFragment(StorageProfileEditFragment.class, getString(R.string.add_storage_profile), null));

    ViewCompat.setOnApplyWindowInsetsListener(root, new ScrollableContentInsetsListener(root));

    updateUiState();
    return root;
  }

  private void setupDragAndDrop()
  {
    ItemTouchHelper.SimpleCallback dragCallback =
        new ItemTouchHelper.SimpleCallback(ItemTouchHelper.UP | ItemTouchHelper.DOWN, 0) {
          @Override
          public boolean isLongPressDragEnabled()
          {
            return false;
          }

          @Override
          public boolean onMove(@NonNull RecyclerView recyclerView, @NonNull RecyclerView.ViewHolder viewHolder,
                                @NonNull RecyclerView.ViewHolder target)
          {
            int fromPos = viewHolder.getBindingAdapterPosition();
            int toPos = target.getBindingAdapterPosition();
            if (fromPos == RecyclerView.NO_POSITION || toPos == RecyclerView.NO_POSITION)
              return false;

            mAdapter.onItemMove(fromPos, toPos);
            return true;
          }

          @Override
          public void onSwiped(@NonNull RecyclerView.ViewHolder viewHolder, int direction)
          {}

          @Override
          public void onSelectedChanged(@Nullable RecyclerView.ViewHolder viewHolder, int actionState)
          {
            super.onSelectedChanged(viewHolder, actionState);
            if (actionState == ItemTouchHelper.ACTION_STATE_DRAG && viewHolder != null)
            {
              viewHolder.itemView.setAlpha(0.85f);
              viewHolder.itemView.setElevation(8f);
            }
          }

          @Override
          public void clearView(@NonNull RecyclerView recyclerView, @NonNull RecyclerView.ViewHolder viewHolder)
          {
            super.clearView(recyclerView, viewHolder);
            viewHolder.itemView.setAlpha(1.0f);
            viewHolder.itemView.setElevation(0f);
            StorageProfilesManager.getInstance().persistOrderAndVisibility();
          }
        };

    mItemTouchHelper = new ItemTouchHelper(dragCallback);
    mItemTouchHelper.attachToRecyclerView(mRecyclerView);
  }

  private void updateUiState()
  {
    List<StorageProfile> profiles = StorageProfilesManager.getInstance().getProfiles();
    boolean isEmpty = profiles.isEmpty();
    mEmptyView.setVisibility(isEmpty ? View.VISIBLE : View.GONE);
    mListContainer.setVisibility(isEmpty ? View.GONE : View.VISIBLE);

    if (!isEmpty)
    {
      boolean hasAutoSync = hasAnyAutoSyncProfile(profiles);
      int color = hasAutoSync
                    ? resolveThemeColor(mToggleAllBtn.getContext(), android.R.attr.textColorSecondary)
                    : ContextCompat.getColor(mToggleAllBtn.getContext(), app.organicmaps.branding.R.color.base_accent);
      mToggleAllBtn.setTextColor(color);
    }
  }

  private boolean hasAnyAutoSyncProfile(@NonNull List<StorageProfile> profiles)
  {
    for (StorageProfile profile : profiles)
    {
      if (profile.autoSync)
        return true;
    }
    return false;
  }

  private void toggleAllProfiles()
  {
    List<StorageProfile> profiles = StorageProfilesManager.getInstance().getProfiles();
    boolean targetVisibility = !hasAnyAutoSyncProfile(profiles);
    for (StorageProfile profile : profiles)
    {
      profile.autoSync = targetVisibility;
    }
    StorageProfilesManager.getInstance().persistOrderAndVisibility();
    mAdapter.notifyDataSetChanged();
    updateUiState();
  }

  @Override
  public void onStartDrag(@NonNull RecyclerView.ViewHolder viewHolder)
  {
    if (mItemTouchHelper != null)
      mItemTouchHelper.startDrag(viewHolder);
  }

  @Override
  public void onViewProfile(@NonNull StorageProfile profile)
  {
    Bundle args = new Bundle();
    args.putString(StorageProfileEditFragment.ARG_PROFILE_ID, profile.id);
    args.putBoolean(StorageProfileEditFragment.ARG_READ_ONLY, true);
    ((SettingsActivity) requireActivity()).stackFragment(StorageProfileEditFragment.class, profile.name, args);
  }

  @Override
  public void onSyncProfile(@NonNull StorageProfile profile)
  {
    startProfileSync(profile, "ask");
  }

  private void startProfileSync(@NonNull StorageProfile profile, @NonNull String conflictResolution)
  {
    String foldersSummary = StorageProfilesManager.formatFoldersSummary(profile, requireContext());
    Toast
        .makeText(requireContext(), getString(R.string.storage_syncing) + " " + foldersSummary + " <-> " + profile.name,
                  Toast.LENGTH_SHORT)
        .show();

    StorageProfilesManager.getInstance().syncProfile(
        profile, conflictResolution, new StorageProfilesManager.SyncCallback() {
          @Override
          public void onSuccess(boolean isReadOnly, int totalCount, int updatedCount, long newLastSyncMs)
          {
            if (!isAdded())
              return;

            if (mAdapter != null)
              mAdapter.notifyDataSetChanged();

            String message = (updatedCount == 0)
                               ? getString(R.string.storage_sync_success_no_changes, totalCount)
                               : getString(R.string.storage_sync_success_message, totalCount, updatedCount);
            if (isReadOnly)
              message += getString(R.string.storage_sync_success_ro_suffix);

            new MaterialAlertDialogBuilder(requireContext(), R.style.MwmTheme_AlertDialog)
                .setTitle(R.string.storage_sync_success_title)
                .setMessage(message)
                .setPositiveButton(R.string.ok, null)
                .show();
          }

          @Override
          public void onConflict(@NonNull List<StorageProfilesManager.SyncConflictItem> conflicts)
          {
            if (!isAdded())
              return;

            StringBuilder details = new StringBuilder();
            for (int i = 0; i < conflicts.size(); i++)
            {
              StorageProfilesManager.SyncConflictItem c = conflicts.get(i);
              if (i > 0)
                details.append("\n");
              details.append("• ")
                  .append(c.folderName)
                  .append(" (")
                  .append(c.bookmarksCount)
                  .append(" / ")
                  .append(c.tracksCount)
                  .append(")");
            }

            new MaterialAlertDialogBuilder(requireContext(), R.style.MwmTheme_AlertDialog)
                .setTitle(R.string.storage_sync_conflict_title)
                .setMessage(getString(R.string.storage_sync_conflict_message, details.toString()))
                .setPositiveButton(R.string.storage_sync_conflict_merge,
                                   (dlg, which) -> startProfileSync(profile, "merge"))
                .setNeutralButton(R.string.storage_sync_conflict_replace,
                                  (dlg, which) -> startProfileSync(profile, "replace"))
                .setNegativeButton(R.string.cancel, null)
                .show();
          }

          @Override
          public void onError(@NonNull String errorMessage)
          {
            if (!isAdded())
              return;

            new MaterialAlertDialogBuilder(requireContext(), R.style.MwmTheme_AlertDialog)
                .setTitle(R.string.storage_sync_failed_title)
                .setMessage(errorMessage)
                .setPositiveButton(R.string.ok, null)
                .show();
          }
        });
  }

  @Override
  public void onTestProfile(@NonNull StorageProfile profile)
  {
    Toast
        .makeText(requireContext(),
                  getString(R.string.storage_testing_connection) + " (" + profile.host + ":" + profile.port + ")",
                  Toast.LENGTH_SHORT)
        .show();

    StorageProfilesManager.getInstance().testConnection(profile, (success, isReadOnly, errorMessage) -> {
      if (!isAdded())
        return;

      int titleRes = success ? R.string.storage_connection_success_title : R.string.storage_connection_failed_title;
      String message = success ? getString(isReadOnly ? R.string.storage_connection_success_ro
                                                      : R.string.storage_connection_success_rw)
                               : errorMessage;

      new MaterialAlertDialogBuilder(requireContext(), R.style.MwmTheme_AlertDialog)
          .setTitle(titleRes)
          .setMessage(message)
          .setPositiveButton(R.string.ok, null)
          .show();
    });
  }

  @Override
  public void onToggleAutoSync(@NonNull StorageProfile profile, int position)
  {
    profile.autoSync = !profile.autoSync;
    StorageProfilesManager.getInstance().save(profile);
    mAdapter.notifyItemChanged(position);
    updateUiState();
  }

  @Override
  public void onEditProfile(@NonNull StorageProfile profile, int position)
  {
    Bundle args = new Bundle();
    args.putString(StorageProfileEditFragment.ARG_PROFILE_ID, profile.id);
    ((SettingsActivity) requireActivity())
        .stackFragment(StorageProfileEditFragment.class, getString(R.string.edit), args);
  }

  @Override
  public void onDeleteProfile(@NonNull StorageProfile profile, int position)
  {
    new MaterialAlertDialogBuilder(requireContext(), R.style.MwmTheme_AlertDialog)
        .setTitle(R.string.delete)
        .setMessage(R.string.delete_profile_confirmation)
        .setPositiveButton(R.string.delete,
                           (dlg, which) -> {
                             StorageProfilesManager.getInstance().delete(profile);
                             mAdapter.notifyItemRemoved(position);
                             updateUiState();
                           })
        .setNegativeButton(R.string.cancel, null)
        .show();
  }
}
