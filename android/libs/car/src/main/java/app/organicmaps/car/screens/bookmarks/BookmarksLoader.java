package app.organicmaps.car.screens.bookmarks;

import android.graphics.drawable.Drawable;
import android.location.Location;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.CarContext;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.DistanceSpan;
import androidx.car.app.model.ForegroundCarColorSpan;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.Row;
import androidx.core.graphics.drawable.IconCompat;
import app.organicmaps.car.R;
import app.organicmaps.car.util.Colors;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.BookmarkInfo;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import app.organicmaps.sdk.bookmarks.data.Icon;
import app.organicmaps.sdk.bookmarks.data.SortedBlock;
import app.organicmaps.sdk.car.RoutingHelpers;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.util.Distance;
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.utils.Graphics;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.concurrent.Future;

class BookmarksLoader implements BookmarkManager.BookmarksSortingListener
{
  public interface OnBookmarksLoaded
  {
    void onBookmarksLoaded(@NonNull ItemList bookmarks);
  }

  // The maximum size should be equal to ConstraintManager.CONTENT_LIMIT_TYPE_LIST.
  // However, having more than 50 items results in android.os.TransactionTooLargeException.
  // This exception occurs because the data parcel size is too large to be transferred between services.
  // The primary cause of this issue is the icons. Even though we have the maximum Icon.TYPE_ICONS.length icons,
  // each row contains a unique icon, resulting in serialization of each icon.
  private static final int MAX_BOOKMARKS_SIZE = 50;

  @Nullable
  private Future<?> mBookmarkLoaderTask = null;

  @NonNull
  private final CarContext mCarContext;
  @NonNull
  private final LocationHelper mLocationHelper;

  @NonNull
  private final OnBookmarksLoaded mOnBookmarksLoaded;

  @NonNull
  private final BookmarkCategory mBookmarkCategory;
  private final int mBookmarksListSize;
  private long mLastSortTimestamp = 0;
  private boolean mIsLoading = false;

  public BookmarksLoader(@NonNull CarContext carContext, @NonNull LocationHelper locationHelper,
                         @NonNull BookmarkCategory bookmarkCategory, @NonNull OnBookmarksLoaded onBookmarksLoaded)
  {
    final ConstraintManager constraintManager = carContext.getCarService(ConstraintManager.class);
    final int maxCategoriesSize = constraintManager.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST);

    mCarContext = carContext;
    mLocationHelper = locationHelper;
    mOnBookmarksLoaded = onBookmarksLoaded;
    mBookmarkCategory = bookmarkCategory;
    mBookmarksListSize =
        Math.min(bookmarkCategory.getBookmarksCount(), Math.min(maxCategoriesSize, MAX_BOOKMARKS_SIZE));
  }

  public void load()
  {
    if (mIsLoading)
      return;
    mIsLoading = true;

    UiThread.runLater(() -> {
      if (!mIsLoading)
        return;
      BookmarkManager.INSTANCE.addSortingListener(this);
      if (sortBookmarks())
        return;

      loadBookmarksWithoutSorting();
    });
  }

  public void cancel()
  {
    if (mBookmarkLoaderTask != null)
      mBookmarkLoaderTask.cancel(true);
    finishLoading();
  }

  private void finishLoading()
  {
    mIsLoading = false;
    mLastSortTimestamp = 0;
    BookmarkManager.INSTANCE.removeSortingListener(this);
    mBookmarkLoaderTask = null;
  }

  /**
   * Calls BookmarkManager to sort bookmarks.
   *
   * @return false if the sorting not needed or can't be done.
   */
  private boolean sortBookmarks()
  {
    if (!mBookmarkCategory.hasLastSortingType())
      return false;

    final Location loc = mLocationHelper.getSavedLocation();
    final boolean hasMyPosition = loc != null;
    final int sortingType = mBookmarkCategory.getLastSortingType();
    @BookmarkCategory.SortingType
    final int[] available = mBookmarkCategory.getAvailableSortingTypes(hasMyPosition);
    if (BookmarkCategory.availableSortingType(available, sortingType) < 0)
      return false;

    final double lat = hasMyPosition ? loc.getLatitude() : 0;
    final double lon = hasMyPosition ? loc.getLongitude() : 0;

    mLastSortTimestamp = System.nanoTime();
    BookmarkManager.INSTANCE.getSortedCategory(mBookmarkCategory.getId(), sortingType, hasMyPosition, lat, lon,
                                               mLastSortTimestamp);

    return true;
  }

  private void loadBookmarksWithoutSorting()
  {
    final List<Long> bookmarkIds = new ArrayList<>();
    for (int i = 0; i < getCurrentBookmarksListSize(); ++i)
      bookmarkIds.add(mBookmarkCategory.getBookmarkIdByPosition(i));
    loadBookmarks(bookmarkIds);
  }

  private int getCurrentBookmarksListSize()
  {
    for (final BookmarkCategory category : BookmarkManager.INSTANCE.getCategories())
    {
      if (category.equals(mBookmarkCategory))
        return Math.min(category.getBookmarksCount(), mBookmarksListSize);
    }
    return 0;
  }

  private void loadBookmarks(@NonNull List<Long> bookmarksIds)
  {
    final List<BookmarkInfo> bookmarks = new ArrayList<>();
    for (int i = 0; i < mBookmarksListSize && i < bookmarksIds.size(); ++i)
    {
      final long id = bookmarksIds.get(i);
      @Nullable
      final BookmarkInfo bookmark = BookmarkManager.INSTANCE.getBookmarkInfo(id);
      if (bookmark != null)
        bookmarks.add(bookmark);
    }

    mBookmarkLoaderTask = ThreadPool.getWorker().submit(() -> {
      final ItemList bookmarksList = createBookmarksList(bookmarks);
      UiThread.run(() -> {
        if (!mIsLoading)
          return;
        finishLoading();
        mOnBookmarksLoaded.onBookmarksLoaded(bookmarksList);
      });
    });
  }

  @NonNull
  private ItemList createBookmarksList(@NonNull List<BookmarkInfo> bookmarks)
  {
    final Location location = mLocationHelper.getSavedLocation();
    final ItemList.Builder builder = new ItemList.Builder();
    final Map<Icon, CarIcon> iconsCache = new HashMap<>();
    for (final BookmarkInfo bookmarkInfo : bookmarks)
    {
      final Row.Builder itemBuilder = new Row.Builder();
      itemBuilder.setTitle(bookmarkInfo.getName());
      if (!bookmarkInfo.getAddress().isEmpty())
        itemBuilder.addText(bookmarkInfo.getAddress());
      final CharSequence description = getDescription(bookmarkInfo, location);
      if (description.length() != 0)
        itemBuilder.addText(description);
      final Icon icon = bookmarkInfo.getIcon();
      if (!iconsCache.containsKey(icon))
      {
        final Drawable drawable = Graphics.drawCircleAndImage(icon.argb(), R.dimen.bookmark_circle_size,
                                                              icon.getResId(), R.dimen.bookmark_icon_size, mCarContext);
        final CarIcon carIcon =
            new CarIcon
                .Builder(IconCompat.createWithBitmap(app.organicmaps.sdk.util.Graphics.drawableToBitmap(drawable)))
                .build();
        iconsCache.put(icon, carIcon);
      }
      itemBuilder.setImage(Objects.requireNonNull(iconsCache.get(icon)));
      itemBuilder.setOnClickListener(() -> BookmarkManager.INSTANCE.showBookmarkOnMap(bookmarkInfo.getBookmarkId()));
      builder.addItem(itemBuilder.build());
    }
    return builder.build();
  }

  @NonNull
  private static CharSequence getDescription(@NonNull BookmarkInfo bookmark, @Nullable Location location)
  {
    final SpannableStringBuilder result = new SpannableStringBuilder("");
    if (location != null)
    {
      result.append(" ");
      final Distance distance = bookmark.getDistance(location.getLatitude(), location.getLongitude(), 0.0);
      result.setSpan(DistanceSpan.create(RoutingHelpers.createDistance(distance)), 0, 1,
                     Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
      result.setSpan(ForegroundCarColorSpan.create(Colors.DISTANCE), 0, 1, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
    }

    if (!bookmark.getFeatureType().isEmpty())
    {
      if (result.length() > 0)
        result.append(" • ");
      result.append(bookmark.getFeatureType());
    }

    return result;
  }

  @Override
  public void onBookmarksSortingCompleted(@NonNull SortedBlock[] sortedBlocks, long timestamp)
  {
    if (mLastSortTimestamp == 0 || mLastSortTimestamp != timestamp)
      return;
    mLastSortTimestamp = 0;

    final List<Long> bookmarkIds = new ArrayList<>();
    for (final SortedBlock block : sortedBlocks)
      bookmarkIds.addAll(block.getBookmarkIds());
    loadBookmarks(bookmarkIds);
  }

  @Override
  public void onBookmarksSortingCancelled(long timestamp)
  {
    if (mLastSortTimestamp == 0 || mLastSortTimestamp != timestamp)
      return;
    mLastSortTimestamp = 0;
    loadBookmarksWithoutSorting();
  }
}
