package app.organicmaps.bookmarks;

import android.app.ProgressDialog;
import android.content.Context;
import androidx.activity.result.ActivityResultLauncher;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.fragment.app.Fragment;
import androidx.lifecycle.Lifecycle;
import androidx.lifecycle.LifecycleEventObserver;
import app.organicmaps.R;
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

  public void shareCategory(long categoryId, @NonNull FileType fileType)
  {
    BookmarkManager.INSTANCE.prepareCategoriesForSharing(new long[] {categoryId}, fileType, beginSharing(null));
  }

  public void shareTrack(@NonNull Track track, @NonNull FileType fileType)
  {
    BookmarkManager.INSTANCE.prepareTrackForSharing(track.getTrackId(), fileType, beginSharing(track.getName()));
  }

  public void shareAll()
  {
    BookmarkManager.INSTANCE.prepareAllFilesForSharing(beginSharing(null));
  }

  @NonNull
  private BookmarksSharingListener beginSharing(@Nullable String trackName)
  {
    final var activity = mFragment.requireActivity();
    final var progress = new ProgressDialog(activity, R.style.MwmTheme_ProgressDialog);
    progress.setMessage(activity.getString(R.string.please_wait));
    progress.setCancelable(false);
    progress.show();

    // A replacement view can start its own export while this one is still being written.
    final var lifecycle = mFragment.getViewLifecycleOwner().getLifecycle();
    final LifecycleEventObserver dismiss = (owner, event) ->
    {
      if (event == Lifecycle.Event.ON_DESTROY)
        progress.dismiss();
    };
    lifecycle.addObserver(dismiss);
    return result ->
    {
      if (lifecycle.getCurrentState() == Lifecycle.State.DESTROYED)
        return;
      lifecycle.removeObserver(dismiss);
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
      new MaterialAlertDialogBuilder(context, R.style.MwmTheme_AlertDialog)
          .setTitle(R.string.bookmarks_error_title_share_empty)
          .setMessage(R.string.bookmarks_error_message_share_empty)
          .setPositiveButton(R.string.ok, null)
          .show();
    case BookmarkSharingResult.ARCHIVE_ERROR, BookmarkSharingResult.FILE_ERROR ->
    {
      new MaterialAlertDialogBuilder(context, R.style.MwmTheme_AlertDialog)
          .setTitle(R.string.dialog_routing_system_error)
          .setMessage(R.string.bookmarks_error_message_share_general)
          .setPositiveButton(R.string.ok, null)
          .show();
      Logger.e(TAG, "Failed to share file (" + result.code() + "): " + result.errorString());
    }
    default -> throw new AssertionError("Unsupported bookmark sharing code: " + result.code());
    }
  }
}
