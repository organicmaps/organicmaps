package app.organicmaps.bookmarks;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.app.Application;
import android.content.Intent;
import android.net.Uri;
import android.widget.TextView;
import androidx.appcompat.app.AppCompatActivity;
import androidx.fragment.app.Fragment;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager.BookmarksSharingListener;
import app.organicmaps.sdk.bookmarks.data.BookmarkSharingResult;
import app.organicmaps.sdk.bookmarks.data.FileType;
import app.organicmaps.sdk.bookmarks.data.Track;
import java.io.File;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.android.controller.ActivityController;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;
import org.robolectric.shadows.ShadowDialog;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class,
        shadows = {BookmarksSharingHelperTest.NativeFramework.class, BookmarksSharingHelperTest.NativeBookmarks.class})
public class BookmarksSharingHelperTest
{
  @Implements(Framework.class)
  public static class NativeFramework
  {
    @Implementation
    public static String[] nativeGetBookmarksFilesExts()
    {
      return new String[] {".gpx"};
    }
  }

  @Implements(BookmarkManager.class)
  public static class NativeBookmarks
  {
    static BookmarksSharingListener callback;

    @Implementation
    public static void nativePrepareTrackFileForSharing(long trackId, int fileType, BookmarksSharingListener listener)
    {
      callback = listener;
    }

    @Implementation
    public static void nativePrepareFileForSharing(long[] categoryIds, int fileType, BookmarksSharingListener listener)
    {
      callback = listener;
    }
  }

  private ActivityController<AppCompatActivity> mController;
  private AppCompatActivity mActivity;

  @Before
  public void setUp()
  {
    NativeBookmarks.callback = null;
    mController = Robolectric.buildActivity(AppCompatActivity.class);
    mActivity = mController.get();
    mActivity.setTheme(R.style.MwmTheme);
    mController.setup();
  }

  @After
  public void tearDown()
  {
    mController.close();
  }

  private BookmarksSharingHelper openScreen()
  {
    final var fragment = new Fragment(android.R.layout.simple_list_item_1);
    final var helper = new BookmarksSharingHelper(fragment);
    mActivity.getSupportFragmentManager().beginTransaction().replace(android.R.id.content, fragment).commitNow();
    return helper;
  }

  @Test
  public void tracksShareOnlyTheirOwnFileAndListsKeepTheirMessage()
  {
    final Track track = mock(Track.class);
    when(track.getName()).thenReturn("First");
    openScreen().shareTrack(track, FileType.Gpx);
    final var first = NativeBookmarks.callback;
    final var progress = ShadowDialog.getLatestDialog();

    final var helper = openScreen();
    assertFalse(progress.isShowing());
    when(track.getName()).thenReturn("A/B");
    helper.shareTrack(track, FileType.Gpx);
    first.onPreparedFileForSharing(success("First.gpx"));
    assertNull(shadowOf(mActivity).getNextStartedActivity());

    final Intent named = completeExport("AB.gpx");
    assertEquals("A/B", named.getStringExtra(Intent.EXTRA_SUBJECT));
    assertFalse(named.hasExtra(Intent.EXTRA_TEXT));

    when(track.getName()).thenReturn("   ");
    helper.shareTrack(track, FileType.Gpx);
    final Intent unnamed = completeExport("Track.gpx");
    assertEquals(mActivity.getString(app.organicmaps.sdk.R.string.track_title),
                 unnamed.getStringExtra(Intent.EXTRA_SUBJECT));
    assertFalse(unnamed.hasExtra(Intent.EXTRA_TEXT));

    final var category = mock(BookmarkCategory.class);
    when(category.getBookmarksCount()).thenReturn(1);
    helper.shareCategory(category, FileType.Gpx);
    final Intent list = completeExport("List.gpx");
    assertEquals(mActivity.getString(R.string.share_bookmarks_email_subject),
                 list.getStringExtra(Intent.EXTRA_SUBJECT));
    assertEquals(mActivity.getString(R.string.share_bookmarks_email_body), list.getStringExtra(Intent.EXTRA_TEXT));
  }

  @Test
  public void mixedListNeedsConfirmationBeforeGpxExport()
  {
    final var helper = openScreen();
    final var category = mock(BookmarkCategory.class);
    when(category.getTracksCount()).thenReturn(1);
    when(category.getAreasCount()).thenReturn(1);

    helper.shareCategory(category, FileType.Gpx);
    final var warning = ShadowDialog.getLatestDialog();
    final TextView message = warning.findViewById(android.R.id.message);
    assertEquals(mActivity.getString(R.string.gpx_export_areas_hint), message.getText());
    warning.findViewById(android.R.id.button2).performClick();
    shadowOf(mActivity.getMainLooper()).idle();
    assertNull(NativeBookmarks.callback);

    helper.shareCategory(category, FileType.Gpx);
    ShadowDialog.getLatestDialog().findViewById(android.R.id.button1).performClick();
    shadowOf(mActivity.getMainLooper()).idle();
    assertNotNull(NativeBookmarks.callback);
  }

  @Test
  public void failedTrackExportShowsAnError()
  {
    final Track track = mock(Track.class);
    when(track.getName()).thenReturn("Hike");
    openScreen().shareTrack(track, FileType.Gpx);
    NativeBookmarks.callback.onPreparedFileForSharing(
        new BookmarkSharingResult(BookmarkSharingResult.FILE_ERROR, "", "", "Cannot write file"));

    assertNull(shadowOf(mActivity).getNextStartedActivity());
    final var dialog = ShadowDialog.getLatestDialog();
    final TextView message = dialog.findViewById(android.R.id.message);
    assertEquals(mActivity.getString(R.string.bookmarks_error_message_share_general), message.getText());
    dialog.dismiss();
  }

  private BookmarkSharingResult success(String fileName)
  {
    final var file = new File(mActivity.getCacheDir(), fileName);
    return new BookmarkSharingResult(BookmarkSharingResult.SUCCESS, file.getPath(), "application/gpx+xml", "");
  }

  private Intent completeExport(String fileName)
  {
    NativeBookmarks.callback.onPreparedFileForSharing(success(fileName));
    final Intent chooser = shadowOf(mActivity).getNextStartedActivity();
    final Intent send = chooser.getParcelableExtra(Intent.EXTRA_INTENT, Intent.class);
    assertEquals(Intent.ACTION_SEND, send.getAction());
    assertEquals("application/gpx+xml", send.getType());
    final Uri stream = send.getParcelableExtra(Intent.EXTRA_STREAM, Uri.class);
    assertEquals(fileName, stream.getLastPathSegment());
    for (Intent intent : new Intent[] {send, chooser})
    {
      assertEquals(stream, intent.getClipData().getItemAt(0).getUri());
      assertTrue((intent.getFlags() & Intent.FLAG_GRANT_READ_URI_PERMISSION) != 0);
    }
    return send;
  }
}
