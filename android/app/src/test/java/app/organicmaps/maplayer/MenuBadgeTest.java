package app.organicmaps.maplayer;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.app.Application;
import android.view.ContextThemeWrapper;
import app.organicmaps.R;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.downloader.UpdateInfo;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, shadows = MenuBadgeTest.Storage.class)
public class MenuBadgeTest
{
  @Implements(value = MapManager.class, isInAndroidSdk = false)
  public static class Storage
  {
    static int scans;
    static int count;

    @Implementation
    protected static UpdateInfo nativeGetUpdateInfo(String root)
    {
      scans++;
      return new UpdateInfo(count, 0);
    }
  }

  @Test
  public void updatesTakePrecedenceOverRecordingWithOneScanPerBadge()
  {
    final var context = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
    assertFalse(MapButtonsController.createMenuBadge(context, false).isVisible());
    Storage.count = 3;
    assertEquals(3, MapButtonsController.createMenuBadge(context, true).getNumber());
    Storage.count = 0;
    final var dot = MapButtonsController.createMenuBadge(context, true);
    assertTrue(dot.isVisible());
    assertFalse(dot.hasNumber());
    assertEquals(3, Storage.scans);
  }
}
