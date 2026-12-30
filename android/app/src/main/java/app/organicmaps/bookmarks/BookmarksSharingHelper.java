package app.organicmaps.bookmarks;

import android.app.Dialog;
import android.app.ProgressDialog;
import android.content.Context;
import androidx.activity.result.ActivityResultLauncher;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.fragment.app.Fragment;
import androidx.lifecycle.Lifecycle;
import androidx.lifecycle.LifecycleEventObserver;
import app.organicmaps.R;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager.BookmarksSharingListener;
import app.organicmaps.sdk.bookmarks.data.BookmarkSharingResult;
import app.organicmaps.sdk.bookmarks.data.FileType;
import app.organicmaps.sdk.bookmarks.data.Track;
import app.organicmaps.sdk.util.log.Logger;
import app.organicmaps.util.SharingUtils;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;

public final class BookmarksSharingHelper
{
  private static final String TAG = BookmarksSharingHelper.class.getSimpleName();
  private final Fragment mFragment;
  private final ActivityResultLauncher<SharingUtils.SharingIntent> mLauncher;

  public BookmarksSharingHelper(@NonNull Fragment fragment)
  {
    mFragment = fragment;
    mLauncher = SharingUtils.RegisterLauncher(fragment);
  }

  public void shareCategory(@NonNull BookmarkCategory category, @NonNull FileType fileType)
  {
    final Runnable export = ()
        -> BookmarkManager.INSTANCE.prepareCategoriesForSharing(new long[] {category.getId()}, fileType,
                                                                beginSharing(null));
    if (fileType == FileType.Gpx && category.getAreasCount() > 0)
      showDialog(new MaterialAlertDialogBuilder(mFragment.requireContext(), R.style.MwmTheme_AlertDialog)
                     .setTitle(R.string.export_file_gpx)
                     .setMessage(R.string.gpx_export_areas_hint)
                     .setNegativeButton(R.string.cancel, null)
                     .setPositiveButton(R.string.export_file_gpx, (dialog, which) -> export.run())
                     .create());
    else
      export.run();
  }

  public void shareTrack(@NonNull Track track, @NonNull FileType fileType)
  {
    BookmarkManager.INSTANCE.prepareTrackForSharing(track.getTrackId(), fileType, beginSharing(track.getName()));
  }

  public void shareAll()
  {
    BookmarkManager.INSTANCE.prepareAllFilesForSharing(beginSharing(null));
  }

  private void showDialog(@NonNull Dialog dialog)
  {
    final var lifecycle = mFragment.getViewLifecycleOwner().getLifecycle();
    final LifecycleEventObserver dismiss = (owner, event) ->
    {
      if (event == Lifecycle.Event.ON_DESTROY)
        dialog.dismiss();
    };
    lifecycle.addObserver(dismiss);
    dialog.setOnDismissListener(d -> lifecycle.removeObserver(dismiss));
    dialog.show();
  }

  @NonNull
  private BookmarksSharingListener beginSharing(@Nullable String trackName)
  {
    final var activity = mFragment.requireActivity();
    final var progress = new ProgressDialog(activity, R.style.MwmTheme_ProgressDialog);
    progress.setMessage(activity.getString(R.string.please_wait));
    progress.setCancelable(false);
    showDialog(progress);

    // A replacement view can start its own export while this one is still being written.
    final var lifecycle = mFragment.getViewLifecycleOwner().getLifecycle();
    return result ->
    {
      if (lifecycle.getCurrentState() == Lifecycle.State.DESTROYED)
        return;
      progress.dismiss();
      if (!activity.isFinishing())
        onPrepared(activity, result, trackName);
    };
  }

  private void onPrepared(@NonNull Context context, @NonNull BookmarkSharingResult result, @Nullable String trackName)
  {
    switch (result.code())
    {
    case BookmarkSharingResult.SUCCESS ->
    {
      final var info = new SharingUtils.ShareInfo();
      info.mFileName = result.sharingPath();
      info.mMimeType = result.mimeType();
      if (trackName != null)
        info.mSubject =
            trackName.trim().isEmpty() ? context.getString(app.organicmaps.sdk.R.string.track_title) : trackName;
      else
      {
        info.mSubject = context.getString(R.string.share_bookmarks_email_subject);
        info.mText = context.getString(R.string.share_bookmarks_email_body);
      }
      SharingUtils.shareFile(context, mLauncher, info);
    }
    case BookmarkSharingResult.EMPTY_CATEGORY ->
      showDialog(new MaterialAlertDialogBuilder(context, R.style.MwmTheme_AlertDialog)
                     .setTitle(R.string.bookmarks_error_title_share_empty)
                     .setMessage(R.string.bookmarks_error_message_share_empty)
                     .setPositiveButton(R.string.ok, null)
                     .create());
    case BookmarkSharingResult.ARCHIVE_ERROR, BookmarkSharingResult.FILE_ERROR ->
    {
      showDialog(new MaterialAlertDialogBuilder(context, R.style.MwmTheme_AlertDialog)
                     .setTitle(R.string.dialog_routing_system_error)
                     .setMessage(R.string.bookmarks_error_message_share_general)
                     .setPositiveButton(R.string.ok, null)
                     .create());
      Logger.e(TAG, "Failed to share file (" + result.code() + "): " + result.errorString());
    }
    default -> throw new AssertionError("Unsupported bookmark sharing code: " + result.code());
    }
  }
}
