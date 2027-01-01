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
import java.util.Arrays;
import java.util.HashMap;
import java.util.List;
import java.util.Map;
import java.util.Objects;
import java.util.concurrent.Future;
import java.util.stream.Collectors;
import java.util.stream.IntStream;
import java.util.stream.Stream;

class BookmarksLoader implements BookmarkManager.BookmarksSortingListener
{
  public interface OnBookmarksLoaded
  {
    void onBookmarksLoaded(@NonNull ItemList bookmarks);
  }

  // Large lists of bitmap icons can exceed the Binder transaction limit.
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
  private final int mListLimit;
  private long mLoadTimestamp;

  public BookmarksLoader(@NonNull CarContext carContext, @NonNull LocationHelper locationHelper,
                         @NonNull BookmarkCategory bookmarkCategory, @NonNull OnBookmarksLoaded onBookmarksLoaded)
  {
    final ConstraintManager constraintManager = carContext.getCarService(ConstraintManager.class);
    final int listLimit = constraintManager.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST);

    mCarContext = carContext;
    mLocationHelper = locationHelper;
    mOnBookmarksLoaded = onBookmarksLoaded;
    mBookmarkCategory = bookmarkCategory;
    mListLimit = Math.min(listLimit, MAX_BOOKMARKS_SIZE);
  }

  public void load()
  {
    if (mLoadTimestamp != 0)
      return;
    final long timestamp = System.nanoTime();
    mLoadTimestamp = timestamp;

    UiThread.runLater(() -> {
      if (timestamp == mLoadTimestamp && !sortBookmarks())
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
    mLoadTimestamp = 0;
    BookmarkManager.INSTANCE.removeSortingListener(this);
    mBookmarkLoaderTask = null;
  }

  private boolean sortBookmarks()
  {
    if (!mBookmarkCategory.hasLastSortingType())
      return false;

    final int sortingType = mBookmarkCategory.getLastSortingType();
    final Location loc = mLocationHelper.getSavedLocation();
    final boolean hasMyPosition = loc != null;
    if (sortingType == BookmarkCategory.SortingType.BY_DISTANCE && !hasMyPosition)
      return false;
    // Only type and date depend on the contents of the list.
    if (sortingType == BookmarkCategory.SortingType.BY_TYPE || sortingType == BookmarkCategory.SortingType.BY_TIME)
    {
      final int[] available = mBookmarkCategory.getAvailableBookmarkSortingTypes(hasMyPosition);
      if (Arrays.stream(available).noneMatch(type -> type == sortingType))
        return false;
    }

    final double lat = hasMyPosition ? loc.getLatitude() : 0;
    final double lon = hasMyPosition ? loc.getLongitude() : 0;

    BookmarkManager.INSTANCE.addSortingListener(this);
    BookmarkManager.INSTANCE.getSortedBookmarks(mBookmarkCategory.getId(), sortingType, hasMyPosition, lat, lon,
                                                mLoadTimestamp);

    return true;
  }

  private void loadBookmarksWithoutSorting()
  {
    loadBookmarks(IntStream.range(0, getCurrentBookmarkCount()).mapToObj(mBookmarkCategory::getBookmarkIdByPosition));
  }

  private int getCurrentBookmarkCount()
  {
    for (final BookmarkCategory category : BookmarkManager.INSTANCE.getCategories())
    {
      if (category.equals(mBookmarkCategory))
        return category.getBookmarksCount();
    }
    return 0;
  }

  private void loadBookmarks(@NonNull Stream<Long> ids)
  {
    final List<BookmarkInfo> bookmarks = ids.limit(mListLimit)
                                             .map(BookmarkManager.INSTANCE::getBookmarkInfo)
                                             .filter(Objects::nonNull)
                                             .collect(Collectors.toList());
    final long timestamp = mLoadTimestamp;
    mBookmarkLoaderTask = ThreadPool.getWorker().submit(() -> {
      final ItemList bookmarksList = createBookmarksList(bookmarks);
      UiThread.run(() -> {
        if (timestamp != mLoadTimestamp)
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
    if (mLoadTimestamp != timestamp)
      return;

    loadBookmarks(Arrays.stream(sortedBlocks).flatMap(block -> block.getBookmarkIds().stream()));
  }

  @Override
  public void onBookmarksSortingCancelled(long timestamp)
  {
    if (mLoadTimestamp != timestamp)
      return;
    loadBookmarksWithoutSorting();
  }
}
