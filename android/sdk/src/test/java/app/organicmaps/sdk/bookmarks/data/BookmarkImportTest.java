package app.organicmaps.sdk.bookmarks.data;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertThrows;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.contains;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.ArgumentMatchers.isNull;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.content.ContentResolver;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.Looper;
import android.provider.DocumentsContract;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.util.StorageUtils;
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.TimeUnit;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(manifest = Config.NONE, sdk = 34, shadows = BookmarkImportTest.NativeFramework.class)
public class BookmarkImportTest
{
  @Implements(value = Framework.class, isInAndroidSdk = false)
  public static class NativeFramework
  {
    @Implementation
    protected static String[] nativeGetBookmarksFilesExts()
    {
      return new String[] {".gpx"};
    }
  }

  @Test
  public void reportsProviderErrorsDuringFormatDetectionAndCopy() throws Exception
  {
    final var resolver = mock(ContentResolver.class);
    final Uri unnamed = Uri.parse("content://provider/track");
    final Uri named = Uri.parse("content://provider/track.gpx");
    final var denied = new SecurityException("Read access revoked");
    when(resolver.openInputStream(unnamed)).thenReturn(null);
    when(resolver.openInputStream(named)).thenThrow(denied);
    final var cache = RuntimeEnvironment.getApplication().getCacheDir();
    final var manager = BookmarkManager.INSTANCE;
    final var listener = mock(BookmarkManager.BookmarksLoadingListener.class);
    manager.addLoadingListener(listener);
    try
    {
      for (Uri uri : List.of(unnamed, named))
        assertFalse(ThreadPool.getStorage()
                        .submit(() -> manager.importBookmarksFile(resolver, uri, cache))
                        .get(5, TimeUnit.SECONDS));
      shadowOf(Looper.getMainLooper()).idle();
      verify(listener).onBookmarksFileDownloadFailed(eq(unnamed), contains("IOException"));
      verify(listener).onBookmarksFileDownloadFailed(named, denied.toString());
    }
    finally
    {
      manager.removeLoadingListener(listener);
    }
  }

  @Test
  public void folderEnumerationKeepsEarlierFilesOnProviderFailure()
  {
    final var resolver = mock(ContentResolver.class);
    final Uri root = DocumentsContract.buildTreeDocumentUri("provider", "root");
    final var denied = new SecurityException("Folder access revoked");
    when(resolver.query(any(), any(), isNull(), isNull(), isNull()))
        .thenAnswer(invocation -> {
          final var cursor = new MatrixCursor(invocation.getArgument(1, String[].class));
          cursor.newRow()
              .add(DocumentsContract.Document.COLUMN_DOCUMENT_ID, "track.gpx")
              .add(DocumentsContract.Document.COLUMN_MIME_TYPE, "application/gpx+xml");
          cursor.newRow()
              .add(DocumentsContract.Document.COLUMN_DOCUMENT_ID, "folder")
              .add(DocumentsContract.Document.COLUMN_MIME_TYPE, DocumentsContract.Document.MIME_TYPE_DIR);
          return cursor;
        })
        .thenReturn(null)
        .thenThrow(denied);

    final var files = new ArrayList<Uri>();
    assertThrows(IOException.class, () -> StorageUtils.listContentProviderFilesRecursively(resolver, root, files::add));
    assertEquals(List.of(DocumentsContract.buildDocumentUriUsingTree(root, "track.gpx")), files);
    final var error = assertThrows(IOException.class,
                                   () -> StorageUtils.listContentProviderFilesRecursively(resolver, root, files::add));
    assertSame(denied, error.getCause());
  }
}
