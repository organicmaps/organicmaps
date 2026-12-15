package app.organicmaps.sdk.settings;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mockStatic;

import android.app.Application;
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

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, shadows = StorageMoveTest.Core.class)
public class StorageMoveTest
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
  public void failedMovePreservesBothVolumes() throws Exception
  {
    final File source = mDir.newFolder("source");
    final File target = mDir.newFolder("target");
    final File region = new File(source, "Region.mwm");
    final File terrain = new File(mDir.newFolder("source", "terrain", "261104"), "N60W085.twm");
    Files.write(region.toPath(), new byte[] {1});
    Files.write(terrain.toPath(), new byte[] {2});
    final File existing = new File(mDir.newFolder("target", "terrain", "261104"), terrain.getName());
    Files.write(existing.toPath(), new byte[] {3});
    try (var log = mockStatic(Logger.class))
    {
      assertFalse(StoragePathManager.moveStorage(target.getPath(), source.getPath()));
      assertTrue(region.exists() && terrain.exists());
      assertEquals(3, Files.readAllBytes(existing.toPath())[0]);
      assertFalse(new File(target, region.getName()).exists());

      assertTrue(existing.delete());
      assertTrue(StoragePathManager.moveStorage(target.getPath(), source.getPath()));
      assertFalse(region.exists() || terrain.exists());
      assertEquals(1, Files.readAllBytes(new File(target, region.getName()).toPath())[0]);
      assertEquals(2, Files.readAllBytes(existing.toPath())[0]);
    }
  }

  @Test
  public void disconnectedStorageIsNotAnEmptyMove() throws Exception
  {
    try (var log = mockStatic(Logger.class))
    {
      final String missing = new File(mDir.getRoot(), "missing").getPath();
      final String empty = mDir.newFolder().getPath();
      assertFalse(StoragePathManager.moveStorage(empty, missing));
      assertFalse(StoragePathManager.moveStorage(missing, empty));
    }
  }
}
