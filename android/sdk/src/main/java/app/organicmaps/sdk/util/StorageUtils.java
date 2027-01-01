package app.organicmaps.sdk.util;

import android.content.ContentResolver;
import android.content.Context;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.WorkerThread;
import app.organicmaps.sdk.util.log.Logger;
import java.io.File;
import java.io.FilenameFilter;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayDeque;
import java.util.ArrayList;

public class StorageUtils
{
  private static final String TAG = StorageUtils.class.getSimpleName();

  public static boolean isDirWritable(File dir)
  {
    final String path = dir.getPath();
    Logger.d(TAG, "Checking for writability " + path);

    // Its better to be conservative here and don't allow to use the storage
    // if any of the system calls behave unexpectedly,
    // still we want extra logging to facilitate debugging possible fringe cases,
    // e.g. https://github.com/organicmaps/organicmaps/issues/2684
    boolean success = true;
    if (!dir.isDirectory())
    {
      Logger.w(TAG, "Not a directory: " + path);
      success = false;
    }
    if (!dir.exists())
    {
      Logger.w(TAG, "Not exists: " + path);
      success = false;
    }
    if (!dir.canWrite())
    {
      Logger.w(TAG, "Not writable: " + path);
      success = false;
    }
    if (!dir.canRead())
    {
      Logger.w(TAG, "Not readable: " + path);
      success = false;
    }
    if (dir.list() == null)
    {
      Logger.w(TAG, "Not listable: " + path);
      success = false;
    }

    final File newDir = new File(dir, "om_test_dir");
    final String newPath = newDir.getPath();
    if (newDir.delete())
      Logger.i(TAG, "Deleting existing test file/dir: " + newPath);
    if (newDir.exists())
      Logger.w(TAG, "Existing test file/dir is not deleted (not empty?): " + newPath);
    if (!newDir.mkdir())
    {
      Logger.w(TAG, "Failed to create the test dir: " + newPath);
      success = false;
    }
    if (!newDir.exists())
    {
      Logger.w(TAG, "The test dir doesn't exist: " + newPath);
      success = false;
    }
    if (!newDir.delete())
    {
      Logger.w(TAG, "Failed to delete the test dir: " + newPath);
      success = false;
    }

    return success;
  }

  @NonNull
  public static String getApkPath(@NonNull Context context)
  {
    try
    {
      return Utils.getApplicationInfo(context.getPackageManager(), Config.getApplicationId(), 0).sourceDir;
    }
    catch (final PackageManager.NameNotFoundException e)
    {
      Logger.e(TAG, "Can't get apk path from PackageManager", e);
      return "";
    }
  }

  @NonNull
  public static String addTrailingSeparator(@NonNull String dir)
  {
    if (!dir.endsWith(File.separator))
      return dir + File.separator;
    return dir;
  }

  @NonNull
  public static String getSettingsPath(@NonNull Context context)
  {
    return addTrailingSeparator(context.getFilesDir().getAbsolutePath());
  }

  @NonNull
  public static String getPrivatePath(@NonNull Context context)
  {
    return addTrailingSeparator(context.getFilesDir().getAbsolutePath());
  }

  @NonNull
  public static String getTempPath(@NonNull Context context)
  {
    return addTrailingSeparator(context.getCacheDir().getAbsolutePath());
  }

  public static boolean createDirectory(@NonNull final String path)
  {
    final File directory = new File(path);
    if (!directory.exists() && !directory.mkdirs())
    {
      final String errMsg = "Can't create directory " + path;
      Logger.e(TAG, errMsg);
      return false;
    }
    return true;
  }

  public static void requireDirectory(@Nullable final String path) throws IOException
  {
    if (!createDirectory(path))
      throw new IOException("Can't create directory " + path);
  }

  @WorkerThread
  @NonNull
  public static InputStream openInputStream(@NonNull ContentResolver resolver, @NonNull Uri uri) throws IOException
  {
    final InputStream in = resolver.openInputStream(uri);
    if (in == null)
      throw new IOException("Provider returned no input stream");
    return in;
  }

  @WorkerThread
  public static void copyFile(@NonNull ContentResolver resolver, @NonNull Uri from, @NonNull Uri to) throws IOException
  {
    // A provider can leave the old file's tail intact in "w" mode.
    try (InputStream in = openInputStream(resolver, from); OutputStream out = resolver.openOutputStream(to, "wt"))
    {
      if (out == null)
        throw new IOException("Provider returned no output stream");

      final byte[] buffer = new byte[4 * 1024];
      int count;
      while ((count = in.read(buffer)) != -1)
        out.write(buffer, 0, count);
    }
  }

  /**
   * Recursively lists all movable files in the directory.
   */
  public static void listFilesRecursively(File dir, String prefix, FilenameFilter filter, ArrayList<String> relPaths)
  {
    File[] list = dir.listFiles();
    if (list == null)
    {
      Logger.w(TAG, "listFilesRecursively listFiles() returned null for " + dir.getPath());
      return;
    }

    for (File file : list)
    {
      if (file.isDirectory())
      {
        listFilesRecursively(file, prefix + file.getName() + File.separator, filter, relPaths);
        continue;
      }
      String name = file.getName();
      if (filter.accept(dir, name))
        relPaths.add(prefix + name);
    }
  }

  /**
   * Returns 0 in case of the error or if no files have passed the filter.
   */
  public static long getDirSizeRecursively(File dir, FilenameFilter fileFilter)
  {
    final File[] list = dir.listFiles();
    if (list == null)
    {
      Logger.w(TAG, "getDirSizeRecursively listFiles() returned null for " + dir.getPath());
      return 0;
    }

    long dirSize = 0;
    for (File child : list)
    {
      if (child.isDirectory())
        dirSize += getDirSizeRecursively(child, fileFilter);
      else if (fileFilter.accept(dir, child.getName()))
        dirSize += child.length();
    }
    return dirSize;
  }

  @SuppressWarnings("ResultOfMethodCallIgnored")
  public static void removeEmptyDirectories(File dir)
  {
    final File[] list = dir.listFiles();
    if (list == null)
      return;
    for (File file : list)
    {
      if (!file.isDirectory())
        continue;
      removeEmptyDirectories(file);
      file.delete();
    }
  }

  @SuppressWarnings("ResultOfMethodCallIgnored")
  public static boolean removeFilesInDirectory(File dir, File[] files)
  {
    try
    {
      for (File file : files)
      {
        if (file != null)
          file.delete();
      }
      removeEmptyDirectories(dir);
      return true;
    }
    catch (Exception e)
    {
      e.printStackTrace();
      return false;
    }
  }

  @FunctionalInterface
  public interface UriVisitor {
    void visit(Uri uri);
  }

  @WorkerThread
  public static void listContentProviderFilesRecursively(ContentResolver resolver, Uri rootUri, UriVisitor visitor)
      throws IOException
  {
    final String[] columns = {DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                              DocumentsContract.Document.COLUMN_MIME_TYPE};
    final var directories = new ArrayDeque<Uri>();
    directories.add(
        DocumentsContract.buildChildDocumentsUriUsingTree(rootUri, DocumentsContract.getTreeDocumentId(rootUri)));
    final var files = new ArrayList<Uri>();
    while (!directories.isEmpty())
    {
      final Uri dir = directories.remove();
      try (Cursor cursor = resolver.query(dir, columns, null, null, null))
      {
        if (cursor == null)
          throw new IOException("Provider returned no directory cursor");

        while (cursor.moveToNext())
        {
          final String id = cursor.getString(0);
          if (DocumentsContract.Document.MIME_TYPE_DIR.equals(cursor.getString(1)))
            directories.add(DocumentsContract.buildChildDocumentsUriUsingTree(rootUri, id));
          else
            files.add(DocumentsContract.buildDocumentUriUsingTree(rootUri, id));
        }
      }
      catch (RuntimeException e)
      {
        throw new IOException(e);
      }

      // Release the provider cursor before copying files and keep visitor errors separate.
      files.forEach(visitor::visit);
      files.clear();
    }
  }
}
