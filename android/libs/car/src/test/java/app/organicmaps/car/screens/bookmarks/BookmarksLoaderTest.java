package app.organicmaps.car.screens.bookmarks;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.os.Looper;
import androidx.car.app.CarContext;
import androidx.car.app.constraints.ConstraintManager;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.BookmarkInfo;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import app.organicmaps.sdk.bookmarks.data.SortedBlock;
import app.organicmaps.sdk.location.LocationHelper;
import java.util.ArrayList;
import java.util.List;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;
import org.robolectric.shadow.api.Shadow;

@RunWith(RobolectricTestRunner.class)
@Config(shadows = {BookmarksLoaderTest.Native.class, BookmarksLoaderTest.Bookmarks.class})
public class BookmarksLoaderTest
{
  @Implements(value = Framework.class, isInAndroidSdk = false)
  public static class Native
  {
    @Implementation
    protected static String[] nativeGetBookmarksFilesExts()
    {
      return new String[0];
    }
  }

  @Implements(value = BookmarkManager.class, isInAndroidSdk = false)
  public static class Bookmarks
  {
    BookmarkCategory category;
    final List<Long> requested = new ArrayList<>();
    long timestamp;

    @Implementation
    protected List<BookmarkCategory> getCategories()
    {
      return List.of(category);
    }

    @Implementation
    protected void getSortedBookmarks(long id, int type, boolean hasPosition, double lat, double lon, long request)
    {
      timestamp = request;
    }

    @Implementation
    protected BookmarkInfo getBookmarkInfo(long id)
    {
      requested.add(id);
      return null;
    }
  }

  private final BookmarkCategory mCategory = mock(BookmarkCategory.class);
  private Bookmarks mBookmarks;
  private BookmarksLoader mLoader;

  @Before
  public void setUp()
  {
    mBookmarks = Shadow.extract(BookmarkManager.INSTANCE);
    mBookmarks.category = mCategory;
    mBookmarks.requested.clear();
    final var car = mock(CarContext.class);
    final var limits = mock(ConstraintManager.class);
    when(car.getCarService(ConstraintManager.class)).thenReturn(limits);
    when(limits.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(2);
    when(mCategory.hasLastSortingType()).thenReturn(true);
    when(mCategory.getAvailableBookmarkSortingTypes(false))
        .thenReturn(new int[] {BookmarkCategory.SortingType.BY_NAME});
    mLoader = new BookmarksLoader(car, mock(LocationHelper.class), mCategory, items -> {});
  }

  @After
  public void tearDown()
  {
    mLoader.cancel();
  }

  private void load(int type)
  {
    when(mCategory.getLastSortingType()).thenReturn(type);
    mLoader.load();
    shadowOf(Looper.getMainLooper()).idle();
  }

  @Test
  public void unavailableDateSortUsesDefaultOrder()
  {
    when(mCategory.getBookmarksCount()).thenReturn(3);
    when(mCategory.getBookmarkIdByPosition(0)).thenReturn(8L);
    when(mCategory.getBookmarkIdByPosition(1)).thenReturn(3L);
    load(BookmarkCategory.SortingType.BY_TIME);
    assertEquals(List.of(8L, 3L), mBookmarks.requested);
  }

  @Test
  public void restartedLoadIgnoresOldResultsAndHonorsHostLimit()
  {
    load(BookmarkCategory.SortingType.BY_NAME);
    final long old = mBookmarks.timestamp;
    mLoader.cancel();
    load(BookmarkCategory.SortingType.BY_NAME);
    final SortedBlock[] result = {new SortedBlock("Bookmarks", new long[] {3, 8, 9}, new long[0], new long[0])};
    mLoader.onBookmarksSortingCompleted(result, old);
    assertTrue(mBookmarks.requested.isEmpty());
    mLoader.onBookmarksSortingCompleted(result, mBookmarks.timestamp);
    assertEquals(List.of(3L, 8L), mBookmarks.requested);
  }
}
