package app.organicmaps.bookmarks;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import androidx.test.platform.app.InstrumentationRegistry;
import app.organicmaps.MwmApplication;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import java.io.File;
import java.io.FileWriter;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import org.junit.Test;

public class BookmarkMoveTest
{
  @Test
  public void movesUseCurrentListsAfterRepeatedAndExternalEdits() throws Exception
  {
    var instrumentation = InstrumentationRegistry.getInstrumentation();
    var app = MwmApplication.from(instrumentation.getTargetContext());
    var ready = new CountDownLatch(1);
    var init = new FutureTask<Void>(() -> {
      app.initOrganicMaps();
      app.getMapsReadiness().runWhenReady(ready::countDown);
      return null;
    });
    instrumentation.runOnMainSync(init);
    init.get();
    assertTrue(ready.await(30, TimeUnit.SECONDS));

    File file = File.createTempFile("move-", ".kml", app.getCacheDir());
    try (var writer = new FileWriter(file))
    {
      writer.write("<kml xmlns=\"http://www.opengis.net/kml/2.2\"><Document><name>" + file.getName()
                   + "</name><Placemark><name>Test</name><Point><coordinates>1,2</coordinates></Point></Placemark>"
                   + "<Placemark><LineString><coordinates>1,2 2,3</coordinates></LineString></Placemark>"
                   + "</Document></kml>");
    }

    var imported = new CountDownLatch(1);
    var listener = new BookmarkManager.BookmarksLoadingListener() {
      @Override
      public void onBookmarksLoadingFinished()
      {
        if (BookmarkManager.INSTANCE.getCategories().stream().anyMatch(c -> c.getName().equals(file.getName())))
          imported.countDown();
      }
    };
    instrumentation.runOnMainSync(() -> {
      BookmarkManager.INSTANCE.addLoadingListener(listener);
      BookmarkManager.INSTANCE.loadBookmarksFile(file.getAbsolutePath(), true);
    });
    try
    {
      assertTrue(imported.await(30, TimeUnit.SECONDS));
    }
    finally
    {
      instrumentation.runOnMainSync(() -> BookmarkManager.INSTANCE.removeLoadingListener(listener));
    }

    var move = new FutureTask<Void>(() -> {
      var manager = BookmarkManager.INSTANCE;
      BookmarkCategory first =
          manager.getCategories().stream().filter(c -> c.getName().equals(file.getName())).findFirst().get();
      long second = manager.createCategory(file.getName() + "-B");
      long third = manager.createCategory(file.getName() + "-C");
      try
      {
        long id = first.getBookmarkIdByPosition(0);
        var info = manager.getBookmarkInfo(id);
        info.changeCategory(second);
        info.changeCategory(third);
        assertEquals(third, info.getCategoryId());
        assertEquals(third, manager.getBookmarkInfo(id).getCategoryId());
        assertEquals(0, manager.getCategoryById(first.getId()).getBookmarksCount());
        assertEquals(0, manager.getCategoryById(second).getBookmarksCount());
        assertEquals(id, manager.getCategoryById(third).getBookmarkIdByPosition(0));

        // Another screen moved the track after the editor took its snapshot.
        long trackId = first.getTrackIdByPosition(0);
        var track = manager.getTrack(trackId);
        long[] none = {};
        manager.moveBookmarksAndTracks(none, new long[] {trackId}, none, second);
        assertEquals(second, manager.getTrack(trackId).getCategoryId());
        track.setCategoryId(first.getId());
        assertEquals(first.getId(), manager.getTrack(trackId).getCategoryId());
        assertEquals(0, manager.getCategoryById(second).getTracksCount());
      }
      finally
      {
        manager.deleteCategory(third);
        manager.deleteCategory(second);
        manager.deleteCategory(first.getId());
      }
      return null;
    });
    instrumentation.runOnMainSync(move);
    move.get();
  }
}
