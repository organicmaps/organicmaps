package app.organicmaps.sdk.util;

import android.content.ContentResolver;
import android.content.Context;
import android.content.pm.PackageManager;
import android.database.Cursor;
import android.net.Uri;
import android.provider.DocumentsContract;
import android.provider.OpenableColumns;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.WorkerThread;
import app.organicmaps.sdk.util.log.Logger;
import java.io.File;
import java.io.FileOutputStream;
import java.io.FilenameFilter;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.Queue;
import java.util.concurrent.LinkedBlockingQueue;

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

  /** Returns the provider's display name or the last path component. Never use it as a trusted path. */
  @WorkerThread
  public static @Nullable String getDisplayName(@NonNull ContentResolver resolver, @NonNull Uri uri)
  {
    if (ContentResolver.SCHEME_CONTENT.equals(uri.getScheme()))
    {
      try (Cursor cursor = resolver.query(uri, null, null, null, null))
      {
        if (cursor != null && cursor.moveToFirst())
        {
          final int columnIndex = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME);
          if (columnIndex >= 0)
          {
            final String name = cursor.getString(columnIndex);
            if (name != null && !name.isEmpty())
              return name;
          }
        }
      }
      catch (IllegalArgumentException | UnsupportedOperationException | SecurityException e)
      {
        Logger.w(TAG, "File provider does not expose a display name", e);
      }
    }
    final String path = uri.getPath();
    return path == null ? null : path.substring(path.lastIndexOf('/') + 1);
  }

  /** A provider can grant access to the stream without supporting MIME queries. */
  @WorkerThread
  public static @Nullable String getMimeType(@NonNull ContentResolver resolver, @NonNull Uri uri)
  {
    try
    {
      return resolver.getType(uri);
    }
    catch (IllegalArgumentException | UnsupportedOperationException | SecurityException e)
    {
      Logger.w(TAG, "File provider does not expose a MIME type", e);
      return null;
    }
  }

  public static boolean copyFile(InputStream from, OutputStream to) throws IOException
  {
    if (from == null || to == null)
      return false;

    byte[] buf = new byte[4 * 1024];
    int len;
    while ((len = from.read(buf)) > 0)
      to.write(buf, 0, len);

    return true;
  }

  /**
   * Copy data from a URI into a local file.
   * @param resolver content resolver
   * @param from a source URI.
   * @param to a destination file
   * @return true on success and false if the provider recently crashed.
   * @throws IOException - if I/O error occurs.
   */
  public static boolean copyFile(@NonNull ContentResolver resolver, @NonNull Uri from, @NonNull File to)
      throws IOException
  {
    try (InputStream in = resolver.openInputStream(from))
    {
      try (OutputStream out = new FileOutputStream(to))
      {
        return copyFile(in, out);
      }
    }
  }

  public static boolean copyFile(@NonNull ContentResolver resolver, @NonNull Uri from, @NonNull Uri to)
      throws IOException
  {
    try (InputStream in = resolver.openInputStream(from))
    {
      try (OutputStream out = resolver.openOutputStream(to))
      {
        return copyFile(in, out);
      }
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

  @FunctionalInterface
  public interface UriVisitor {
    void visit(Uri uri);
  }

  /**
   * Recursive lists all files in the given URI.
   * @param contentResolver contentResolver instance
   * @param rootUri root URI to scan
   */
  public static void listContentProviderFilesRecursively(ContentResolver contentResolver, Uri rootUri,
                                                         UriVisitor filter)
  {
    Uri rootDir =
        DocumentsContract.buildChildDocumentsUriUsingTree(rootUri, DocumentsContract.getTreeDocumentId(rootUri));
    Queue<Uri> directories = new LinkedBlockingQueue<>();
    directories.add(rootDir);
    while (!directories.isEmpty())
    {
      Uri dir = directories.remove();

      try (Cursor cur = contentResolver.query(dir,
                                              new String[] {DocumentsContract.Document.COLUMN_DOCUMENT_ID,
                                                            DocumentsContract.Document.COLUMN_DISPLAY_NAME,
                                                            DocumentsContract.Document.COLUMN_MIME_TYPE},
                                              null, null, null))
      {
        while (cur.moveToNext())
        {
          final String docId = cur.getString(0);
          final String name = cur.getString(1);
          final String mime = cur.getString(2);
          Logger.d(TAG, "docId: " + docId + ", name: " + name + ", mime: " + mime);

          if (mime.equals(DocumentsContract.Document.MIME_TYPE_DIR))
          {
            final Uri uri = DocumentsContract.buildChildDocumentsUriUsingTree(rootUri, docId);
            directories.add(uri);
          }
          else
          {
            final Uri uri = DocumentsContract.buildDocumentUriUsingTree(rootUri, docId);
            filter.visit(uri);
          }
        }
      }
    }
  }
}
