package app.organicmaps.sdk.settings;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.content.Context;
import android.os.Environment;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.util.log.Logger;
import java.io.File;
import java.nio.file.Files;
import org.junit.Rule;
import org.junit.Test;
import org.junit.rules.TemporaryFolder;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;
import org.robolectric.shadows.ShadowEnvironment;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, shadows = StorageSelectionTest.Core.class)
public class StorageSelectionTest
{
  @Rule
  public TemporaryFolder mDir = new TemporaryFolder();

  @Implements(Framework.class)
  public static class Core
  {
    @Implementation
    public static String nativeGetDataFileExt()
    {
      return ".mwm";
    }

    @Implementation
    public static String[] nativeGetMovableFilesExts()
    {
      return new String[] {".mwm", ".twm"};
    }
  }

  @Test
  public void configuredStorageKeepsStandaloneTerrainOnStartup() throws Exception
  {
    final Context context = mock(Context.class);
    final File selected = mDir.newFolder("private");
    final File shared = mDir.newFolder("shared");
    final File folder = mDir.newFolder("private", "terrain", "261104");
    final String path = selected.getCanonicalPath() + "/";
    when(context.getFilesDir()).thenReturn(selected);
    when(context.getExternalFilesDirs(null)).thenReturn(new File[] {shared});
    try (var settings = mockStatic(app.organicmaps.sdk.util.Config.class); var log = mockStatic(Logger.class))
    {
      settings.when(app.organicmaps.sdk.util.Config::getStoragePath).thenReturn(path);
      ShadowEnvironment.setExternalStorageState(shared, Environment.MEDIA_MOUNTED);
      assertEquals(shared.getCanonicalPath() + "/", StoragePathManager.findMapsStorage(context));
      Files.write(new File(folder, "N60W085.twm").toPath(), new byte[] {1});
      assertEquals(path, StoragePathManager.findMapsStorage(context));

      settings.when(app.organicmaps.sdk.util.Config::getStoragePath).thenReturn("");
      assertEquals(shared.getCanonicalPath() + "/", StoragePathManager.findMapsStorage(context));
    }
  }
}
