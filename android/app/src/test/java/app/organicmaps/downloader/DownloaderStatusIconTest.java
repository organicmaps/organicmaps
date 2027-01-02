package app.organicmaps.downloader;

import static org.junit.Assert.assertEquals;

import android.app.Application;
import android.view.ContextThemeWrapper;
import android.view.LayoutInflater;
import android.view.View;
import app.organicmaps.R;
import app.organicmaps.sdk.downloader.CountryItem;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34)
public class DownloaderStatusIconTest
{
  @Test
  public void actionDescriptionFollowsDownloadStatus()
  {
    final var context = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
    final View frame = LayoutInflater.from(context).inflate(R.layout.downloader_status, null);
    final View icon = frame.findViewById(R.id.downloader_status);
    final var statusIcon = new DownloaderStatusIcon(frame);
    final var country = new CountryItem("France_Nice");

    country.status = CountryItem.STATUS_DOWNLOADABLE;
    statusIcon.update(country);
    assertEquals(context.getText(R.string.downloader_download_map), icon.getContentDescription());

    country.status = CountryItem.STATUS_FAILED;
    statusIcon.update(country);
    assertEquals(context.getText(R.string.downloader_retry), icon.getContentDescription());

    country.status = CountryItem.STATUS_DOWNLOADABLE;
    statusIcon.update(country);
    assertEquals(context.getText(R.string.downloader_download_map), icon.getContentDescription());
  }
}
