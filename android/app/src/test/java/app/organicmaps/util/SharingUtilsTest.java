package app.organicmaps.util;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.robolectric.Shadows.shadowOf;

import android.app.Activity;
import android.app.Application;
import android.content.Intent;
import android.net.Uri;
import android.os.Looper;
import androidx.activity.result.ActivityResultLauncher;
import androidx.annotation.Nullable;
import androidx.appcompat.app.AppCompatActivity;
import app.organicmaps.R;
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import java.io.ByteArrayInputStream;
import java.io.File;
import java.nio.file.Files;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.android.controller.ActivityController;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowToast;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class SharingUtilsTest
{
  private static final Uri SOURCE = Uri.parse("content://app.organicmaps/track.gpx");
  private static final byte[] CONTENTS = "<gpx/>".getBytes();
  private final ActivityController<AppCompatActivity> mController = Robolectric.buildActivity(AppCompatActivity.class);
  private final AppCompatActivity mActivity = mController.get();
  private final ActivityResultLauncher<SharingUtils.SharingIntent> mLauncher = SharingUtils.RegisterLauncher(mActivity);
  private final AtomicBoolean mReadOffMainThread = new AtomicBoolean();

  @Before
  public void setUp()
  {
    mActivity.setTheme(R.style.MwmTheme);
    mController.setup();
    shadowOf(mActivity.getContentResolver()).registerInputStreamSupplier(SOURCE, () -> {
      mReadOffMainThread.set(Looper.myLooper() != Looper.getMainLooper());
      return new ByteArrayInputStream(CONTENTS);
    });
  }

  @After
  public void tearDown()
  {
    mController.close();
  }

  private void finishSave(@Nullable Uri source, @Nullable Uri destination) throws Exception
  {
    mLauncher.launch(new SharingUtils.SharingIntent(new Intent(Intent.ACTION_CREATE_DOCUMENT), source));
    final int requestCode = shadowOf(mActivity).getNextStartedActivityForResult().requestCode;
    mActivity.getActivityResultRegistry().dispatchResult(
        requestCode, destination == null ? Activity.RESULT_CANCELED : Activity.RESULT_OK,
        destination == null ? null : new Intent().setData(destination));
    // The single storage worker finishes the copy before starting the next task.
    assertEquals(source != null && destination != null,
                 ThreadPool.getStorage().submit(mReadOffMainThread::get).get(5, TimeUnit.SECONDS));
    shadowOf(Looper.getMainLooper()).idle();
  }

  @Test
  public void cancellationIsSilentAndRetryReplacesTheEntireFile() throws Exception
  {
    finishSave(SOURCE, null);
    final var file = new File(mActivity.getCacheDir(), "target.gpx").toPath();
    Files.writeString(file, "longer previous track");
    finishSave(SOURCE, Uri.fromFile(file.toFile()));
    assertArrayEquals(CONTENTS, Files.readAllBytes(file));
    assertEquals(0, ShadowToast.shownToastCount());
  }

  @Test
  public void reportsMissingSourceWhenThePickerReturnsAfterProcessDeath() throws Exception
  {
    final var document = Files.createTempFile(mActivity.getCacheDir().toPath(), "track", ".gpx");
    finishSave(null, Uri.fromFile(document.toFile()));
    assertEquals(mActivity.getString(R.string.bookmarks_error_message_share_general),
                 ShadowToast.getTextOfLatestToast());
  }

  @Test
  public void reportsUnavailableDestinationAndProviderErrors() throws Exception
  {
    final Uri destination = Uri.parse("content://unavailable/track.gpx");
    finishSave(SOURCE, destination);
    assertEquals(mActivity.getString(R.string.bookmarks_error_message_share_general),
                 ShadowToast.getTextOfLatestToast());
    for (var error : new RuntimeException[] {new SecurityException(), new IllegalStateException()})
    {
      shadowOf(mActivity.getContentResolver()).registerOutputStreamSupplier(destination, () -> { throw error; });
      finishSave(SOURCE, destination);
    }
    assertEquals(3, ShadowToast.shownToastCount());
  }
}
