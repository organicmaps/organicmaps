package app.organicmaps.sdk.bookmarks.data;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.content.ContentResolver;
import android.net.Uri;
import app.organicmaps.sdk.Framework;
import java.io.ByteArrayInputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, shadows = BookmarkManagerTest.FrameworkShadow.class)
public class BookmarkManagerTest
{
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
