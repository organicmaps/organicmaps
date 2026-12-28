package app.organicmaps.downloader;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertThrows;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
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
import android.os.Looper;
import android.provider.OpenableColumns;
import android.widget.TextView;
import androidx.fragment.app.FragmentActivity;
import app.organicmaps.MwmApplication;
import app.organicmaps.R;
import app.organicmaps.SplashActivity;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.bookmarks.data.BookmarkFileType;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import com.google.android.material.snackbar.Snackbar;
import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.time.Duration;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.ExecutorService;
import org.junit.Before;
import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;
import org.robolectric.shadows.ShadowDialog;
import org.robolectric.util.ReflectionHelpers;
import org.robolectric.util.ReflectionHelpers.ClassParameter;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class,
        shadows = {MapFileImportTest.Imports.class, MapFileImportTest.FrameworkShadow.class,
                   MapFileImportTest.Bookmarks.class})
public class MapFileImportTest
{
  @Implements(value = BookmarkManager.class, isInAndroidSdk = false)
  public static class Bookmarks
  {
    static final List<Uri> imported = new ArrayList<>();

    @Implementation
    public void importBookmarksFiles(ContentResolver resolver, List<Uri> uris, File cache)
    {
      imported.addAll(uris);
    }
  }

  @Implements(value = Framework.class, isInAndroidSdk = false)
  public static class FrameworkShadow
  {
    @Implementation
    public static String[] nativeGetBookmarksFilesExts()
    {
      return new String[] {".gpx", ".kml", ".kmz", ".kmb", ".geojson", ".json"};
    }
  }

  @Implements(value = MapManager.class, isInAndroidSdk = false)
  public static class Imports
  {
    static int submitted;
    static MapManager.ImportCallback completion;

    @Implementation
    public static long nativeImportMaps(MapManager.ImportSource[] sources, MapManager.ImportCallback callback)
    {
      completion = callback;
      return ++submitted;
    }

    @Implementation
    public static void nativeCancelMapImports()
    {}
  }

  private static final String BINARY = "application/octet-stream";
  private final MwmApplication mApp = mock(MwmApplication.class);
  private final ContentResolver mResolver = mock(ContentResolver.class);
  private final Uri mUri = Uri.parse("content://provider/opaque/123");

  @Rule
  public final TemporaryFolder cache = new TemporaryFolder();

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

  private void openAttachment(Uri uri, String name, String contents) throws IOException
  {
    final MatrixCursor cursor = new MatrixCursor(new String[] {OpenableColumns.DISPLAY_NAME});
    cursor.addRow(new Object[] {name});
    when(mResolver.query(uri, null, null, null, null)).thenReturn(cursor);
    final File attachment = cache.newFile();
    Files.writeString(attachment.toPath(), contents);
    final AssetFileDescriptor descriptor = mock(AssetFileDescriptor.class);
    when(mResolver.openAssetFileDescriptor(eq(uri), eq("r"), any(CancellationSignal.class))).thenReturn(descriptor);
    when(descriptor.createInputStream()).thenReturn(new FileInputStream(attachment));
    try (InputStream stream = MapFileImport.Source.create(mApp, uri, BINARY).open())
    {
      assertNull("A recognized bookmark must not go to the map importer", stream);
    }
  }

  @Test
  public void opaqueBookmarksKeepTheirNamesAndSeparateCopies() throws IOException
  {
    final File dir = cache.newFolder();
    when(mApp.getCacheDir()).thenReturn(dir);
    openAttachment(mUri, "Weekend /ride", "<gpx>first</gpx>");
    openAttachment(Uri.parse("content://provider/opaque/456"), "Weekend ride", "<gpx>second</gpx>");
    try (var files = Files.walk(dir.toPath()))
    {
      final var copies = files.filter(Files::isRegularFile).toList();
      assertEquals(2, copies.size());
      for (var copy : copies)
        assertEquals("Weekend ride.gpx", copy.getFileName().toString());
      assertNotEquals(Files.readString(copies.get(0)), Files.readString(copies.get(1)));
    }
  }

  @Test
  public void whatsappXmlWithLongPrologUsesGpxFallback() throws IOException
  {
    when(mApp.getCacheDir()).thenReturn(cache.newFolder());
    openAttachment(Uri.parse("content://com.whatsapp.provider.media/123"), "Trip",
                   "<?xml version='1.0'?><!--"
                       + "x".repeat(BookmarkFileType.PREFIX_SIZE) + "--><gpx/>");
  }

  @Test
  public void fileQueuedDuringMoveCanImportAfterStorageSwitch()
  {
    Imports.submitted = 0;
    final var storage = mock(ExecutorService.class);
    final var queued = ArgumentCaptor.forClass(Runnable.class);
    try (var pool = mockStatic(ThreadPool.class))
    {
      pool.when(ThreadPool::getStorage).thenReturn(storage);
      final var imports = new MapFileImport();
      MapFileImport.beginStorageMove();
      try
      {
        imports.schedule(mApp, List.of(mUri), "application/x-organicmaps-mwm", false);
        verify(storage).execute(queued.capture());
      }
      finally
      {
        MapFileImport.endStorageMove();
      }
      queued.getValue().run();
      assertEquals(1, Imports.submitted);
    }
  }

  @Test
  public void bookmarkFeedbackFinishesBeforeProgressReturns()
  {
    final var storage = mock(ExecutorService.class);
    final var queued = ArgumentCaptor.forClass(Runnable.class);
    final var looper = Shadows.shadowOf(Looper.getMainLooper());
    try (var pool = mockStatic(ThreadPool.class); var phone = Robolectric.buildActivity(FragmentActivity.class))
    {
      pool.when(ThreadPool::getStorage).thenReturn(storage);
      final var activity = phone.get();
      activity.setTheme(R.style.MwmTheme);
      phone.setup();
      final var imports = new MapFileImport();
      imports.observe(activity, ignored -> {});
      imports.schedule(mApp, List.of(mUri), "application/x-organicmaps-mwm", false);
      verify(storage).execute(queued.capture());
      queued.getValue().run();
      looper.idleFor(Duration.ofSeconds(1));
      final var bookmark = Snackbar.make(activity.findViewById(android.R.id.content), R.string.load_kmz_successful,
                                         Snackbar.LENGTH_LONG);
      bookmark.show();
      looper.idleFor(Duration.ofSeconds(1));
      assertTrue(bookmark.isShown());
      looper.idleFor(Duration.ofSeconds(3));
      final TextView message = activity.findViewById(com.google.android.material.R.id.snackbar_text);
      assertNotNull(message);
      assertEquals(activity.getString(R.string.map_import_progress), message.getText().toString());
    }
  }

  @Test
  public void mixedDeliveriesSurviveDisplayHandoffAndAreConsumedOnce()
  {
    Bookmarks.imported.clear();
    final var app = new MwmApplication();
    final var storage = mock(ExecutorService.class);
    final var queued = ArgumentCaptor.forClass(Runnable.class);
    final List<List<Uri>> received = new ArrayList<>();
    final Uri first = Uri.parse("content://provider/one.gpx");
    final Uri second = Uri.parse("content://provider/two.kml");
    try (var pool = mockStatic(ThreadPool.class))
    {
      pool.when(ThreadPool::getStorage).thenReturn(storage);
      try (var phone = Robolectric.buildActivity(FragmentActivity.class).setup())
      {
        app.getMapFileImport().observe(phone.get(), received::add);
        app.getMapFileImport().schedule(mApp, List.of(mUri, first), BINARY, false);
        app.getMapFileImport().schedule(mApp, List.of(second), BINARY, false);
        verify(storage, org.mockito.Mockito.times(2)).execute(queued.capture());
      }

      // The phone activity has finished. Both deliveries complete before it is opened again.
      queued.getAllValues().get(0).run();
      assertEquals(List.of(first), Bookmarks.imported);
      final var result = ReflectionHelpers.callConstructor(MapManager.ImportResult.class,
                                                           ClassParameter.from(String.class, "map_import_imported"),
                                                           ClassParameter.from(String.class, "Monaco"));
      Imports.completion.onFinished(Imports.submitted, new MapManager.ImportResult[] {result});
      queued.getAllValues().get(1).run();
      assertEquals(List.of(first, second), Bookmarks.imported);
      assertTrue(received.isEmpty());
      try (var next = Robolectric.buildActivity(FragmentActivity.class))
      {
        next.get().setTheme(R.style.MwmTheme);
        next.setup();
        app.getMapFileImport().observe(next.get(), received::add);
        assertTrue(ShadowDialog.getLatestDialog().isShowing());
        ShadowDialog.getLatestDialog().dismiss();
        Shadows.shadowOf(Looper.getMainLooper()).idle();
        assertEquals(List.of(List.of(), List.of()), received);
        assertFalse(app.getMapFileImport().hasDelivery());
        next.pause().resume();
        assertEquals(2, received.size());
        assertEquals(List.of(first, second), Bookmarks.imported);
      }
    }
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
  public void cancellationClosesActiveProviderStream() throws IOException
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
    assertEquals(".gpx",
                 BookmarkFileType.guessExtension(
                     new ByteArrayInputStream("<?xml version='1.0'?><gpx>".getBytes(StandardCharsets.UTF_8)), mUri));
    assertEquals(".geojson",
                 BookmarkFileType.guessExtension(
                     new ByteArrayInputStream(" { \"type\": \"Feature\" }".getBytes(StandardCharsets.UTF_8)), mUri));
    assertEquals(".kmz", BookmarkFileType.guessExtension(
                             new ByteArrayInputStream(new byte[] {'P', 'K', 3, 4, 20, 0, 0, 0}), mUri));
  }
}
