package app.organicmaps.car.screens.maps.view;

import android.location.Location;
import android.text.TextUtils;
import androidx.annotation.DrawableRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.StringRes;
import androidx.annotation.VisibleForTesting;
import androidx.car.app.CarContext;
import androidx.car.app.Screen;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarColor;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.model.Row;
import androidx.car.app.versioning.CarAppApiLevels;
import androidx.core.graphics.drawable.IconCompat;
import app.organicmaps.car.R;
import app.organicmaps.car.screens.maps.DeleteMapsScreen;
import app.organicmaps.car.screens.maps.download.DownloadMapsScreenBuilder;
import app.organicmaps.car.screens.maps.download.DownloaderHelpers;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.StringUtils;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;
import java.util.function.BooleanSupplier;
import java.util.function.Predicate;

/** Shows a flat list of downloaded or updatable maps, and the rows of the Search tab. */
final class MapsViewer
{
  enum Type
  {
    Search("search", R.string.search, R.drawable.ic_search, 0),
    Mine("my_maps", R.string.my_maps, R.drawable.ic_address, R.string.downloader_no_downloaded_maps_title),
    Updatable("updatable_maps", R.string.updatable_maps, R.drawable.ic_downloader_update, R.string.up_to_date);

    @NonNull
    final String contentId;
    @StringRes
    final int title;
    @DrawableRes
    final int icon;
    @StringRes
    final int emptyMessage;

    Type(@NonNull String contentId, @StringRes int title, @DrawableRes int icon, @StringRes int emptyMessage)
    {
      this.contentId = contentId;
      this.title = title;
      this.icon = icon;
      this.emptyMessage = emptyMessage;
    }
  }

  // A row with two actions takes ~13 KB when sent to the host: 100 rows exceed the 1 MB binder limit.
  private static final int MAX_ROWS = 30;

  @NonNull
  private final Screen mScreen;
  @NonNull
  private final OrganicMaps mOrganicMapsContext;
  @NonNull
  private final Type mType;
  private final int mMaxRows;
  private int mStartIndex;
  @NonNull
  private final ArrayDeque<Integer> mPreviousStarts = new ArrayDeque<>();

  /** @param screen shows the lists and handles their actions while it is on top. */
  MapsViewer(@NonNull Screen screen, @NonNull OrganicMaps organicMapsContext, @NonNull Type type, int maxRows)
  {
    mScreen = screen;
    mOrganicMapsContext = organicMapsContext;
    mType = type;
    mMaxRows = maxRows;
  }

  static int getMaxRows(@NonNull CarContext carContext)
  {
    final ConstraintManager constraints = carContext.getCarService(ConstraintManager.class);
    return Math.min(MAX_ROWS, constraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST));
  }

  /** Builds the My Maps and Updates tabs, the Search tab is built by {@link MapsSearch}. */
  @NonNull
  ListTemplate buildTemplate()
  {
    final List<CountryItem> items = loadItems();
    while (mStartIndex >= items.size() && !mPreviousStarts.isEmpty())
      mStartIndex = mPreviousStarts.pop();

    final ItemList.Builder list = new ItemList.Builder();
    final boolean isNavigating = RoutingController.get().isNavigating();
    final int startIndex = mStartIndex;
    final int backRows = mStartIndex > 0 ? 1 : 0;
    int mapRows = mMaxRows - backRows;
    final boolean hasNext = items.size() - mStartIndex > mapRows;
    if (hasNext)
      --mapRows;
    final int endIndex = Math.min(items.size(), mStartIndex + mapRows);

    if (mStartIndex > 0)
    {
      list.addItem(
          createControlRow(mScreen.getCarContext().getString(R.string.back), R.drawable.ic_downloader_previous, () -> {
            if (isShown(startIndex))
              navigateBack();
          }));
    }
    if (hasNext)
    {
      list.addItem(createControlRow(mScreen.getCarContext().getString(R.string.next_button),
                                    R.drawable.ic_downloader_next, () -> {
                                      if (!isShown(startIndex))
                                        return;
                                      mPreviousStarts.push(mStartIndex);
                                      mStartIndex = endIndex;
                                      mScreen.invalidate();
                                    }));
    }
    for (final CountryItem item : items.subList(mStartIndex, endIndex))
      list.addItem(createRow(item, isNavigating, startIndex));

    final ListTemplate.Builder builder = new ListTemplate.Builder();
    if (items.isEmpty() && mType.emptyMessage != 0)
      builder.setSingleList(
          new ItemList.Builder().setNoItemsMessage(mScreen.getCarContext().getString(mType.emptyMessage)).build());
    else
      builder.setSingleList(list.build());
    if (!isNavigating)
      addActions(builder, startIndex);
    return builder.build();
  }

  /** @return {@code false} when already at the first page. */
  boolean navigateBack()
  {
    if (mPreviousStarts.isEmpty())
      return false;
    mStartIndex = mPreviousStarts.pop();
    mScreen.invalidate();
    return true;
  }

  int getStartIndex()
  {
    return mStartIndex;
  }

  /**
   * Search rows are flat too: a country or region row offers bulk actions, never another folder.
   * @param details replaces the map description, {@code null} keeps it.
   */
  @NonNull
  Row createSearchRow(@NonNull CountryItem item, @Nullable String details, boolean isNavigating,
                      @NonNull BooleanSupplier isCurrent)
  {
    return createRow(item, isNavigating, -1, details, isCurrent);
  }

  /** @return the not downloaded maps around the last known location. */
  @NonNull
  List<CountryItem> loadNearMe()
  {
    final Location location = mOrganicMapsContext.getLocationHelper().getSavedLocation();
    if (location == null)
      return new ArrayList<>();
    final List<CountryItem> items = new ArrayList<>();
    MapManager.nativeListItems(CountryItem.getRootId(), location.getLatitude(), location.getLongitude(),
                               true /* hasLocation */, false /* myMapsMode */, items);
    items.removeIf(item -> item.category != CountryItem.CATEGORY_NEAR_ME);
    items.sort(CountryItem::compareTo);
    return items;
  }

  @NonNull
  private List<CountryItem> loadItems()
  {
    final List<CountryItem> topLevel = new ArrayList<>();
    MapManager.nativeListItems(CountryItem.getRootId(), 0, 0, false /* hasLocation */, true /* myMapsMode */, topLevel);
    topLevel.sort(CountryItem::compareTo);

    final List<CountryItem> flatItems = new ArrayList<>();
    for (final CountryItem item : topLevel)
      appendMatchingItems(item, flatItems);
    return flatItems;
  }

  /** Adds a bulk-action row followed by every matching map file below it. */
  private void appendMatchingItems(@NonNull CountryItem item, @NonNull List<CountryItem> result)
  {
    if (MapManager.isLeaf(item.id))
    {
      if (mType != Type.Updatable || isUpdatable(item))
        result.add(item);
      return;
    }

    final List<CountryItem> children = new ArrayList<>();
    MapManager.nativeListItems(item.id, 0, 0, false /* hasLocation */, true /* myMapsMode */, children);
    children.sort(CountryItem::compareTo);
    final int start = result.size();
    for (final CountryItem child : children)
      appendMatchingItems(child, result);
    if (result.size() > start)
      result.add(start, item);
  }

  @NonNull
  private Row createRow(@NonNull CountryItem item, boolean isNavigating, int startIndex)
  {
    return createRow(item, isNavigating, startIndex, null);
  }

  @NonNull
  private Row createRow(@NonNull CountryItem item, boolean isNavigating, int startIndex,
                        @Nullable String overriddenDetails)
  {
    return createRow(item, isNavigating, startIndex, overriddenDetails, () -> true);
  }

  @NonNull
  private Row createRow(@NonNull CountryItem item, boolean isNavigating, int startIndex,
                        @Nullable String overriddenDetails, @NonNull BooleanSupplier isCurrent)
  {
    final CarContext context = mScreen.getCarContext();
    final boolean isGroup = !MapManager.isLeaf(item.id);
    final String details = overriddenDetails != null ? overriddenDetails
                         : isGroup                   ? getGroupDetails(item)
                                                     : item.description;
    final Row.Builder builder = new Row.Builder().setTitle(item.name).setImage(getIcon(selectIcon(item)));
    if (!TextUtils.isEmpty(details))
      builder.addText(details);

    if (isGroup && !isNavigating)
    {
      final boolean hasDownloadableMaps =
          mType == Type.Search && hasLeaves(item.id, false, it -> DownloaderHelpers.isDownloadable(it.status));
      final boolean hasUpdatableMaps = canUpdate(item);
      if (hasDownloadableMaps || hasUpdatableMaps)
      {
        builder.setOnClickListener(() -> {
          if (isActionAllowed(startIndex, isCurrent))
          {
            if (hasDownloadableMaps)
              download(item.id, false, it -> DownloaderHelpers.isDownloadable(it.status));
            else
              download(item.id, true, MapsViewer::isUpdatable);
          }
        });
      }
    }
    else
    {
      final boolean isUpdatable = isUpdatable(item);
      final String size = StringUtils.getFileSizeString(context, item.getDisplaySize(mType != Type.Search));
      builder.addText(DownloaderHelpers.isInProgress(item.status) ? context.getString(R.string.downloading) + " " + size
                                                                  : size);
      final boolean isDownloadable = mType == Type.Search && DownloaderHelpers.isDownloadable(item.status);
      if (!isNavigating && (isDownloadable || isUpdatable))
      {
        builder.setOnClickListener(() -> {
          if (!isActionAllowed(startIndex, isCurrent))
            return;
          if (isDownloadable)
            download(item.id, false, it -> DownloaderHelpers.isDownloadable(it.status));
          else
            download(item.id, true, MapsViewer::isUpdatable);
        });
      }
    }

    if (!isNavigating)
      addRowActions(builder, item, isGroup, startIndex);
    return builder.build();
  }

  /** Delete comes first, then Update or, with nothing to update, Download all. */
  private void addRowActions(@NonNull Row.Builder builder, @NonNull CountryItem item, boolean isGroup, int startIndex)
  {
    final boolean canDelete = mType != Type.Updatable && hasLeaves(item.id, true, MapsViewer::isDeletable);
    if (canDelete)
    {
      builder.addAction(createAction(R.drawable.ic_delete, CarColor.RED, () -> {
        if (isActionAllowed(startIndex, () -> true))
          delete(item.id);
      }));
      // Hosts allow a second row action since Car API 8.
      if (mScreen.getCarContext().getCarAppApiLevel() < CarAppApiLevels.LEVEL_8)
        return;
    }

    if (canUpdate(item))
    {
      builder.addAction(createAction(R.drawable.ic_downloader_update, CarColor.BLUE, () -> {
        if (isActionAllowed(startIndex, () -> true))
          download(item.id, true, MapsViewer::isUpdatable);
      }));
    }
    else if (isGroup && mType != Type.Updatable
             && hasLeaves(item.id, false, it -> DownloaderHelpers.isDownloadable(it.status)))
    {
      builder.addAction(createAction(R.drawable.ic_download, CarColor.BLUE, () -> {
        if (isActionAllowed(startIndex, () -> true))
          download(item.id, false, it -> DownloaderHelpers.isDownloadable(it.status));
      }));
    }
  }

  @NonNull
  private String getGroupDetails(@NonNull CountryItem item)
  {
    return mScreen.getCarContext().getString(R.string.downloader_status_maps) + ": "
  + mScreen.getCarContext().getString(R.string.downloader_of, item.childCount, item.totalChildCount);
  }

  private boolean canUpdate(@NonNull CountryItem item)
  {
    return hasLeaves(item.id, true, MapsViewer::isUpdatable);
  }

  @NonNull
  private Row createControlRow(@NonNull String title, @DrawableRes int icon, @NonNull Runnable onClick)
  {
    return new Row.Builder().setTitle(title).setImage(getIcon(icon)).setOnClickListener(onClick::run).build();
  }

  private void addActions(@NonNull ListTemplate.Builder builder, int startIndex)
  {
    if (mType == Type.Updatable && hasLeaves(CountryItem.getRootId(), true, MapsViewer::isUpdatable))
      builder.addAction(createAction(R.drawable.ic_downloader_update, CarColor.BLUE, () -> {
        if (isActionAllowed(startIndex, () -> true))
          download(CountryItem.getRootId(), true, MapsViewer::isUpdatable);
      }));
  }

  private static boolean hasLeaves(@NonNull CountryItem item, boolean myMapsMode,
                                   @NonNull Predicate<CountryItem> filter)
  {
    return MapManager.isLeaf(item.id) ? filter.test(item) : hasLeaves(item.id, myMapsMode, filter);
  }

  /** Stops at the first matching leaf, the rows are checked on every update. */
  private static boolean hasLeaves(@NonNull String root, boolean myMapsMode, @NonNull Predicate<CountryItem> filter)
  {
    if (MapManager.isLeaf(root))
      return filter.test(CountryItem.fill(root));
    final List<CountryItem> children = new ArrayList<>();
    MapManager.nativeListItems(root, 0, 0, false /* hasLocation */, myMapsMode, children);
    for (final CountryItem child : children)
    {
      if (hasLeaves(child, myMapsMode, filter))
        return true;
    }
    return false;
  }

  /**
   * The downloader progress requires leaf ids. Rows without children can still be groups with a single leaf.
   * @param myMapsMode visits only the downloaded subtrees.
   */
  @NonNull
  private static String[] collectLeaves(@NonNull String root, boolean myMapsMode,
                                        @NonNull Predicate<CountryItem> filter)
  {
    final Set<String> result = new LinkedHashSet<>();
    if (MapManager.isLeaf(root))
    {
      if (filter.test(CountryItem.fill(root)))
        result.add(root);
    }
    else
      collectLeaves(root, myMapsMode, filter, result);
    return result.toArray(new String[0]);
  }

  private static void collectLeaves(@NonNull String root, boolean myMapsMode, @NonNull Predicate<CountryItem> filter,
                                    @NonNull Set<String> result)
  {
    final List<CountryItem> children = new ArrayList<>();
    MapManager.nativeListItems(root, 0, 0, false /* hasLocation */, myMapsMode, children);
    for (final CountryItem child : children)
    {
      if (!MapManager.isLeaf(child.id))
        collectLeaves(child.id, myMapsMode, filter, result);
      else if (filter.test(child))
        result.add(child.id);
    }
  }

  /** A failed update keeps the old map, a failed new download is retried from Search. */
  @VisibleForTesting
  static boolean isUpdatable(@NonNull CountryItem item)
  {
    return item.status == CountryItem.STATUS_UPDATABLE || (item.status == CountryItem.STATUS_FAILED && item.present);
  }

  private static boolean isDeletable(@NonNull CountryItem item)
  {
    return item.present && !item.id.startsWith("World");
  }

  @DrawableRes
  @VisibleForTesting
  static int selectIcon(@NonNull CountryItem item)
  {
    if (item.totalChildCount > 1)
      return item.status == CountryItem.STATUS_DONE ? R.drawable.ic_downloader_folder_done
                                                    : R.drawable.ic_downloader_folder;
    return switch (item.status)
    {
      case CountryItem.STATUS_DONE -> R.drawable.ic_downloader_done;
      case CountryItem.STATUS_UPDATABLE -> R.drawable.ic_downloader_update;
      case CountryItem.STATUS_FAILED -> R.drawable.ic_downloader_failed;
      default -> R.drawable.ic_download;
    };
  }

  private Action createAction(@DrawableRes int icon, @NonNull CarColor color, @NonNull Runnable onClick)
  {
    return new Action.Builder()
        .setIcon(getIcon(icon))
        .setBackgroundColor(color)
        .setOnClickListener(onClick::run)
        .build();
  }

  @NonNull
  private CarIcon getIcon(@DrawableRes int icon)
  {
    return new CarIcon.Builder(IconCompat.createWithResource(mScreen.getCarContext(), icon)).build();
  }

  /** @param startIndex the page of the row, negative for the Search rows. */
  private boolean isActionAllowed(int startIndex, @NonNull BooleanSupplier isCurrent)
  {
    return isCurrent.getAsBoolean() && isOnTop(mScreen) && mScreen instanceof MapsViewerScreen
 && ((MapsViewerScreen) mScreen).isActive(mType) && (startIndex < 0 || isShown(startIndex));
  }

  private boolean isShown(int startIndex)
  {
    return isOnTop(mScreen) && mScreen instanceof MapsViewerScreen && ((MapsViewerScreen) mScreen).isActive(mType)
 && mStartIndex == startIndex;
  }

  private static boolean isOnTop(@NonNull Screen screen)
  {
    return screen.getScreenManager().getTop() == screen;
  }

  /** The maps are selected on tap, the statuses may have changed since the rows were built. */
  private void download(@NonNull String root, boolean myMapsMode, @NonNull Predicate<CountryItem> filter)
  {
    if (!isOnTop(mScreen))
      return;
    final String[] maps =
        RoutingController.get().isNavigating() ? new String[0] : collectLeaves(root, myMapsMode, filter);
    if (maps.length == 0)
    {
      mScreen.invalidate();
      return;
    }
    mScreen.getScreenManager().push(new DownloadMapsScreenBuilder(mScreen.getCarContext(), mOrganicMapsContext)
                                        .setDownloaderType(DownloadMapsScreenBuilder.DownloaderType.Viewer)
                                        .setMissingMaps(maps)
                                        .build());
  }

  private void delete(@NonNull String root)
  {
    if (!isOnTop(mScreen))
      return;
    final String[] maps =
        RoutingController.get().isNavigating() ? new String[0] : collectLeaves(root, true, MapsViewer::isDeletable);
    if (maps.length == 0)
    {
      mScreen.invalidate();
      return;
    }
    mScreen.getScreenManager().push(new DeleteMapsScreen(mScreen.getCarContext(), mOrganicMapsContext, root, maps));
  }
}
