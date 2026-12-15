package app.organicmaps.downloader;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.content.ContentResolver;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.AssetFileDescriptor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.CancellationSignal;
import android.provider.OpenableColumns;
import app.organicmaps.MwmApplication;
import app.organicmaps.SplashActivity;
import app.organicmaps.sdk.bookmarks.data.BookmarkFileType;
import java.io.ByteArrayInputStream;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class MapFileImportTest
{
  private static final String BINARY = "application/octet-stream";
  private final MwmApplication mApp = mock(MwmApplication.class);
  private final ContentResolver mResolver = mock(ContentResolver.class);
  private final Uri mUri = Uri.parse("content://provider/opaque/123");

  @Before
  public void setup()
  {
    when(mApp.getContentResolver()).thenReturn(mResolver);
  }

  private static boolean resolves(Intent intent)
  {
    final Application app = RuntimeEnvironment.getApplication();
    return app.getPackageManager()
        .queryIntentActivities(intent.setPackage(app.getPackageName()), PackageManager.MATCH_DEFAULT_ONLY)
        .stream()
        .anyMatch(info -> SplashActivity.class.getName().equals(info.activityInfo.name));
  }

  @Test
  public void openFilesButKeepGenericBinarySharesOutOfTheChooser()
  {
    assertTrue(resolves(new Intent(Intent.ACTION_VIEW).setDataAndType(mUri, BINARY)));
    for (String extension : new String[] {"mwm", "twm"})
    {
      final String mime = "application/x-organicmaps-" + extension;
      assertTrue(resolves(new Intent(Intent.ACTION_VIEW).setDataAndType(mUri, mime)));
      assertTrue(resolves(new Intent(Intent.ACTION_VIEW, Uri.parse("content://p/dir.v1/name.copy." + extension))));
      assertTrue(resolves(new Intent(Intent.ACTION_SEND).setType(mime)));
      assertTrue(resolves(new Intent(Intent.ACTION_SEND_MULTIPLE).setType(mime)));
    }
    assertTrue(resolves(new Intent(Intent.ACTION_VIEW).setDataAndType(Uri.parse("content://p/a.b.TWM"), "text/plain")));
    assertTrue(resolves(new Intent(Intent.ACTION_SEND).setType("application/gpx+xml")));
    assertFalse(resolves(new Intent(Intent.ACTION_SEND).setType(BINARY)));
    assertFalse(resolves(new Intent(Intent.ACTION_SEND_MULTIPLE).setType(BINARY)));
  }

  private void provide(ContentResolver resolver, FileInputStream input) throws IOException
  {
    AssetFileDescriptor descriptor = mock(AssetFileDescriptor.class);
    when(descriptor.createInputStream()).thenReturn(input);
    when(resolver.openAssetFileDescriptor(eq(mUri), eq("r"), any(CancellationSignal.class))).thenReturn(descriptor);
  }

  @Test
  public void displayNameWinsOverGenericTypeAndOpaqueUri() throws IOException
  {
    final MatrixCursor cursor = new MatrixCursor(new String[] {OpenableColumns.DISPLAY_NAME});
    cursor.addRow(new Object[] {"Alps.copy (1).TwM"});
    when(mResolver.query(mUri, null, null, null, null)).thenReturn(cursor);
    final byte[] bytes = new byte[] {0, 1, 2};
    FileInputStream input = mock(FileInputStream.class);
    when(input.readAllBytes()).thenReturn(bytes);
    provide(mResolver, input);

    final MapFileImport.Source source = MapFileImport.Source.create(mApp, mUri, BINARY);
    assertNotNull(source);
    assertEquals("Alps.copy (1).TwM", source.getName());
    try (InputStream stream = source.open())
    {
      assertArrayEquals(bytes, stream.readAllBytes());
    }
    verify(mResolver).openAssetFileDescriptor(eq(mUri), eq("r"), any(CancellationSignal.class));
  }

  @Test
  public void bookmarkExtensionsStillUseBookmarkImporter()
  {
    for (String ext : new String[] {"kml", "KMB", "kmz", "gpx", "gpx.xml", "json", "geojson"})
      assertNull(MapFileImport.Source.create(mApp, Uri.parse("content://p/track." + ext), BINARY));
  }

  @Test
  public void missingGrantIsAReadFailure() throws IOException
  {
    when(mResolver.openAssetFileDescriptor(eq(mUri), eq("r"), any(CancellationSignal.class)))
        .thenThrow(SecurityException.class);
    final MapFileImport.Source source = MapFileImport.Source.create(mApp, mUri, "application/x-organicmaps-mwm");
    assertNotNull(source);
    assertThrows(IOException.class, source::open);
  }

  @Test
  public void opaqueBinaryStreamKeepsItsPrefixEvenWhenItLooksLikeABookmark() throws IOException
  {
    for (byte low : new byte[] {'P', '{', '['})
    {
      final byte[] bytes = {low, 'K', 0, 0, 0, 0, 0, 0, 'M', 'W', 'M', 0, 10};
      final ContentResolver resolver = mock(ContentResolver.class);
      when(mApp.getContentResolver()).thenReturn(resolver);
      final ByteArrayInputStream bytesIn = new ByteArrayInputStream(bytes);
      FileInputStream pipe = mock(FileInputStream.class);
      when(pipe.read(any(byte[].class), anyInt(), anyInt()))
          .thenAnswer(call -> bytesIn.read(call.getArgument(0), call.getArgument(1), 1));
      provide(resolver, pipe);
      final MapFileImport.Source source = MapFileImport.Source.create(mApp, mUri, BINARY);
      assertNotNull(source);
      try (InputStream input = source.open())
      {
        assertArrayEquals(bytes, input.readAllBytes());
      }
      verify(resolver).openAssetFileDescriptor(eq(mUri), eq("r"), any(CancellationSignal.class));
    }
  }

  @Test
  public void cancellationInterruptsActiveProviderRead() throws IOException
  {
    FileInputStream input = mock(FileInputStream.class);
    provide(mResolver, input);
    var source = MapFileImport.Source.create(mApp, mUri, "application/x-organicmaps-mwm");
    assertEquals(input, source.open());
    source.cancel();
    verify(input, org.mockito.Mockito.timeout(3000)).close();
  }

  @Test
  public void unnamedBookmarkSignaturesAreStillRecognized() throws IOException
  {
    assertEquals(".gpx", BookmarkFileType.guessExtension(new ByteArrayInputStream(
                             "<?xml version='1.0'?><gpx>".getBytes(StandardCharsets.UTF_8))));
    assertEquals(".geojson", BookmarkFileType.guessExtension(new ByteArrayInputStream(
                                 " { \"type\": \"Feature\" }".getBytes(StandardCharsets.UTF_8))));
    assertEquals(".kmz",
                 BookmarkFileType.guessExtension(new ByteArrayInputStream(new byte[] {'P', 'K', 3, 4, 20, 0, 0, 0})));
  }

  @Test
  public void linksStayOnTheirOwnDistribution()
  {
    assertEquals("https://f-droid.org/packages/app.organicmaps/", MapFileImport.updateUrl("fdroid"));
    assertEquals("https://play.google.com/store/apps/details?id=app.organicmaps", MapFileImport.updateUrl("google"));
    assertEquals("https://appgallery.huawei.com/#/app/C104325611", MapFileImport.updateUrl("huawei"));
    assertEquals("https://github.com/organicmaps/organicmaps/releases/latest", MapFileImport.updateUrl("web"));
  }
}
