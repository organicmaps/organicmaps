package app.organicmaps.sdk.settings;

import android.content.BroadcastReceiver;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.Environment;
import android.os.storage.StorageManager;
import android.os.storage.StorageVolume;
import android.text.TextUtils;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.WorkerThread;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.R;
import app.organicmaps.sdk.util.Config;
import app.organicmaps.sdk.util.StorageUtils;
import app.organicmaps.sdk.util.log.Logger;
import java.io.DataInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.FilenameFilter;
import java.io.IOException;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

public class StoragePathManager
{
  private static final String TAG = StoragePathManager.class.getSimpleName();
  private static final String DATA_FILE_EXT = Framework.nativeGetDataFileExt();
  private static final String TERRAIN_FILE_EXT = ".twm";
  private static final String[] MOVABLE_EXTS = Framework.nativeGetMovableFilesExts();
  public static final FilenameFilter MOVABLE_FILES_FILTER = (dir, filename) ->
  {
    for (String ext : MOVABLE_EXTS)
      if (filename.endsWith(ext))
        return true;

    return false;
  };

  public interface OnStorageListChangedListener
  {
    void onStorageListChanged(List<StorageItem> storageItems, int currentStorageIndex);
  }

  private OnStorageListChangedListener mStoragesChangedListener;
  private BroadcastReceiver mInternalReceiver;
  private final Context mContext;

  public final List<StorageItem> mStorages = new ArrayList<>();
  public int mCurrentStorageIndex = -1;
  private StorageItem mInternalStorage = null;

  public StoragePathManager(@NonNull Context context)
  {
    mContext = context;
  }

  protected void finalize() throws Throwable
  {
    // Make sure watchers are detached.
    stopExternalStorageWatching();
    super.finalize();
  }

  /**
   * Observes status of connected media and retrieves list of available external storages.
   *
   * TODO: ATM its used to update settings UI only - watch and handle storage changes constantly at the app level
   */
  public void startExternalStorageWatching(final @Nullable OnStorageListChangedListener storagesChangedListener)
  {
    mStoragesChangedListener = storagesChangedListener;
    mInternalReceiver = new BroadcastReceiver() {
      @Override
      public void onReceive(Context context, Intent intent)
      {
        scanAvailableStorages();

        if (mStoragesChangedListener != null)
          mStoragesChangedListener.onStorageListChanged(mStorages, mCurrentStorageIndex);
      }
    };

    mContext.registerReceiver(mInternalReceiver, getMediaChangesIntentFilter());
  }

  private static IntentFilter getMediaChangesIntentFilter()
  {
    final IntentFilter filter = new IntentFilter();
    filter.addAction(Intent.ACTION_MEDIA_MOUNTED);
    filter.addAction(Intent.ACTION_MEDIA_REMOVED);
    filter.addAction(Intent.ACTION_MEDIA_EJECT);
    filter.addAction(Intent.ACTION_MEDIA_SHARED);
    filter.addAction(Intent.ACTION_MEDIA_UNMOUNTED);
    filter.addAction(Intent.ACTION_MEDIA_BAD_REMOVAL);
    filter.addAction(Intent.ACTION_MEDIA_UNMOUNTABLE);
    filter.addAction(Intent.ACTION_MEDIA_CHECKING);
    filter.addAction(Intent.ACTION_MEDIA_NOFS);
    filter.addDataScheme(ContentResolver.SCHEME_FILE);

    return filter;
  }

  public void stopExternalStorageWatching()
  {
    if (mInternalReceiver != null)
    {
      mContext.unregisterReceiver(mInternalReceiver);
      mInternalReceiver = null;
      mStoragesChangedListener = null;
    }
  }

  /**
   * Adds a storage into the list if it passes sanity checks.
   */
  private void addStorageOption(File dir, boolean isInternal, String configPath)
  {
    // Internal storage must always exists, but Android is unpredictable.
    // External storages can be null in some cases.
    // https://github.com/organicmaps/organicmaps/issues/632
    if (dir == null)
    {
      Logger.w(TAG, "The system returned 'null' " + (isInternal ? "internal" : "external") + " storage");
      return;
    }

    String path;
    try
    {
      path = dir.getCanonicalPath();
    }
    catch (IOException e)
    {
      Logger.e(TAG, "IOException at getCanonicalPath for " + dir.getPath(), e);
      return;
    }
    // Add the trailing separator because the native code assumes that all paths have it.
    path = StorageUtils.addTrailingSeparator(path);
    // Ensure we check the same path we save into storages list later.
    dir = new File(path);

    final boolean isCurrent = path.equals(configPath);
    final long totalSize = dir.getTotalSpace();
    final long freeSize = dir.getUsableSpace();

    String commentedPath =
        path + (StorageUtils.addTrailingSeparator(dir.getPath()).equals(path) ? "" : " (" + dir.getPath() + ")") + " - "
        + (isCurrent ? "currently configured, " : "") + (isInternal ? "internal" : "external") + ", " + freeSize
        + " available of " + totalSize + " bytes";

    boolean isEmulated = false;
    boolean isRemovable = false;
    boolean isReadonly = false;
    String state = null;
    String label = null;
    if (!isInternal)
    {
      try
      {
        isEmulated = Environment.isExternalStorageEmulated(dir);
        isRemovable = Environment.isExternalStorageRemovable(dir);
        state = Environment.getExternalStorageState(dir);
        commentedPath += (isEmulated ? ", emulated" : "") + (isRemovable ? ", removable" : "")
                       + (state != null ? ", state=" + state : "");
      }
      catch (IllegalArgumentException e)
      {
        // Thrown if the dir is not a valid storage device.
        // https://github.com/organicmaps/organicmaps/issues/538
        Logger.w(TAG, "External storage checks failed for " + commentedPath);
      }

      // Get additional storage information for Android 7+.
      if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.N)
      {
        final StorageManager sm = (StorageManager) mContext.getSystemService(Context.STORAGE_SERVICE);
        if (sm != null)
        {
          final StorageVolume sv = sm.getStorageVolume(dir);
          if (sv != null)
          {
            label = sv.getDescription(mContext);
            commentedPath += (sv.isPrimary() ? ", primary" : "")
                           + (!TextUtils.isEmpty(sv.getUuid()) ? ", uuid=" + sv.getUuid() : "")
                           + (!TextUtils.isEmpty(label) ? ", label='" + label + "'" : "");
          }
          else
            Logger.w(TAG, "Can't get StorageVolume for " + commentedPath);
        }
        else
          Logger.w(TAG, "Can't get StorageManager for " + commentedPath);
      }
    }

    if (state != null && !Environment.MEDIA_MOUNTED.equals(state) && !Environment.MEDIA_MOUNTED_READ_ONLY.equals(state))
    {
      Logger.w(TAG, "Not mounted: " + commentedPath);
      return;
    }

    if (!dir.exists())
    {
      Logger.w(TAG, "Not exists: " + commentedPath);
      return;
    }
    if (!dir.isDirectory())
    {
      Logger.w(TAG, "Not a directory: " + commentedPath);
      return;
    }

    // For writability check use a test dir creation instead of canWrite() to get more information
    // and avoid possible false negatives.
    if (!StorageUtils.isDirWritable(dir))
    {
      if (Environment.MEDIA_MOUNTED_READ_ONLY.equals(state))
        Logger.w(TAG, "Mounted read-only: " + commentedPath);
      isReadonly = true;
      commentedPath = "read-only " + commentedPath;
    }

    if (TextUtils.isEmpty(label))
      label = isInternal ? mContext.getString(R.string.maps_storage_internal)
                         : (isRemovable ? mContext.getString(R.string.maps_storage_removable)
                                        : (isEmulated ? mContext.getString(R.string.maps_storage_shared)
                                                      : mContext.getString(R.string.maps_storage_external)));

    StorageItem storage = new StorageItem(path, freeSize, totalSize, label, isReadonly);
    mStorages.add(storage);
    if (isCurrent)
      mCurrentStorageIndex = mStorages.size() - 1;
    if (isInternal)
      mInternalStorage = storage;
    Logger.i(TAG, "Accepted " + commentedPath);
  }

  /**
   * Updates the list of available storages.
   */
  public void scanAvailableStorages() throws AssertionError
  {
    // Current configured storage directory, can be empty on the first run.
    final String configPath = Config.getStoragePath();
    Logger.i(TAG, "Currently configured storage: " + (TextUtils.isEmpty(configPath) ? "N/A" : configPath));

    Logger.i(TAG, "Begin scanning storages");
    mStorages.clear();
    mCurrentStorageIndex = -1;
    mInternalStorage = null;

    // External storages (SD cards and other).
    for (File externalDir : mContext.getExternalFilesDirs(null))
    {
      addStorageOption(externalDir, false, configPath);
    }

    File internalDir = mContext.getFilesDir();
    addStorageOption(internalDir, true, configPath);

    Logger.i(TAG, "End scanning storages");

    if (mStorages.isEmpty())
      // Shut down the app.
      throw new AssertionError("Can't find available storages");

    if (!TextUtils.isEmpty(configPath) && mCurrentStorageIndex == -1)
    {
      Logger.w(TAG, "Currently configured storage is not available!");
    }
  }

  private static boolean containsMapData(File directory, boolean includeTerrain)
  {
    final File[] files = directory.listFiles();
    if (files == null)
      return false;
    for (File file : files)
    {
      if (file.isDirectory())
      {
        if (containsMapData(file, includeTerrain))
          return true;
      }
      else if ((file.getName().endsWith(DATA_FILE_EXT) || (includeTerrain && file.getName().endsWith(TERRAIN_FILE_EXT)))
               && file.length() > 0)
        return true;
    }
    return false;
  }

  /**
   * Get a writable non-internal storage with the most free space.
   * Returns an internal storage if no other options are suitable.
   */
  public StorageItem getDefaultStorage()
  {
    StorageItem res = null;
    for (StorageItem storage : mStorages)
    {
      if ((res == null || res.mFreeSize < storage.mFreeSize) && !storage.mIsReadonly
          && !storage.equals(mInternalStorage))
        res = storage;
    }

    return res != null ? res : mInternalStorage;
  }

  /**
   * Honor the configured storage even if it contains only terrain and another volume has maps.
   * When recovering the selection, ignore terrain left on other volumes.
   */
  public static String findMapsStorage(@NonNull Context context)
  {
    StoragePathManager mgr = new StoragePathManager(context);
    mgr.scanAvailableStorages();
    String path;
    final List<StorageItem> storages = mgr.mStorages;
    final int currentIdx = mgr.mCurrentStorageIndex;

    if (currentIdx != -1)
    {
      path = storages.get(currentIdx).mPath;
      if (containsMapData(new File(path), true /* includeTerrain */))
      {
        Logger.i(TAG, "Found map or terrain files at the currently configured " + path);
        return path;
      }
      else
      {
        Logger.w(TAG, "No map or terrain files found at the currently configured " + path);
      }
    }

    Logger.i(TAG, "Looking for map files in available storages...");
    for (int idx = 0; idx < storages.size(); ++idx)
    {
      if (idx == currentIdx)
        continue;
      path = storages.get(idx).mPath;
      if (containsMapData(new File(path), false /* includeTerrain */))
      {
        Logger.i(TAG, "Found map files at " + path);
        return path;
      }
      else
      {
        Logger.i(TAG, "No map files found at " + path);
      }
    }

    path = mgr.getDefaultStorage().mPath;
    Logger.i(TAG, "Using default storage " + path);
    return path;
  }

  private static final String MOVE_DIR = ".map-move";

  /** A retry may only need room for the remaining files. Check that on the storage worker. */
  public static boolean canMoveTo(@NonNull StorageItem target, long bytes)
  {
    return target.mFreeSize >= bytes || new File(target.mPath, MOVE_DIR).isDirectory();
  }

  private record Copy(File source, File destination)
  {
  }

  /**
   * Returns null on failure. Queue the cleanup on the storage worker after switching the writable
   * directory so the core can still reopen maps registered at their original paths until then.
   */
  @WorkerThread
  public static @Nullable Runnable copyMapsForMove(@NonNull String newPath, @NonNull String oldPath)
  {
    final File source = new File(oldPath);
    final File target = new File(newPath);
    final File staging = new File(target, MOVE_DIR);
    final File temp = new File(staging, "current.tmp");
    final List<File> originals = new ArrayList<>();
    final List<Copy> copies = new ArrayList<>();
    int published = 0;
    boolean created = false;
    try
    {
      if (!target.isDirectory() || source.getCanonicalFile().equals(target.getCanonicalFile()))
        throw new IOException("Invalid destination " + target);
      // Reclaim an unfinished copy before checking the space needed to resume.
      if (temp.exists() && !temp.delete())
        throw new IOException("Cannot remove " + temp);
      final long needed = collectMaps(source, target, originals, copies);
      if (target.getUsableSpace() < needed)
        throw new IOException("Not enough space at " + target);

      created = staging.mkdir();
      if (!created && !staging.isDirectory())
        throw new IOException("Cannot create " + staging);
      for (Copy copy : copies)
      {
        copyMap(copy, temp);
        ++published;
      }
    }
    catch (IOException e)
    {
      Logger.e(TAG, "Cannot move maps from " + source + " to " + target, e);
      if (temp.exists())
        deleteFile(temp);
      for (int i = 0; i < published; ++i)
        deleteFile(copies.get(i).destination());
      if (created)
        deleteFile(staging);
      return null;
    }

    return () ->
    {
      for (File file : originals)
        deleteFile(file);
      deleteFile(staging);
    };
  }

  private static long collectMaps(File source, File target, List<File> originals, List<Copy> copies) throws IOException
  {
    final File[] files = source.listFiles();
    if (files == null)
      throw new IOException("Cannot list " + source);

    long needed = 0;
    Arrays.sort(files);
    for (File file : files)
    {
      final String name = file.getName();
      final File destination = new File(target, name);
      if (file.isDirectory())
      {
        needed += collectMaps(file, destination, originals, copies);
        continue;
      }
      if (!MOVABLE_FILES_FILTER.accept(source, name))
        continue;

      originals.add(file);
      if (destination.exists())
      {
        // A completed copy may survive process death. A different file belongs to the other volume.
        if (!sameContents(file, destination))
          throw new IOException("Conflicting map at " + destination);
        continue;
      }
      copies.add(new Copy(file, destination));
      needed += file.length();
    }
    return needed;
  }

  private static boolean sameContents(File source, File target) throws IOException
  {
    long remaining = source.length();
    if (!target.isFile() || remaining != target.length())
      return false;
    try (var in = new DataInputStream(new FileInputStream(source));
         var existing = new DataInputStream(new FileInputStream(target)))
    {
      final byte[] a = new byte[64 * 1024];
      final byte[] b = new byte[a.length];
      while (remaining > 0)
      {
        final int count = (int) Math.min(a.length, remaining);
        in.readFully(a, 0, count);
        existing.readFully(b, 0, count);
        if (!Arrays.equals(a, b))
          return false;
        remaining -= count;
      }
    }
    return true;
  }

  private static void copyMap(Copy copy, File temp) throws IOException
  {
    final File destination = copy.destination();
    StorageUtils.requireDirectory(destination.getParent());
    try (var in = new FileInputStream(copy.source()); var out = new FileOutputStream(temp))
    {
      final long size = in.getChannel().size();
      long copied = 0;
      while (copied < size)
      {
        final long n = in.getChannel().transferTo(copied, size - copied, out.getChannel());
        if (n == 0)
          throw new IOException("Incomplete copy of " + copy.source());
        copied += n;
      }
      out.getFD().sync();
    }
    if (destination.exists() || !temp.renameTo(destination))
      throw new IOException("Cannot publish " + destination);
  }

  private static void deleteFile(File file)
  {
    if (!file.delete())
      Logger.w(TAG, "Cannot remove " + file);
  }
}
