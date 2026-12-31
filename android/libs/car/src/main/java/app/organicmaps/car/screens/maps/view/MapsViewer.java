package app.organicmaps.car.screens.maps.view;

import android.location.Location;
import android.text.TextUtils;
import androidx.annotation.DrawableRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.StringRes;
import androidx.annotation.VisibleForTesting;
import androidx.car.app.CarContext;
import androidx.car.app.ScreenManager;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarColor;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.model.Row;
import androidx.car.app.model.SectionedItemList;
import androidx.car.app.model.Template;
import androidx.core.graphics.drawable.IconCompat;
import app.organicmaps.car.R;
import app.organicmaps.car.screens.maps.DeleteMapsScreen;
import app.organicmaps.car.screens.maps.download.DownloadMapsScreen;
import app.organicmaps.car.screens.maps.download.DownloadMapsScreenBuilder;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.StringUtils;
import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Iterator;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;
import java.util.function.Predicate;

/** Browses the maps tree of one {@link Type} as a paginated list with folder navigation. */
final class MapsViewer
{
  enum Type
  {
    All("all_maps", R.string.all_maps, R.drawable.ic_downloader_maps, 0),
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

  private static final class Folder
  {
    @NonNull
    final String id;
    @NonNull
    final String name;
    int startIndex = 0;
    @NonNull
    final ArrayDeque<Integer> previousStarts = new ArrayDeque<>();

    Folder(@NonNull String id, @NonNull String name)
    {
      this.id = id;
      this.name = name;
    }
  }

  @NonNull
  private final CarContext mCarContext;
  @NonNull
  private final OrganicMaps mOrganicMapsContext;
  @NonNull
  private final Type mType;
  private final int mMaxRows;
  @NonNull
  private final Runnable mInvalidate;
  @NonNull
  private final ArrayDeque<Folder> mFolders = new ArrayDeque<>();

  MapsViewer(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext, @NonNull Type type, int maxRows,
             @NonNull Runnable invalidate)
  {
    mCarContext = carContext;
    mOrganicMapsContext = organicMapsContext;
    mType = type;
    mMaxRows = maxRows;
    mInvalidate = invalidate;
    mFolders.push(new Folder(CountryItem.getRootId(), carContext.getString(R.string.downloader_status_maps)));
  }

  @NonNull
  Template buildTemplate()
  {
    final boolean isNavigating = RoutingController.get().isNavigating();
    List<CountryItem> items = loadItems(mFolders.getFirst().id);
    // The last map of a folder may have been deleted or updated elsewhere.
    while (items.isEmpty() && mFolders.size() > 1)
    {
      mFolders.pop();
      items = loadItems(mFolders.getFirst().id);
    }

    final ListTemplate.Builder builder = new ListTemplate.Builder();
    if (items.isEmpty())
    {
      final ItemList.Builder emptyList = new ItemList.Builder();
      if (mType.emptyMessage != 0)
        emptyList.setNoItemsMessage(mCarContext.getString(mType.emptyMessage));
      return builder.setSingleList(emptyList.build()).build();
    }

    final Folder folder = mFolders.getFirst();
    while (folder.startIndex >= items.size() && !folder.previousStarts.isEmpty())
      folder.startIndex = folder.previousStarts.pop();

    final boolean hasBack = mFolders.size() > 1;
    final boolean hasPrev = folder.startIndex > 0;
    final boolean isPaginated = hasPrev || items.size() > mMaxRows - (hasBack ? 1 : 0);
    // The controls of a paginated list are repeated below it, the next row is reserved within the available rows.
    final int available = mMaxRows - 2 * ((hasBack ? 1 : 0) + (hasPrev ? 1 : 0));
    final boolean hasNext = isPaginated && items.size() - folder.startIndex > available;
    final int endIndex = hasNext ? folder.startIndex + Math.max(1, available - 2) : items.size();

    final SectionedItemList controls =
        hasBack || isPaginated ? createControls(hasBack, hasPrev, hasNext, endIndex) : null;
    if (controls != null)
      builder.addSectionedList(controls);
    addMapSections(builder, items.subList(folder.startIndex, endIndex), folder.name, isNavigating);
    if (isPaginated)
      builder.addSectionedList(controls);

    if (!isNavigating)
      addFabs(builder);
    return builder.build();
  }

  /** @return {@code false} when already at the first page of the top folder. */
  boolean navigateBack()
  {
    final Folder folder = mFolders.getFirst();
    if (!folder.previousStarts.isEmpty())
      folder.startIndex = folder.previousStarts.pop();
    else if (mFolders.size() > 1)
      mFolders.pop();
    else
      return false;
    mInvalidate.run();
    return true;
  }

  @NonNull
  private List<CountryItem> loadItems(@NonNull String root)
  {
    final List<CountryItem> items = new ArrayList<>();
    // Maps near the current location that are not downloaded yet are listed first, like in the phone downloader.
    final Location location = mType == Type.All && CountryItem.isRoot(root)
                                ? mOrganicMapsContext.getLocationHelper().getSavedLocation()
                                : null;
    final boolean hasLocation = location != null;
    MapManager.nativeListItems(root, hasLocation ? location.getLatitude() : 0,
                               hasLocation ? location.getLongitude() : 0, hasLocation, mType != Type.All, items);
    if (mType == Type.Updatable)
      items.removeIf(item -> !isUpdatable(item.status));
    items.sort(CountryItem::compareTo);
    return items;
  }

  /** Splits the page into the near me maps and the maps of the folder. */
  private void addMapSections(@NonNull ListTemplate.Builder builder, @NonNull List<CountryItem> page,
                              @NonNull String folderName, boolean isNavigating)
  {
    final ItemList.Builder nearMe = new ItemList.Builder();
    final ItemList.Builder maps = new ItemList.Builder();
    boolean hasNearMe = false;
    boolean hasMaps = false;
    for (final CountryItem item : page)
    {
      if (item.category == CountryItem.CATEGORY_NEAR_ME)
      {
        nearMe.addItem(createRow(item, isNavigating));
        hasNearMe = true;
      }
      else
      {
        maps.addItem(createRow(item, isNavigating));
        hasMaps = true;
      }
    }
    if (hasNearMe)
      builder.addSectionedList(
          SectionedItemList.create(nearMe.build(), mCarContext.getString(R.string.downloader_near_me_subtitle)));
    if (hasMaps)
      builder.addSectionedList(SectionedItemList.create(maps.build(), folderName));
  }

  @NonNull
  private SectionedItemList createControls(boolean hasBack, boolean hasPrev, boolean hasNext, int endIndex)
  {
    final ItemList.Builder builder = new ItemList.Builder();
    // The folder back is titled with the parent name to differ from the previous page.
    if (hasBack)
      builder.addItem(createControlRow(getParentFolder().name, CarIcon.BACK, () -> {
        mFolders.pop();
        mInvalidate.run();
      }));
    if (hasPrev)
      builder.addItem(
          createControlRow(mCarContext.getString(R.string.back), getIcon(R.drawable.ic_arrow_up), this::navigateBack));
    if (hasNext)
    {
      final Folder folder = mFolders.getFirst();
      builder.addItem(
          createControlRow(mCarContext.getString(R.string.next_button), getIcon(R.drawable.ic_arrow_down), () -> {
            folder.previousStarts.push(folder.startIndex);
            folder.startIndex = endIndex;
            mInvalidate.run();
          }));
    }
    return SectionedItemList.create(builder.build(), mCarContext.getString(R.string.controls));
  }

  @NonNull
  private Folder getParentFolder()
  {
    final Iterator<Folder> folders = mFolders.iterator();
    folders.next();
    return folders.next();
  }

  @NonNull
  private Row createControlRow(@NonNull String title, @NonNull CarIcon icon, @NonNull Runnable onClick)
  {
    return new Row.Builder().setTitle(title).setImage(icon).setOnClickListener(onClick::run).build();
  }

  @NonNull
  private Row createRow(@NonNull CountryItem item, boolean isNavigating)
  {
    final Row.Builder builder =
        createRowBuilder(item, item.isExpandable() ? null : item.description, isNavigating, () -> openFolder(item));
    if (!isNavigating && !item.isExpandable() && mType != Type.Updatable && isDeletable(item))
      builder.addAction(createDeleteAction(() -> delete(collectLeaves(item.id, true, MapsViewer::isDeletable))));
    return builder.build();
  }

  /**
   * Search rows can't have actions, the downloaded maps are deleted from their folders.
   * @param onOpenFolder called after a found folder is opened in the viewer.
   */
  @NonNull
  Row createSearchRow(@NonNull CountryItem item, @Nullable String details, boolean isNavigating,
                      @NonNull Runnable onOpenFolder)
  {
    return createRowBuilder(item, details, isNavigating, () -> {
             openFolder(item);
             onOpenFolder.run();
           }).build();
  }

  @NonNull
  private Row.Builder createRowBuilder(@NonNull CountryItem item, @Nullable String details, boolean isNavigating,
                                       @NonNull Runnable openFolder)
  {
    final Row.Builder builder = new Row.Builder().setTitle(item.name).setImage(getIcon(selectIcon(item)));
    if (!TextUtils.isEmpty(details))
      builder.addText(details);
    if (item.isExpandable())
    {
      builder.addText(mCarContext.getString(R.string.downloader_status_maps) + ": "
                      + mCarContext.getString(R.string.downloader_of, item.childCount, item.totalChildCount));
      builder.setBrowsable(true);
      builder.setOnClickListener(openFolder::run);
      return builder;
    }

    final String size = StringUtils.getFileSizeString(mCarContext, item.getDisplaySize(mType != Type.All));
    builder.addText(isInProgress(item.status) ? mCarContext.getString(R.string.downloading) + " " + size : size);
    if (!isNavigating && isDownloadable(item.status))
      builder.setOnClickListener(() -> download(collectLeaves(item.id, false, it -> isDownloadable(it.status))));
    return builder;
  }

  private void openFolder(@NonNull CountryItem item)
  {
    mFolders.push(new Folder(item.id, item.name));
    mInvalidate.run();
  }

  private void addFabs(@NonNull ListTemplate.Builder builder)
  {
    final String folderId = mFolders.getFirst().id;
    if (mType == Type.Updatable)
    {
      final String[] updatable = collectLeaves(folderId, true, item -> isUpdatable(item.status));
      if (updatable.length > 0)
        builder.addAction(createFab(R.drawable.ic_downloader_update, CarColor.BLUE, () -> download(updatable)));
      return;
    }

    // Bulk actions on the whole world are too destructive or too large.
    if (mFolders.size() == 1)
    {
      if (mType == Type.All)
        builder.addAction(createFab(R.drawable.ic_search, CarColor.BLUE, this::openSearch));
      return;
    }
    if (mType == Type.All)
    {
      final String[] downloadable = collectLeaves(folderId, false, item -> isDownloadable(item.status));
      if (downloadable.length > 0)
        builder.addAction(createFab(R.drawable.ic_download, CarColor.BLUE, () -> download(downloadable)));
    }
    final String[] deletable = collectLeaves(folderId, true, MapsViewer::isDeletable);
    if (deletable.length > 0)
      builder.addAction(createFab(R.drawable.ic_delete, CarColor.RED, () -> delete(deletable)));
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

  @VisibleForTesting
  static boolean isUpdatable(int status)
  {
    return status == CountryItem.STATUS_UPDATABLE || status == CountryItem.STATUS_FAILED;
  }

  @VisibleForTesting
  static boolean isDownloadable(int status)
  {
    return status == CountryItem.STATUS_DOWNLOADABLE || isUpdatable(status);
  }

  private static boolean isInProgress(int status)
  {
    return status == CountryItem.STATUS_PROGRESS || status == CountryItem.STATUS_ENQUEUED
 || status == CountryItem.STATUS_APPLYING;
  }

  private static boolean isDeletable(@NonNull CountryItem item)
  {
    return item.present && !item.id.startsWith("World");
  }

  @DrawableRes
  @VisibleForTesting
  static int selectIcon(@NonNull CountryItem item)
  {
    if (item.isExpandable())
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

  @NonNull
  private Action createFab(@DrawableRes int icon, @NonNull CarColor color, @NonNull Runnable onClick)
  {
    return new Action.Builder()
        .setIcon(getIcon(icon))
        .setBackgroundColor(color)
        .setOnClickListener(onClick::run)
        .build();
  }

  @NonNull
  private Action createDeleteAction(@NonNull Runnable onClick)
  {
    return new Action.Builder()
        .setIcon(getIcon(R.drawable.ic_delete))
        .setBackgroundColor(CarColor.RED)
        .setOnClickListener(onClick::run)
        .build();
  }

  @NonNull
  private CarIcon getIcon(@DrawableRes int icon)
  {
    return new CarIcon.Builder(IconCompat.createWithResource(mCarContext, icon)).build();
  }

  private void download(@NonNull String[] mapIds)
  {
    final ScreenManager screenManager = mCarContext.getCarService(ScreenManager.class);
    if (DownloadMapsScreen.MARKER.equals(screenManager.getTop().getMarker()))
      return;
    // Rows are built for the previous template, the state may have changed since then.
    if (mapIds.length == 0 || RoutingController.get().isNavigating())
    {
      mInvalidate.run();
      return;
    }
    screenManager.push(new DownloadMapsScreenBuilder(mCarContext, mOrganicMapsContext)
                           .setDownloaderType(DownloadMapsScreenBuilder.DownloaderType.Viewer)
                           .setMissingMaps(mapIds)
                           .build());
  }

  private void openSearch()
  {
    final ScreenManager screenManager = mCarContext.getCarService(ScreenManager.class);
    if (MapsSearchScreen.MARKER.equals(screenManager.getTop().getMarker()))
      return;
    screenManager.push(new MapsSearchScreen(mCarContext, mOrganicMapsContext, this, mMaxRows));
  }

  private void delete(@NonNull String[] mapIds)
  {
    final ScreenManager screenManager = mCarContext.getCarService(ScreenManager.class);
    if (DeleteMapsScreen.MARKER.equals(screenManager.getTop().getMarker()))
      return;
    if (mapIds.length == 0 || RoutingController.get().isNavigating())
    {
      mInvalidate.run();
      return;
    }
    screenManager.push(new DeleteMapsScreen(mCarContext, mOrganicMapsContext, mapIds));
  }
}
