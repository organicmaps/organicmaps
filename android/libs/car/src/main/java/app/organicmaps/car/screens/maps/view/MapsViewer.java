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
import androidx.car.app.model.SectionedItemList;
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

  // Hosts may allow huge lists, which are slow to build and to scroll.
  private static final int MAX_ROWS = 100;
  // The parent folder, previous page and next page rows.
  private static final int MAX_CONTROLS = 3;
  // The controls are repeated below a page only if it keeps this many maps.
  private static final int MIN_PAGE_SIZE_WITH_REPEATED_CONTROLS = 4;

  @NonNull
  private final Screen mScreen;
  @NonNull
  private final OrganicMaps mOrganicMapsContext;
  @NonNull
  private final Type mType;
  private final int mMaxRows;
  @NonNull
  private final ArrayDeque<Folder> mFolders = new ArrayDeque<>();

  /** @param screen shows the lists and handles their actions while it is on top. */
  MapsViewer(@NonNull Screen screen, @NonNull OrganicMaps organicMapsContext, @NonNull Type type, int maxRows)
  {
    mScreen = screen;
    mOrganicMapsContext = organicMapsContext;
    mType = type;
    mMaxRows = maxRows;
    mFolders.push(
        new Folder(CountryItem.getRootId(), screen.getCarContext().getString(R.string.downloader_status_maps)));
  }

  static int getMaxRows(@NonNull CarContext carContext)
  {
    final ConstraintManager constraints = carContext.getCarService(ConstraintManager.class);
    return Math.min(MAX_ROWS, constraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST));
  }

  @NonNull
  ListTemplate buildTemplate()
  {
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
        emptyList.setNoItemsMessage(mScreen.getCarContext().getString(mType.emptyMessage));
      return builder.setSingleList(emptyList.build()).build();
    }

    final Folder folder = mFolders.getFirst();
    while (folder.startIndex >= items.size() && !folder.previousStarts.isEmpty())
      folder.startIndex = folder.previousStarts.pop();

    final boolean isNavigating = RoutingController.get().isNavigating();
    final boolean hasBack = mFolders.size() > 1;
    final boolean hasPrev = folder.startIndex > 0;
    final int fixedControls = (hasBack ? 1 : 0) + (hasPrev ? 1 : 0);
    final boolean isPaginated = hasPrev || items.size() > mMaxRows - fixedControls;
    // The controls of a paginated list are repeated below it when the page stays long enough.
    final int copies = isPaginated && mMaxRows >= 2 * MAX_CONTROLS + MIN_PAGE_SIZE_WITH_REPEATED_CONTROLS ? 2 : 1;
    final int available = mMaxRows - copies * fixedControls;
    final boolean hasNext = isPaginated && items.size() - folder.startIndex > available;
    // Hosts allow at least 6 rows, so a page always keeps some maps.
    final int endIndex = hasNext ? folder.startIndex + Math.max(1, available - copies) : items.size();

    final SectionedItemList controls =
        hasBack || isPaginated ? createControls(folder, hasBack, hasPrev, hasNext, endIndex) : null;
    if (controls != null)
      builder.addSectionedList(controls);
    addMapSections(builder, folder, items.subList(folder.startIndex, endIndex), isNavigating);
    if (controls != null && copies == 2)
      builder.addSectionedList(controls);

    if (!isNavigating)
      addFabs(builder, folder.id);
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
    mScreen.invalidate();
    return true;
  }

  /**
   * Search rows can't have actions, the downloaded maps are deleted from their folders.
   * @param search opens the found maps, a found folder is opened in the viewer and closes the search.
   */
  @NonNull
  Row createSearchRow(@NonNull Screen search, @NonNull CountryItem item, @Nullable String details, boolean isNavigating)
  {
    return createRowBuilder(search, item, details, isNavigating, () -> {
             if (!isOnTop(search))
               return;
             openFolder(item);
             search.finish();
           }).build();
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
    // A folder status reflects its most important map, an outdated map may hide behind a downloading one.
    if (mType == Type.Updatable)
      items.removeIf(item -> !hasLeaves(item, true, MapsViewer::isUpdatable));
    items.sort(CountryItem::compareTo);
    return items;
  }

  /** Splits the page into the near me maps and the maps of the folder. */
  private void addMapSections(@NonNull ListTemplate.Builder builder, @NonNull Folder folder,
                              @NonNull List<CountryItem> page, boolean isNavigating)
  {
    final ItemList.Builder nearMe = new ItemList.Builder();
    final ItemList.Builder maps = new ItemList.Builder();
    boolean hasNearMe = false;
    boolean hasMaps = false;
    for (final CountryItem item : page)
    {
      if (item.category == CountryItem.CATEGORY_NEAR_ME)
      {
        nearMe.addItem(createRow(folder, item, isNavigating));
        hasNearMe = true;
      }
      else
      {
        maps.addItem(createRow(folder, item, isNavigating));
        hasMaps = true;
      }
    }
    if (hasNearMe)
      builder.addSectionedList(SectionedItemList.create(
          nearMe.build(), mScreen.getCarContext().getString(R.string.downloader_near_me_subtitle)));
    if (hasMaps)
      builder.addSectionedList(SectionedItemList.create(maps.build(), folder.name));
  }

  @NonNull
  private SectionedItemList createControls(@NonNull Folder folder, boolean hasBack, boolean hasPrev, boolean hasNext,
                                           int endIndex)
  {
    final CarContext context = mScreen.getCarContext();
    final int startIndex = folder.startIndex;
    final ItemList.Builder builder = new ItemList.Builder();
    // The folder back is titled with the parent name to differ from the previous page.
    if (hasBack)
      builder.addItem(createControlRow(getParentFolder().name, CarIcon.BACK, () -> {
        if (isShown(folder, startIndex))
        {
          mFolders.pop();
          mScreen.invalidate();
        }
      }));
    if (hasPrev)
      builder.addItem(createControlRow(context.getString(R.string.back), getIcon(R.drawable.ic_arrow_up), () -> {
        if (isShown(folder, startIndex))
          navigateBack();
      }));
    if (hasNext)
      builder.addItem(
          createControlRow(context.getString(R.string.next_button), getIcon(R.drawable.ic_arrow_down), () -> {
            if (!isShown(folder, startIndex))
              return;
            folder.previousStarts.push(startIndex);
            folder.startIndex = endIndex;
            mScreen.invalidate();
          }));
    return SectionedItemList.create(builder.build(), context.getString(R.string.controls));
  }

  @NonNull
  private Folder getParentFolder()
  {
    final Iterator<Folder> folders = mFolders.iterator();
    folders.next();
    return folders.next();
  }

  @NonNull
  private static Row createControlRow(@NonNull String title, @NonNull CarIcon icon, @NonNull Runnable onClick)
  {
    return new Row.Builder().setTitle(title).setImage(icon).setOnClickListener(onClick::run).build();
  }

  @NonNull
  private Row createRow(@NonNull Folder folder, @NonNull CountryItem item, boolean isNavigating)
  {
    final int startIndex = folder.startIndex;
    final Row.Builder builder =
        createRowBuilder(mScreen, item, item.isExpandable() ? null : item.description, isNavigating, () -> {
          if (isShown(folder, startIndex))
            openFolder(item);
        });
    // A group with a single map is not present itself.
    if (!isNavigating && !item.isExpandable() && mType != Type.Updatable
        && hasLeaves(item, true, MapsViewer::isDeletable))
      builder.addAction(createAction(R.drawable.ic_delete, CarColor.RED, () -> delete(item.id)));
    return builder.build();
  }

  /** @param owner shows the row and handles its actions. */
  @NonNull
  private Row.Builder createRowBuilder(@NonNull Screen owner, @NonNull CountryItem item, @Nullable String details,
                                       boolean isNavigating, @NonNull Runnable openFolder)
  {
    final CarContext context = mScreen.getCarContext();
    final Row.Builder builder = new Row.Builder().setTitle(item.name).setImage(getIcon(selectIcon(item)));
    if (!TextUtils.isEmpty(details))
      builder.addText(details);
    if (item.isExpandable())
    {
      builder.addText(context.getString(R.string.downloader_status_maps) + ": "
                      + context.getString(R.string.downloader_of, item.childCount, item.totalChildCount));
      builder.setBrowsable(true);
      builder.setOnClickListener(openFolder::run);
      return builder;
    }

    final String size = StringUtils.getFileSizeString(context, item.getDisplaySize(mType != Type.All));
    builder.addText(DownloaderHelpers.isInProgress(item.status) ? context.getString(R.string.downloading) + " " + size
                                                                : size);
    if (!isNavigating && DownloaderHelpers.isDownloadable(item.status))
      builder.setOnClickListener(
          () -> download(owner, item.id, false, it -> DownloaderHelpers.isDownloadable(it.status)));
    return builder;
  }

  private void addFabs(@NonNull ListTemplate.Builder builder, @NonNull String folderId)
  {
    if (mType == Type.Updatable)
    {
      if (hasLeaves(folderId, true, MapsViewer::isUpdatable))
        builder.addAction(createAction(R.drawable.ic_downloader_update, CarColor.BLUE,
                                       () -> download(mScreen, folderId, true, MapsViewer::isUpdatable)));
      return;
    }

    // Bulk actions on the whole world are too destructive or too large.
    if (CountryItem.isRoot(folderId))
    {
      if (mType == Type.All)
        builder.addAction(createAction(R.drawable.ic_search, CarColor.BLUE, this::openSearch));
      return;
    }
    if (mType == Type.All && hasLeaves(folderId, false, it -> DownloaderHelpers.isDownloadable(it.status)))
      builder.addAction(
          createAction(R.drawable.ic_download, CarColor.BLUE,
                       () -> download(mScreen, folderId, false, it -> DownloaderHelpers.isDownloadable(it.status))));
    if (hasLeaves(folderId, true, MapsViewer::isDeletable))
      builder.addAction(createAction(R.drawable.ic_delete, CarColor.RED, () -> delete(folderId)));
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

  /** A failed update keeps the old map, a failed new download is retried from all maps. */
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

  /** Repeated taps reach the rows of the previous template, only the first one pushes a screen. */
  private static boolean isOnTop(@NonNull Screen screen)
  {
    return screen.getScreenManager().getTop() == screen;
  }

  /** The controls and rows of the previous template must not navigate from another folder or page. */
  private boolean isShown(@NonNull Folder folder, int startIndex)
  {
    return isOnTop(mScreen) && mFolders.getFirst() == folder && folder.startIndex == startIndex;
  }

  private void openFolder(@NonNull CountryItem item)
  {
    mFolders.push(new Folder(item.id, item.name));
    mScreen.invalidate();
  }

  private void openSearch()
  {
    if (isOnTop(mScreen))
      mScreen.getScreenManager().push(
          new MapsSearchScreen(mScreen.getCarContext(), mOrganicMapsContext, this, mMaxRows));
  }

  /** The maps are selected on tap, the statuses may have changed since the rows were built. */
  private void download(@NonNull Screen owner, @NonNull String root, boolean myMapsMode,
                        @NonNull Predicate<CountryItem> filter)
  {
    if (!isOnTop(owner))
      return;
    final String[] maps =
        RoutingController.get().isNavigating() ? new String[0] : collectLeaves(root, myMapsMode, filter);
    if (maps.length == 0)
    {
      owner.invalidate();
      return;
    }
    owner.getScreenManager().push(new DownloadMapsScreenBuilder(owner.getCarContext(), mOrganicMapsContext)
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
