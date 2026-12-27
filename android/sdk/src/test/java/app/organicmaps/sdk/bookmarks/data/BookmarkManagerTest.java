package app.organicmaps.sdk.bookmarks.data;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.content.ContentResolver;
import android.net.Uri;
import app.organicmaps.sdk.Framework;
import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.FileNotFoundException;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.List;
import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class,
        shadows = {BookmarkManagerTest.FrameworkShadow.class, BookmarkManagerTest.BookmarksShadow.class})
public class BookmarkManagerTest
{
  @Rule
  public final TemporaryFolder cache = new TemporaryFolder();

  @Implements(value = BookmarkManager.class, isInAndroidSdk = false)
  public static class BookmarksShadow
  {
    static final List<File> pending = new ArrayList<>();

    @Implementation
    public static void nativeLoadBookmarksFile(String path, boolean temporary)
    {
      assertTrue(temporary);
      pending.add(new File(path));
    }
  }

  @Implements(value = Framework.class, isInAndroidSdk = false)
  public static class FrameworkShadow
  {
    @Implementation
    public static String[] nativeGetBookmarksFilesExts()
    {
      return new String[] {".gpx", ".kml", ".kmz", ".geojson"};
    }
  }

  @Test
  public void sameNameAttachmentsStayIndependentUntilLoadingFinishes() throws IOException
  {
    BookmarksShadow.pending.clear();
    final var resolver = mock(ContentResolver.class);
    final File root = cache.getRoot();
    for (String folder : List.of("one", "two"))
    {
      final Uri uri = Uri.parse("content://provider/" + folder + "/track.gpx");
      when(resolver.openInputStream(uri)).thenReturn(new ByteArrayInputStream(folder.getBytes(StandardCharsets.UTF_8)));
      assertTrue(BookmarkManager.INSTANCE.importBookmarksFile(resolver, uri, root));
    }
    assertEquals(2, BookmarksShadow.pending.size());
    final File first = BookmarksShadow.pending.get(0);
    final File second = BookmarksShadow.pending.get(1);
    assertNotEquals(first, second);
    assertEquals("track.gpx", first.getName());
    assertEquals("one", Files.readString(first.toPath()));
    assertEquals("two", Files.readString(second.toPath()));
    BookmarkManager.deleteTemporaryFile(first);
    assertFalse(first.getParentFile().exists());
    assertTrue(second.exists());
  }

  @Test
  public void failedProviderCopyLeavesNoTemporaryFiles() throws IOException
  {
    final var resolver = mock(ContentResolver.class);
    final Uri uri = Uri.parse("content://provider/track.gpx");
    when(resolver.openInputStream(uri)).thenReturn(null).thenThrow(new FileNotFoundException("read failed"));
    for (int attempt = 0; attempt < 2; ++attempt)
    {
      assertFalse(BookmarkManager.INSTANCE.importBookmarksFile(resolver, uri, cache.getRoot()));
      assertEquals(0, cache.getRoot().list().length);
    }
  }

  @Test
  public void missingProviderMetadataFallsBackToPathAndSignature() throws IOException
  {
    final var resolver = mock(ContentResolver.class);
    final Uri named = Uri.parse("content://provider/track.gpx");
    when(resolver.query(named, null, null, null, null)).thenThrow(UnsupportedOperationException.class);
    assertEquals("track.gpx", BookmarkManager.getBookmarksFilenameFromUri(resolver, named));

    final Uri unnamed = Uri.parse("content://provider/route");
    when(resolver.query(unnamed, null, null, null, null)).thenThrow(IllegalArgumentException.class);
    when(resolver.getType(unnamed)).thenThrow(UnsupportedOperationException.class);
    when(resolver.openInputStream(unnamed))
        .thenReturn(new ByteArrayInputStream("<gpx/>".getBytes(StandardCharsets.UTF_8)));
    assertEquals("route.gpx", BookmarkManager.getBookmarksFilenameFromUri(resolver, unnamed));
  }

  @Test
  public void returnsNullWhenProviderHasNoStream()
  {
    final var resolver = mock(ContentResolver.class);
    final Uri uri = Uri.parse("content://provider/route");
    when(resolver.getType(uri)).thenReturn("application/octet-stream");
    assertNull(BookmarkManager.getBookmarksFilenameFromUri(resolver, uri));
  }

  @Test
  public void recognizesGpxWhenProviderSplitsTheSignature() throws IOException
  {
    final var resolver = mock(ContentResolver.class);
    final Uri uri = Uri.parse("content://provider/route");
    when(resolver.getType(uri)).thenReturn("application/octet-stream");
    final String gpx = "<gpx version=\"1.1\" creator=\"test\" xmlns=\"http://www.topografix.com/GPX/1/1\">"
                     + "<wpt lat=\"47\" lon=\"8\"/></gpx>";
    when(resolver.openInputStream(uri)).thenReturn(new ByteArrayInputStream(gpx.getBytes(StandardCharsets.UTF_8)) {
      @Override
      public synchronized int read(byte[] bytes, int offset, int length)
      {
        return super.read(bytes, offset, Math.min(length, 1));
      }
    });
    assertEquals("route.gpx", BookmarkManager.getBookmarksFilenameFromUri(resolver, uri));
  }
}
