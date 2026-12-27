package app.organicmaps.car.screens.bookmarks;

import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.os.Looper;
import androidx.car.app.CarContext;
import androidx.car.app.constraints.ConstraintManager;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.BookmarkInfo;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import app.organicmaps.sdk.location.LocationHelper;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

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
    static final BookmarkCategory CATEGORY = mock(BookmarkCategory.class);

    @Implementation
    protected List<BookmarkCategory> getCategories()
    {
      return List.of(CATEGORY);
    }

    @Implementation
    protected BookmarkInfo getBookmarkInfo(long id)
    {
      return null;
    }
  }

  @Test
  public void unavailableTypeGroupingReadsBookmarksInDefaultOrder()
  {
    final var car = mock(CarContext.class);
    final var constraints = mock(ConstraintManager.class);
    when(car.getCarService(ConstraintManager.class)).thenReturn(constraints);
    when(constraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(10);
    final var category = Bookmarks.CATEGORY;
    when(category.getBookmarksCount()).thenReturn(2);
    when(category.hasLastSortingType()).thenReturn(true);
    when(category.getLastSortingType()).thenReturn(BookmarkCategory.SortingType.BY_TYPE);
    when(category.getAvailableSortingTypes(false)).thenReturn(new int[] {BookmarkCategory.SortingType.BY_NAME});
    final var loader = new BookmarksLoader(car, mock(LocationHelper.class), category, items -> {});
    loader.load();
    shadowOf(Looper.getMainLooper()).idle();
    verify(category).getBookmarkIdByPosition(0);
    verify(category).getBookmarkIdByPosition(1);
    loader.cancel();
  }
}
