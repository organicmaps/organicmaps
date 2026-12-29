package app.organicmaps.settings;

import android.app.Dialog;
import android.app.ProgressDialog;
import android.os.Bundle;
import android.text.format.Formatter;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ListView;
import android.widget.TextView;
import androidx.activity.result.ActivityResultLauncher;
import androidx.annotation.NonNull;
import androidx.lifecycle.MutableLiveData;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.settings.StorageItem;
import app.organicmaps.sdk.settings.StoragePathManager;
import app.organicmaps.sdk.util.Config;
import app.organicmaps.sdk.util.StorageUtils;
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.util.SharingUtils;
import app.organicmaps.util.Utils;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import java.io.File;
import java.util.List;

public class StoragePathFragment extends BaseSettingsFragment
{
  // A move outlives the settings screen that started it.
  private static final MutableLiveData<Boolean> sMoving = new MutableLiveData<>();
  private TextView mHeader;

  private StoragePathAdapter mAdapter;
  private StoragePathManager mPathManager;

  private ActivityResultLauncher<SharingUtils.SharingIntent> shareLauncher;
  @Override
  protected int getLayoutRes()
  {
    return R.layout.fragment_prefs_storage;
  }

  @Override
  public View onCreateView(LayoutInflater inflater, ViewGroup container, Bundle savedInstanceState)
  {
    View root = super.onCreateView(inflater, container, savedInstanceState);
    mPathManager = new StoragePathManager(requireActivity());
    mAdapter = new StoragePathAdapter(mPathManager, requireActivity());

    mHeader = root.findViewById(R.id.header);
    final ListView list = root.findViewById(R.id.list);
    list.setOnItemClickListener((parent, view, position, id) -> changeStorage(position));
    list.setAdapter(mAdapter);
    sMoving.observe(getViewLifecycleOwner(), moving -> {
      list.setEnabled(!moving);
      if (!moving && isResumed())
        refreshStorages();
    });

    shareLauncher = SharingUtils.RegisterLauncher(this);

    return root;
  }

  @Override
  public void onResume()
  {
    super.onResume();
    mPathManager.startExternalStorageWatching((items, idx) -> updateList());
    refreshStorages();
  }

  private void refreshStorages()
  {
    mPathManager.scanAvailableStorages();
    updateList();
  }

  @Override
  public void onPause()
  {
    mPathManager.stopExternalStorageWatching();
    super.onPause();
  }

  private void updateList()
  {
    final long dirSize = StorageUtils.getDirSizeRecursively(new File(Framework.nativeGetWritableDir()),
                                                            StoragePathManager.MOVABLE_FILES_FILTER);
    mHeader.setText(getString(R.string.maps_storage_downloaded) + ": "
                    + Formatter.formatShortFileSize(requireActivity(), dirSize));
    mAdapter.update(dirSize);
  }

  /**
   * Asks for user confirmation and starts to move to a new storage location.
   *
   * @param newIndex new storage location index
   */
  public void changeStorage(int newIndex)
  {
    final int currentIndex = mPathManager.mCurrentStorageIndex;
    final List<StorageItem> storages = mPathManager.mStorages;
    if (newIndex == currentIndex || currentIndex == -1 || storages.get(newIndex).mIsReadonly
        || !mAdapter.isStorageBigEnough(newIndex))
      return;

    final String oldPath = storages.get(currentIndex).mPath;
    final String newPath = storages.get(newIndex).mPath;

    new MaterialAlertDialogBuilder(requireActivity(), R.style.MwmTheme_AlertDialog)
        .setCancelable(false)
        .setTitle(R.string.move_maps)
        .setPositiveButton(R.string.ok, (dlg, which) -> moveStorage(newPath, oldPath))
        .setNegativeButton(R.string.cancel, (dlg, which) -> dlg.dismiss())
        .create()
        .show();
  }

  @SuppressWarnings("deprecation") // https://github.com/organicmaps/organicmaps/issues/3629
  private Dialog showProgressDialog()
  {
    final ProgressDialog dialog = new ProgressDialog(requireActivity(), R.style.MwmTheme_ProgressDialog);
    dialog.setMessage(getString(R.string.wait_several_minutes));
    dialog.setProgressStyle(ProgressDialog.STYLE_SPINNER);
    dialog.setIndeterminate(true);
    dialog.setCancelable(false);
    dialog.show();
    return dialog;
  }

  /**
   * Shows a progress dialog and runs a move files thread.
   */
  private void moveStorage(@NonNull final String newPath, @NonNull final String oldPath)
  {
    if (Boolean.TRUE.equals(sMoving.getValue()) || !oldPath.equals(Config.getStoragePath()))
      return;
    final Dialog dialog = showProgressDialog();
    sMoving.setValue(true);
    ThreadPool.getStorage().execute(() -> {
      final Runnable cleanup = StoragePathManager.copyMapsForMove(newPath, oldPath);

      UiThread.run(() -> {
        if (cleanup != null)
        {
          Framework.nativeChangeWritableDir(newPath);
          Config.setStoragePath(newPath);
          ThreadPool.getStorage().execute(cleanup);
        }
        sMoving.setValue(false);
        if (!isAdded() || getView() == null)
          return;
        if (dialog.isShowing())
          dialog.dismiss();

        if (cleanup == null)
        {
          new MaterialAlertDialogBuilder(requireActivity(), R.style.MwmTheme_AlertDialog)
              .setTitle(R.string.move_maps_error)
              .setPositiveButton(
                  R.string.report_a_bug,
                  (dlg, which) -> Utils.sendBugReport(shareLauncher, requireActivity(), "Error moving map files", ""))
              .show();
        }
      });
    });
  }

  @Override
  public boolean onBackPressed()
  {
    return false;
  }
}
