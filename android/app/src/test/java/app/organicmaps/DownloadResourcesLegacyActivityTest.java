package app.organicmaps;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.app.Application;
import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;
import app.organicmaps.intent.Factory;
import java.util.ArrayList;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class DownloadResourcesLegacyActivityTest
{
  @Test
  public void startupImportIsNotReplayedOnTheMap()
  {
    final Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse("content://files/World.mwm"));
    DownloadResourcesLegacyActivity.keepRemainingFiles(intent, List.of());
    assertTrue(MwmActivity.isIntentConsumed(null, intent));
  }

  @Test
  public void partialImportRetainsOnlyBookmarkStreamsAndGrants()
  {
    final Uri map = Uri.parse("content://files/WorldCoasts.mwm");
    final Uri first = Uri.parse("content://files/track.gpx");
    final Uri second = Uri.parse("content://files/places.kmz");
    final Intent intent =
        new Intent(Intent.ACTION_SEND_MULTIPLE)
            .putParcelableArrayListExtra(Intent.EXTRA_STREAM, new ArrayList<>(List.of(map, first, second)))
            .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION);
    intent.setClipData(ClipData.newRawUri(null, map));

    DownloadResourcesLegacyActivity.keepRemainingFiles(intent, List.of(first, second));
    assertFalse(MwmActivity.isIntentConsumed(null, intent));
    assertEquals(List.of(first, second), Factory.getLocalFiles(intent));
    assertEquals(2, intent.getClipData().getItemCount());
    assertEquals(first, intent.getClipData().getItemAt(0).getUri());
    assertEquals(second, intent.getClipData().getItemAt(1).getUri());
    assertTrue((intent.getFlags() & Intent.FLAG_GRANT_READ_URI_PERMISSION) != 0);
  }
}
