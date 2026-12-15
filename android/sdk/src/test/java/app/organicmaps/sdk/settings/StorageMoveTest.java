package app.organicmaps.sdk.settings;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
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
@Config(sdk = 34, application = Application.class, shadows = StorageMoveTest.FrameworkShadow.class)
public class StorageMoveTest
{
  @Rule
  public TemporaryFolder mDir = new TemporaryFolder();

  @Implements(value = Framework.class, isInAndroidSdk = false)
  public static class FrameworkShadow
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
      assertNull(StoragePathManager.copyMapsForMove(target.getPath(), source.getPath()));
      assertTrue(region.exists() && terrain.exists());
      assertEquals(3, Files.readAllBytes(existing.toPath())[0]);
      assertFalse(new File(target, region.getName()).exists());

      assertTrue(existing.delete());
      final Runnable cleanup = StoragePathManager.copyMapsForMove(target.getPath(), source.getPath());
      assertNotNull(cleanup);
      assertTrue(region.exists() && terrain.exists());
      assertEquals(1, Files.readAllBytes(new File(target, region.getName()).toPath())[0]);
      assertEquals(2, Files.readAllBytes(existing.toPath())[0]);
      cleanup.run();
      assertFalse(region.exists() || terrain.exists());
    }
  }

  @Test
  public void retryPreservesCompleteCopiesAndRollsBackOnlyNewOnes() throws Exception
  {
    final File source = mDir.newFolder("source");
    final File target = mDir.newFolder("target");
    final var storage = new StorageItem(target.getPath(), 2, 10, "SD", false);
    assertFalse(StoragePathManager.canMoveTo(storage, 3));
    final File staged = mDir.newFolder("target", ".map-move");
    final File temp = new File(staged, "current.tmp");
    Files.write(temp.toPath(), new byte[] {1, 2, 3});
    final File complete = new File(target, "East.mwm");
    Files.write(complete.toPath(), new byte[] {1});
    Files.copy(complete.toPath(), new File(source, "East.mwm").toPath());
    final File region = new File(target, "West.mwm");
    Files.write(new File(source, "West.mwm").toPath(), new byte[] {2});
    final File terrain = new File(mDir.newFolder("source", "terrain", "261104"), "N60W085.twm");
    Files.write(terrain.toPath(), new byte[] {3});

    // The parent of the last destination is a file, so publishing terrain fails after West.
    final File blocked = mDir.newFile("target/terrain");
    try (var log = mockStatic(Logger.class))
    {
      assertNull(StoragePathManager.copyMapsForMove(target.getPath(), source.getPath()));
      assertFalse(temp.exists());
      assertTrue(StoragePathManager.canMoveTo(storage, 3));
      assertTrue(complete.exists());
      assertFalse(region.exists());
      assertTrue(blocked.delete());
      assertNotNull(StoragePathManager.copyMapsForMove(target.getPath(), source.getPath()));
      assertTrue(staged.exists());

      // Restart after publishing the last copy but before committing the storage change.
      final Runnable cleanup = StoragePathManager.copyMapsForMove(target.getPath(), source.getPath());
      assertNotNull(cleanup);
      assertTrue(terrain.exists());
      cleanup.run();
      assertFalse(staged.exists());
      assertFalse(new File(source, "East.mwm").exists());
      assertEquals(1, Files.readAllBytes(complete.toPath())[0]);
      assertEquals(2, Files.readAllBytes(region.toPath())[0]);
      assertEquals(3, Files.readAllBytes(new File(target, "terrain/261104/N60W085.twm").toPath())[0]);
    }
  }

  @Test
  public void disconnectedStorageIsNotAnEmptyMove() throws Exception
  {
    try (var log = mockStatic(Logger.class))
    {
      final String missing = new File(mDir.getRoot(), "missing").getPath();
      final String empty = mDir.newFolder().getPath();
      assertNull(StoragePathManager.copyMapsForMove(empty, missing));
      assertNull(StoragePathManager.copyMapsForMove(missing, empty));
    }
  }
}
