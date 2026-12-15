package app.organicmaps.downloader;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.ContentResolver;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.AssetFileDescriptor;
import android.net.Uri;
import android.os.Build;
import android.os.CancellationSignal;
import android.os.OperationCanceledException;
import android.view.View;
import android.widget.Toast;
import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.WorkerThread;
import androidx.fragment.app.FragmentActivity;
import androidx.lifecycle.DefaultLifecycleObserver;
import androidx.lifecycle.LifecycleOwner;
import androidx.lifecycle.LiveData;
import androidx.lifecycle.MutableLiveData;
import androidx.lifecycle.Observer;
import app.organicmaps.BuildConfig;
import app.organicmaps.MwmApplication;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.bookmarks.data.BookmarkFileType;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.util.DateUtils;
import app.organicmaps.sdk.util.StorageUtils;
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.sdk.util.log.Logger;
import app.organicmaps.util.Utils;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.google.android.material.snackbar.Snackbar;
import java.io.BufferedInputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.function.Consumer;

/** Retains incoming file deliveries and their results when Android recreates the receiving activity. */
public final class MapFileImport
{
  private static final String TAG = MapFileImport.class.getSimpleName();

  private final MutableLiveData<Delivery> mResult = new MutableLiveData<>();
  private final ArrayDeque<Delivery> mPending = new ArrayDeque<>();
  private final ArrayDeque<Long> mRequests = new ArrayDeque<>();
  private final MutableLiveData<Long> mCurrent = new MutableLiveData<>();
  private int mOutstanding;
  private boolean mCleared;
  // A move outlives the settings screen that started it.
  private static final MutableLiveData<Boolean> sMovingStorage = new MutableLiveData<>();
  // Setup may finish in another task. Keep app-owned copies until the map can report bookmark results.
  private static final List<File> sPendingBookmarks = new ArrayList<>();

  public static void loadPendingBookmarks()
  {
    for (File copy : sPendingBookmarks)
      BookmarkManager.INSTANCE.loadBookmarksFile(copy.getPath(), true);
    sPendingBookmarks.clear();
  }

  public boolean hasDelivery()
  {
    return mOutstanding > 0;
  }

  public static LiveData<Boolean> storageMoveInProgress()
  {
    return sMovingStorage;
  }

  public static void beginStorageMove()
  {
    sMovingStorage.setValue(true);
    MapManager.nativeCancelMapImports();
  }

  public static void endStorageMove()
  {
    sMovingStorage.setValue(false);
  }

  private record Delivery(List<Source> maps, List<Uri> bookmarks, MapManager.ImportResult[] results)
  {
    void discardBookmarks()
    {
      for (Source source : maps)
        if (source.mBookmark != null)
          BookmarkManager.deleteTemporaryFile(source.mBookmark);
    }
  }

  public void schedule(@NonNull MwmApplication app, @NonNull List<Uri> uris, @Nullable String type, boolean duringSetup)
  {
    ++mOutstanding;
    ThreadPool.getStorage().execute(() -> {
      final List<Source> maps = new ArrayList<>();
      final List<Uri> bookmarks = new ArrayList<>();
      for (Uri uri : uris)
      {
        final Source source = Source.create(app, uri, type);
        if (source != null)
          maps.add(source);
        else
          bookmarks.add(uri);
      }
      // Use the grant while it is live. Only the setup screen must forward bookmarks to the map.
      if (!duringSetup && !bookmarks.isEmpty())
      {
        BookmarkManager.INSTANCE.importBookmarksFiles(app.getContentResolver(), bookmarks, app.getCacheDir());
        bookmarks.clear();
      }
      UiThread.run(() -> submit(maps, bookmarks));
    });
  }

  private void submit(List<Source> maps, List<Uri> bookmarks)
  {
    if (mCleared)
      return;
    // Metadata queued behind a move is safe. Native import selects the current volume at submission.
    if (maps.isEmpty() || Boolean.TRUE.equals(sMovingStorage.getValue()))
      finish(new Delivery(maps, bookmarks, new MapManager.ImportResult[0]));
    else
    {
      final long requestId = MapManager.nativeImportMaps(maps.toArray(new Source[0]), (id, results) -> {
        mRequests.remove(id);
        mCurrent.setValue(mRequests.peekFirst());
        finish(new Delivery(maps, bookmarks, results));
      });
      mRequests.addLast(requestId);
      if (mRequests.size() == 1)
        mCurrent.setValue(requestId);
    }
  }

  private void finish(Delivery delivery)
  {
    if (mCleared)
    {
      delivery.discardBookmarks();
      return;
    }
    if (mResult.getValue() != null)
      mPending.addLast(delivery);
    else
      mResult.setValue(delivery);
  }

  public void cancel()
  {
    mCleared = true;
    if (mResult.getValue() != null)
      mResult.getValue().discardBookmarks();
    for (Delivery delivery : mPending)
      delivery.discardBookmarks();
    for (long id : mRequests)
      MapManager.nativeCancelMapImport(id);
  }

  public void observe(@NonNull FragmentActivity activity, @NonNull Consumer<List<Uri>> remainingBookmarks)
  {
    mCurrent.observe(activity, new Observer<>() {
      private Snackbar mProgress;

      @Override
      public void onChanged(Long id)
      {
        if (mProgress != null)
          mProgress.dismiss();
        if (id != null)
        {
          final View coordinator = activity.findViewById(R.id.coordinator);
          final View parent = coordinator != null ? coordinator : activity.findViewById(android.R.id.content);
          mProgress = Snackbar.make(parent, R.string.map_import_progress, Snackbar.LENGTH_INDEFINITE);
          mProgress.addCallback(new Snackbar.Callback() {
            @Override
            public void onDismissed(Snackbar bar, int event)
            {
              if (event != DISMISS_EVENT_CONSECUTIVE)
                return;
              // Let the replacing LENGTH_LONG message finish before restoring Cancel.
              UiThread.runLater(() -> {
                if (id.equals(mCurrent.getValue()) && !activity.isFinishing() && !activity.isDestroyed())
                  bar.show();
              }, 3000);
            }
          });
          mProgress.setAction(R.string.cancel, view -> MapManager.nativeCancelMapImport(id)).show();
        }
      }
    });
    mResult.observe(activity, delivery -> {
      if (delivery == null)
        return;
      showResults(activity, delivery, () -> {
        if (activity.isDestroyed() || activity.isFinishing() || activity.isChangingConfigurations())
          return;
        --mOutstanding;
        for (Source source : delivery.maps())
          if (source.mBookmark != null)
            sPendingBookmarks.add(source.mBookmark);
        remainingBookmarks.accept(delivery.bookmarks());
        // LiveData can synchronously deliver the next batch to this same observer.
        mResult.setValue(mPending.pollFirst());
      });
    });
  }

  private static void showResults(FragmentActivity activity, Delivery delivery, Runnable done)
  {
    if (delivery.results().length != delivery.maps().size())
    {
      Toast.makeText(activity, R.string.map_import_busy, Toast.LENGTH_LONG).show();
      done.run();
      return;
    }
    final StringBuilder details = new StringBuilder();
    int imported = 0, skipped = 0, failed = 0;
    boolean needsApp = false, needsMaps = false;
    for (int i = 0; i < delivery.results().length; ++i)
    {
      final Source source = delivery.maps().get(i);
      if (source.mBookmark != null)
        continue;
      final MapManager.ImportResult result = delivery.results()[i];
      switch (result.messageKey)
      {
      case "map_import_imported" -> ++imported;
      case "map_import_already_installed", "map_import_newer_installed", "map_import_file_too_old",
          "map_import_cancelled" ->
        ++skipped;
      default -> ++failed;
      }
      if (details.length() != 0)
        details.append("\n\n");
      final String label = result.mapName.isEmpty() ? source.getName() : result.mapName;
      details.append(label.isEmpty() ? "#" + (i + 1) : label).append('\n');
      if (result.messageKey.equals("map_import_file_too_old"))
      {
        needsMaps = true;
        final String date = DateUtils.getShortDateFormatter().format(Framework.getDataVersion());
        details.append(activity.getString(R.string.map_import_file_too_old, date));
      }
      else
        details.append(app.organicmaps.sdk.util.Utils.getStringValueByKey(activity, result.messageKey));
      needsApp |= result.messageKey.equals("map_import_app_too_old");
    }
    if (details.length() == 0)
    {
      done.run();
      return;
    }
    final MaterialAlertDialogBuilder dialog = new MaterialAlertDialogBuilder(activity, R.style.MwmTheme_AlertDialog)
                                                  .setTitle(R.string.map_import_title)
                                                  .setMessage(details)
                                                  .setPositiveButton(R.string.ok, null);
    if (imported + skipped + failed > 1)
      dialog.setTitle(activity.getString(R.string.map_import_summary, Integer.toString(imported),
                                         Integer.toString(skipped), Integer.toString(failed)));
    if (needsApp)
      dialog.setNeutralButton(R.string.map_import_update_app, (d, w) -> openUpdate(activity));
    if (needsMaps)
      dialog.setNegativeButton(R.string.download_maps,
                               (d, w) -> activity.startActivity(new Intent(activity, DownloaderActivity.class)));
    final var shown = dialog.create();
    final var observer = new DefaultLifecycleObserver() {
      @Override
      public void onDestroy(@NonNull LifecycleOwner owner)
      {
        shown.setOnDismissListener(null);
        shown.dismiss();
      }
    };
    activity.getLifecycle().addObserver(observer);
    shown.setOnDismissListener(ignored -> {
      activity.getLifecycle().removeObserver(observer);
      done.run();
    });
    shown.show();
  }

  private static void openUpdate(Activity activity)
  {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R)
    {
      try
      {
        final String installer =
            activity.getPackageManager().getInstallSourceInfo(activity.getPackageName()).getInstallingPackageName();
        if ("app.accrescent.client".equals(installer))
        {
          activity.startActivity(new Intent(Intent.ACTION_VIEW, Uri.parse("https://accrescent.app/app/app.organicmaps"))
                                     .setPackage(installer));
          return;
        }
      }
      catch (PackageManager.NameNotFoundException | ActivityNotFoundException | SecurityException e)
      {
        Logger.w(TAG, "Could not open the original installer", e);
      }
    }
    Utils.openUrl(activity, BuildConfig.UPDATE_URL);
  }

  static final class Source implements MapManager.ImportSource
  {
    private final MwmApplication mApp;
    private final Uri mUri;
    private final String mName;
    private final boolean mCheckBookmarks;
    private final CancellationSignal mCancellation = new CancellationSignal();
    @Nullable
    private volatile InputStream mStream;
    @Nullable
    private volatile File mBookmark;

    Source(MwmApplication app, Uri uri, String name, boolean checkBookmarks)
    {
      mApp = app;
      mUri = uri;
      mName = name;
      mCheckBookmarks = checkBookmarks;
    }

    @WorkerThread
    static @Nullable Source create(MwmApplication app, Uri uri, @Nullable String type)
    {
      final ContentResolver resolver = app.getContentResolver();
      String name = StorageUtils.getDisplayName(resolver, uri);
      if (name == null || name.trim().isEmpty())
        name = "";
      final String lower = name.toLowerCase(Locale.ROOT);
      if (lower.endsWith(".mwm") || lower.endsWith(".twm"))
        return new Source(app, uri, name, false);
      if (BookmarkManager.getSupportedFileName(name) != null)
        return null;
      final String mime = StorageUtils.getMimeType(resolver, uri);
      if (mime != null)
        type = mime;
      if ("application/x-organicmaps-mwm".equals(type) || "application/x-organicmaps-twm".equals(type))
        return new Source(app, uri, name, false);
      if (type == null || "application/octet-stream".equals(type) || "*/*".equals(type))
        return new Source(app, uri, name, true);
      return null;
    }

    @NonNull
    String getName()
    {
      return mName;
    }

    @Keep
    @Override
    public void cancel()
    {
      // Provider cancellation may involve a Binder call and close can block on slow media.
      ThreadPool.getWorker().execute(() -> {
        mCancellation.cancel();
        final InputStream stream = mStream;
        if (stream != null)
          app.organicmaps.sdk.util.Utils.closeSafely(stream);
      });
    }

    @Keep
    @WorkerThread
    @Nullable
    @Override
    public InputStream open() throws IOException
    {
      try
      {
        final AssetFileDescriptor fd = mApp.getContentResolver().openAssetFileDescriptor(mUri, "r", mCancellation);
        if (fd == null)
          return null;
        final InputStream input;
        try
        {
          input = fd.createInputStream();
        }
        catch (IOException e)
        {
          fd.close();
          throw e;
        }
        mStream = input;
        if (mCancellation.isCanceled())
        {
          input.close();
          return null;
        }
        if (!mCheckBookmarks)
          return input;

        // Providers can return a pipe. Sniff and copy using the same stream.
        final BufferedInputStream stream = new BufferedInputStream(input);
        boolean transfer = false;
        try
        {
          stream.mark(BookmarkFileType.PREFIX_SIZE);
          final String ext = BookmarkFileType.guessExtension(stream, mUri);
          stream.reset();
          if (ext == null)
          {
            transfer = true;
            return stream;
          }
          final File copy = BookmarkManager.newTemporaryFile(mApp.getCacheDir(), mName, ext);
          try (FileOutputStream out = new FileOutputStream(copy))
          {
            StorageUtils.copyFile(stream, out);
          }
          catch (IOException e)
          {
            BookmarkManager.deleteTemporaryFile(copy);
            throw e;
          }
          if (mCancellation.isCanceled())
            BookmarkManager.deleteTemporaryFile(copy);
          else
            mBookmark = copy;
          return null;
        }
        finally
        {
          if (!transfer)
            stream.close();
        }
      }
      catch (SecurityException | IllegalArgumentException | UnsupportedOperationException
             | OperationCanceledException e)
      {
        throw new IOException(e);
      }
    }
  }
}
