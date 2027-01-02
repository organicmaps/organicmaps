package app.organicmaps.car.screens.maps.view;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertNotSame;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.when;

import android.content.Context;
import android.location.Location;
import android.os.Parcel;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.AppManager;
import androidx.car.app.HandshakeInfo;
import androidx.car.app.OnDoneCallback;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarText;
import androidx.car.app.model.Item;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Row;
import androidx.car.app.model.SearchTemplate;
import androidx.car.app.model.TabTemplate;
import androidx.car.app.model.Template;
import androidx.car.app.serialization.Bundler;
import androidx.car.app.serialization.BundlerException;
import androidx.car.app.testing.TestCarContext;
import androidx.car.app.versioning.CarAppApiLevels;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.R;
import app.organicmaps.car.screens.maps.DeleteMapsScreen;
import app.organicmaps.car.screens.maps.FakeStorage;
import app.organicmaps.car.screens.maps.download.DownloadMapsScreen;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.search.MapSearchListener;
import app.organicmaps.sdk.search.SearchEngine;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.sdk.util.log.Logger;
import java.util.ArrayList;
import java.util.List;
import java.util.Objects;
import java.util.Set;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(shadows = {MapsViewerScreenTest.Sdk.class, MapsViewerScreenTest.MapSearch.class, FakeStorage.class})
public class MapsViewerScreenTest
{
  private final RoutingController mRouting = mock(RoutingController.class);
  private final ConstraintManager mConstraints = mock(ConstraintManager.class);
  private final AppManager mAppManager = mock(AppManager.class);
  private final LocationHelper mLocation = mock(LocationHelper.class);
  private final OrganicMaps mOrganicMaps = mock(OrganicMaps.class);
  private final List<MockedStatic<?>> mStatics = new ArrayList<>();
  private TestCarContext mContext;
  private ScreenManager mScreens;
  private Screen mRoot;
  private String mNext;
  private String mBack;

  @Before
  public void setUp()
  {
    FakeStorage.reset();
    MapSearch.queries.clear();
    final MockedStatic<RoutingController> controller = mockStatic(RoutingController.class);
    controller.when(RoutingController::get).thenReturn(mRouting);
    mStatics.add(controller);
    mStatics.add(mockStatic(Logger.class));
    when(mOrganicMaps.getLocationHelper()).thenReturn(mLocation);
    FakeStorage.add("France", FakeStorage.ROOT, CountryItem.STATUS_DONE, false);
    FakeStorage.add("France_Lyon", "France", CountryItem.STATUS_DOWNLOADABLE, false);
    FakeStorage.add("France_Paris", "France", CountryItem.STATUS_DONE, true);
    FakeStorage.add("Germany", FakeStorage.ROOT, CountryItem.STATUS_UPDATABLE, true);
    FakeStorage.add("Italy", FakeStorage.ROOT, CountryItem.STATUS_DOWNLOADABLE, false);
    FakeStorage.add("World", FakeStorage.ROOT, CountryItem.STATUS_DONE, true);

    mContext = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    mContext.updateHandshakeInfo(new HandshakeInfo("test", CarAppApiLevels.LEVEL_8));
    mContext.overrideCarService(AppManager.class, mAppManager);
    mContext.overrideCarService(ConstraintManager.class, mConstraints);
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(20);
    mContext.getLifecycleOwner().mRegistry.setCurrentState(Lifecycle.State.RESUMED);
    mScreens = mContext.getCarService(ScreenManager.class);
    mRoot = screen();
    mScreens.push(mRoot);
    app.organicmaps.sdk.downloader.MapManager.setAutoDownloadLocked(false);
    mNext = mContext.getString(R.string.next_button);
    mBack = mContext.getString(R.string.back);
  }

  @NonNull
  private static List<Row> listRows(@NonNull ListTemplate list)
  {
    return rows(Objects.requireNonNull(list.getSingleList()));
  }

  @After
  public void tearDown()
  {
    for (final MockedStatic<?> mocked : mStatics)
      mocked.close();
    app.organicmaps.sdk.downloader.MapManager.setAutoDownloadLocked(false);
  }

  @Test
  public void nearMeIsASearchWithNearbyMapsSuggested()
  {
    final MapsViewerScreen viewer = openViewer();
    SearchTemplate template = searchTab(viewer);
    assertNull("Nothing to suggest without a location", template.getItemList());
    assertFalse("The keyboard would hide the suggestions", template.isShowKeyboardByDefault());
    assertEquals(mContext.getString(R.string.downloader_search_field_hint), template.getSearchHint());
    assertNull("Tab contents have no header", template.getHeaderAction());

    FakeStorage.nearMe.add("Italy");
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    template = searchTab(viewer);
    assertFalse(template.isLoading());
    assertEquals("The full catalog is not suggested", List.of("Italy"), titles(rows(template)));
    click(row(rows(template), "Italy"));
    assertConfirmation("Italy\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void nearbyMapsAreSuggestedUntilAQueryIsTyped()
  {
    FakeStorage.nearMe.add("Italy");
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    final MapsViewerScreen viewer = openViewer();
    final MapsSearch search = viewer.getSearch();
    search.onSearchTextChanged("Lyon");
    assertTrue(searchTab(viewer).isLoading());
    results(MapSearch.timestamp, new MapSearchListener.Result("France_Lyon", "Lyon"));
    assertEquals(List.of("France_Lyon"), titles(rows(searchTab(viewer))));

    search.onSearchTextChanged("");
    assertEquals(List.of("Italy"), titles(rows(searchTab(viewer))));
  }

  @Test
  public void worldMapsCannotBeDeleted()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    final ListTemplate list = content(viewer);
    assertTrue(row(list, "World").getActions().isEmpty());
    assertEquals("Delete and Update", 2, row(list, "Germany").getActions().size());
  }

  @Test
  public void myMapsShowOnlyDownloadedMaps()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    final ListTemplate list = content(viewer);
    assertEquals(List.of("France", "France_Paris", "Germany", "World"), titles(rows(list.getSingleList())));
    assertTrue("Nothing to search", list.getActions().isEmpty());

    final Row france = row(list, "France");
    assertNull("A country row is not a folder link", france.getOnClickDelegate());
    assertEquals("A country row deletes or downloads all its maps", 2, france.getActions().size());
  }

  @Test
  public void myMapsCountryDownloadsItsRemainingMaps()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    final Row france = row(content(viewer), "France");
    assertEquals(R.drawable.ic_delete, actionIcon(france, 0));
    assertEquals(R.drawable.ic_download, actionIcon(france, 1));
    click(france.getActions().get(1));
    assertConfirmation("France_Lyon\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void updateHasPriorityOverDownloadAll()
  {
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_UPDATABLE, true);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    final Row france = row(content(viewer), "France");
    assertEquals(2, france.getActions().size());
    assertEquals(R.drawable.ic_downloader_update, actionIcon(france, 1));
    click(france.getActions().get(1));
    assertConfirmation("France_Nice\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void myMapsMapIsUpdatedFromItsRow()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    click(row(content(viewer), "Germany").getActions().get(1));
    assertConfirmation("Germany\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void olderHostsShowOnlyDeleteNextToOtherActions()
  {
    mContext.updateHandshakeInfo(new HandshakeInfo("test", CarAppApiLevels.LEVEL_7));
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    ListTemplate list = content(viewer);
    assertEquals(1, row(list, "France").getActions().size());
    assertEquals(1, row(list, "Germany").getActions().size());
    click(row(list, "Germany").getActions().get(0));
    assertEquals(DeleteMapsScreen.MARKER, mScreens.getTop().getMarker());
    mScreens.pop();

    selectTab(viewer, MapsViewer.Type.Updatable);
    list = content(viewer);
    assertEquals("A single Update fits", 1, row(list, "Germany").getActions().size());
  }

  @Test
  public void myMapsWithoutDownloadsShowAMessage()
  {
    FakeStorage.setStatus("France_Paris", CountryItem.STATUS_DOWNLOADABLE, false);
    FakeStorage.setStatus("Germany", CountryItem.STATUS_DOWNLOADABLE, false);
    FakeStorage.setStatus("World", CountryItem.STATUS_DOWNLOADABLE, false);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    final ListTemplate list = content(viewer);
    assertTrue(rows(list.getSingleList()).isEmpty());
    assertEquals(mContext.getString(R.string.downloader_no_downloaded_maps_title),
                 text(list.getSingleList().getNoItemsMessage()));
  }

  @Test
  public void updatesListOnlyOutdatedMaps()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Updatable);
    final ListTemplate list = content(viewer);
    assertEquals(List.of("Germany"), titles(rows(list.getSingleList())));
    final Row germany = row(list, "Germany");
    assertEquals("Outdated maps are deleted from other tabs", 1, germany.getActions().size());
    click(germany.getActions().get(0));
    assertConfirmation("Germany\n" + size(FakeStorage.MAP_SIZE));
    mScreens.pop();
    assertEquals("Update all", 1, list.getActions().size());

    click(list.getActions().get(0));
    assertConfirmation("Germany\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void flatListFindsOutdatedMapsWithinCountries()
  {
    // A country's summary status may hide an outdated child map.
    FakeStorage.setStatus("France_Lyon", CountryItem.STATUS_PROGRESS, false);
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_FAILED, true);
    FakeStorage.add("France_Metz", "France", CountryItem.STATUS_FAILED, false);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Updatable);
    ListTemplate list = content(viewer);
    assertEquals("The country bulk row precedes matching map files", List.of("France", "France_Nice", "Germany"),
                 titles(rows(list.getSingleList())));

    click(row(list, "France"));
    assertConfirmation("France_Nice\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void flatListIncludesRegionBulkRows()
  {
    FakeStorage.add("France_Region", "France", CountryItem.STATUS_DONE, false);
    FakeStorage.add("France_Region_Map", "France_Region", CountryItem.STATUS_UPDATABLE, true);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Updatable);
    final ListTemplate list = content(viewer);
    assertEquals(List.of("France", "France_Region", "France_Region_Map", "Germany"),
                 titles(rows(list.getSingleList())));

    click(row(list, "France_Region"));
    assertConfirmation("France_Region_Map\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void upToDateMapsShowAMessage()
  {
    FakeStorage.setStatus("Germany", CountryItem.STATUS_DONE, true);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Updatable);
    final ListTemplate list = content(viewer);
    assertEquals(mContext.getString(R.string.up_to_date), text(list.getSingleList().getNoItemsMessage()));
    assertTrue(list.getActions().isEmpty());
  }

  @Test
  public void removedMapsDisappearFromTheFlatList()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    assertEquals(List.of("France", "France_Paris", "Germany", "World"), titles(rows(content(viewer).getSingleList())));

    FakeStorage.setStatus("France_Paris", CountryItem.STATUS_DOWNLOADABLE, false);
    final ListTemplate list = content(viewer);
    assertEquals(List.of("Germany", "World"), titles(rows(list.getSingleList())));
  }

  @Test
  public void mapsCannotBeChangedWhileNavigating()
  {
    when(mRouting.isNavigating()).thenReturn(true);
    final MapsViewerScreen viewer = openViewer();
    FakeStorage.nearMe.add("Italy");
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    final List<Row> suggestions = rows(searchTab(viewer));
    assertEquals(List.of("Italy"), titles(suggestions));
    assertNull(row(suggestions, "Italy").getOnClickDelegate());

    selectTab(viewer, MapsViewer.Type.Mine);
    final ListTemplate list = content(viewer);
    assertTrue(row(list, "France").getActions().isEmpty());
    assertTrue(row(list, "Germany").getActions().isEmpty());
  }

  @Test
  public void downloadingMapIsMarked()
  {
    FakeStorage.setStatus("Italy", CountryItem.STATUS_PROGRESS, false);
    FakeStorage.nearMe.add("Italy");
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    final Row italy = row(rows(searchTab(openViewer())), "Italy");
    final List<CarText> texts = italy.getTexts();
    assertTrue(texts.toString(), text(texts.get(0)).startsWith("Downloading…"));
    assertNull(italy.getOnClickDelegate());
  }

  @Test
  public void downloadOpensTheConfirmation()
  {
    FakeStorage.nearMe.add("Italy");
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    final List<Row> list = rows(searchTab(openViewer()));
    click(row(list, "Italy"));
    final Screen confirmation = assertConfirmation("Italy\n" + size(FakeStorage.MAP_SIZE));
    // A double tap must not open a second confirmation.
    click(row(list, "Italy"));
    assertSame(confirmation, mScreens.getTop());

    final Action download = confirmationActions(confirmation).get(0);
    click(download);
    final Screen downloader = mScreens.getTop();
    assertEquals(DownloadMapsScreen.MARKER, downloader.getMarker());
    click(download);
    assertSame("A double tap must not start a second download", downloader, mScreens.getTop());
    assertEquals(List.of("Italy"), FakeStorage.downloaded);
  }

  @Test
  public void countryUpdateCountsTheSharedTerrainOnce()
  {
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_UPDATABLE, true);
    FakeStorage.add("France_Metz", "France", CountryItem.STATUS_UPDATABLE, true);
    FakeStorage.terrain.put("France_Nice", Set.of("N45E004", "N45E005"));
    FakeStorage.terrain.put("France_Metz", Set.of("N43E007", "N45E005"));
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Updatable);
    click(row(content(viewer), "France"));
    assertConfirmation("Maps (2): " + size(2 * FakeStorage.MAP_SIZE + 3 * FakeStorage.TERRAIN_SIZE));
  }

  @Test
  public void countryActionsUseTheCurrentStatuses()
  {
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_UPDATABLE, true);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Updatable);
    final ListTemplate list = content(viewer);

    FakeStorage.setStatus("France_Nice", CountryItem.STATUS_DONE, true);
    click(row(list, "France"));
    assertSame("Nothing to update anymore", viewer, mScreens.getTop());

    FakeStorage.setStatus("France_Nice", CountryItem.STATUS_UPDATABLE, true);
    click(row(list, "France"));
    assertConfirmation("France_Nice\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void confirmationSkipsTheMapsAlreadyDownloading()
  {
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_UPDATABLE, true);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Updatable);
    click(row(content(viewer), "France"));
    final Screen confirmation = assertConfirmation("France_Nice\n" + size(FakeStorage.MAP_SIZE));

    // The phone completed the update meanwhile.
    FakeStorage.setStatus("France_Nice", CountryItem.STATUS_DONE, true);
    click(confirmationActions(confirmation).get(0));
    assertTrue(FakeStorage.updated.isEmpty());
  }

  @Test
  public void confirmationDoesNotDownloadWhileNavigating()
  {
    FakeStorage.nearMe.add("Italy");
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    final List<Row> list = rows(searchTab(openViewer()));
    click(row(list, "Italy"));
    final Screen confirmation = mScreens.getTop();
    when(mRouting.isNavigating()).thenReturn(true);
    click(confirmationActions(confirmation).get(0));
    assertTrue(FakeStorage.downloaded.isEmpty());
    assertFalse(mScreens.getScreenStack().contains(confirmation));
  }

  @Test
  public void deleteAllDeletesDownloadedMapsOfTheCountry()
  {
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_DONE, true);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    click(row(content(viewer), "France").getActions().get(0));
    final Screen confirmation = mScreens.getTop();
    assertEquals(DeleteMapsScreen.MARKER, confirmation.getMarker());
    final MessageTemplate template = (MessageTemplate) confirmation.onGetTemplate();
    assertEquals("France\nMaps (2)", text(template.getMessage()));

    final Action delete = template.getActions().get(0);
    click(delete);
    click(delete);
    assertEquals(List.of("France_Paris", "France_Nice"), FakeStorage.deleted);
    assertEquals("Downloads are cancelled before the deletion", List.of("France_Paris", "France_Nice"),
                 FakeStorage.cancelled);
    assertSame(viewer, mScreens.getTop());
    assertTrue(app.organicmaps.sdk.downloader.MapManager.isAutoDownloadLocked());
  }

  @Test
  public void staleDeleteActionsCannotMutateMapsAfterCancel()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    click(row(content(viewer), "Germany").getActions().get(0));
    final Screen confirmation = mScreens.getTop();
    final List<Action> actions = confirmationActions(confirmation);

    click(actions.get(1));
    click(actions.get(0));

    assertSame(viewer, mScreens.getTop());
    assertTrue(FakeStorage.cancelled.isEmpty());
    assertTrue(FakeStorage.deleted.isEmpty());
  }

  @Test
  public void deleteRequiresAConfirmationForTheCurrentSelectionAndEditorWarning()
  {
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_DONE, true);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    click(row(content(viewer), "France").getActions().get(0));
    final Screen confirmation = mScreens.getTop();
    final Action delete = confirmationActions(confirmation).get(0);

    FakeStorage.add("France_Bordeaux", "France", CountryItem.STATUS_DONE, true);
    FakeStorage.setStatus("France_Paris", CountryItem.STATUS_PROGRESS, false);
    FakeStorage.setEdited("France_Nice", true);
    click(delete);

    assertTrue(FakeStorage.deleted.isEmpty());
    final MessageTemplate refreshed = (MessageTemplate) confirmation.onGetTemplate();
    assertEquals("France_Nice\n\n" + mContext.getString(R.string.downloader_delete_map_dialog),
                 text(refreshed.getMessage()));

    click(refreshed.getActions().get(0));
    assertEquals("A second explicit confirmation is required after the warning changes", List.of("France_Nice"),
                 FakeStorage.deleted);
    assertEquals("A replacement download is not cancelled", List.of("France_Nice"), FakeStorage.cancelled);
    assertTrue("New maps are not added to the confirmed selection", !FakeStorage.deleted.contains("France_Bordeaux"));
  }

  @Test
  public void deleteIsSkippedWhenNavigationStarts()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    final ListTemplate list = content(viewer);
    click(row(list, "Germany").getActions().get(0));
    final Screen confirmation = mScreens.getTop();
    when(mRouting.isNavigating()).thenReturn(true);
    click(((MessageTemplate) confirmation.onGetTemplate()).getActions().get(0));
    assertTrue(FakeStorage.deleted.isEmpty());
    assertFalse(mScreens.getScreenStack().contains(confirmation));
  }

  @Test
  public void longListsArePaginated()
  {
    for (int i = 0; i < 10; ++i)
      FakeStorage.add("Map" + i, FakeStorage.ROOT, CountryItem.STATUS_DONE, true);
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(10);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    ListTemplate list = content(viewer);
    assertEquals(10, rowCount(list));
    final Row next = row(list, mNext);
    assertEquals(1, titles(rows(list.getSingleList())).stream().filter(mNext::equals).count());
    click(next);
    click(next);
    list = content(viewer);
    assertEquals("A stale Next tap advances only one page", 6, rowCount(list));
    assertFalse(titles(rows(list.getSingleList())).contains(mNext));
    assertTrue(titles(rows(list.getSingleList())).contains(mBack));
    back();
    assertEquals("Back returns to the first page", 10, rowCount(content(viewer)));
  }

  @Test
  public void shortListsDoNotShowPaginationControls()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    final ListTemplate list = content(viewer);
    assertFalse(titles(rows(list.getSingleList())).contains(mNext));
    assertFalse(titles(rows(list.getSingleList())).contains(mBack));
  }

  @Test
  public void pagesFitIntoBinderTransaction() throws BundlerException
  {
    for (int i = 100; i < 250; ++i)
      FakeStorage.add("Map" + i, FakeStorage.ROOT, CountryItem.STATUS_UPDATABLE, true);
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(1000);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    final ListTemplate list = content(viewer);
    assertEquals(30, rowCount(list));
    assertTrue(titles(rows(list.getSingleList())).contains(mNext));
    assertEquals(2, row(list, "Map100").getActions().size());

    final Parcel parcel = Parcel.obtain();
    parcel.writeBundle(Bundler.toBundle(list));
    final int size = parcel.dataSize();
    parcel.recycle();
    assertTrue("Binder transactions are limited to 1 MB, got " + size, size < 512 * 1024);
  }

  @Test
  public void nearMeSuggestsOnlyMapsToDownload()
  {
    FakeStorage.nearMe.addAll(List.of("Italy", "Germany"));
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    final MapsViewerScreen viewer = openViewer();
    final List<Row> suggestions = rows(searchTab(viewer));
    assertEquals("Downloaded maps are not near me", List.of("Italy"), titles(suggestions));
    assertFalse(row(suggestions, "Italy").isBrowsable());
    selectTab(viewer, MapsViewer.Type.Mine);
    assertEquals(List.of("France", "France_Paris", "Germany", "World"), titles(rows(content(viewer).getSingleList())));
    selectTab(viewer, MapsViewer.Type.Search);

    click(row(rows(searchTab(viewer)), "Italy"));
    assertConfirmation("Italy\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void nearMeDoesNotIncludeTheCatalog()
  {
    for (int i = 0; i < 20; ++i)
      FakeStorage.add("Map" + i, FakeStorage.ROOT, CountryItem.STATUS_DOWNLOADABLE, false);
    FakeStorage.nearMe.add("Italy");
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    assertEquals(List.of("Italy"), titles(rows(searchTab(openViewer()))));
  }

  @Test
  public void searchFindsMaps()
  {
    final MapsViewerScreen viewer = openViewer();
    final MapsSearch search = viewer.getSearch();
    SearchTemplate template;

    search.onSearchTextChanged("Lyo");
    final long stale = MapSearch.timestamp;
    search.onSearchTextChanged("Lyon");
    assertEquals(List.of("Lyo", "Lyon"), MapSearch.queries);
    assertTrue(searchTab(viewer).isLoading());
    results(stale, new MapSearchListener.Result("Italy", "Italy"));
    assertTrue("Stale results are ignored", searchTab(viewer).isLoading());

    results(MapSearch.timestamp, new MapSearchListener.Result("France_Lyon", "Lyon"),
            new MapSearchListener.Result("France_Paris", "Paris"),
            new MapSearchListener.Result("France_Lyon", "Sainte-Foy-lès-Lyon"),
            new MapSearchListener.Result("France", "France"));
    template = searchTab(viewer);
    assertFalse(template.isShowKeyboardByDefault());
    final List<Row> rows = rows(template);
    assertEquals("Each map is shown once", List.of("France_Lyon", "France_Paris", "France"), titles(rows));
    assertEquals("The best found place", "Lyon", text(rows.get(0).getTexts().get(0)));
    assertEquals("A downloaded map can be deleted from search", 1, rows.get(1).getActions().size());
    assertNull("A downloaded map is not downloadable", rows.get(1).getOnClickDelegate());

    click(rows.get(0));
    assertEquals(DownloadMapsScreen.MARKER, mScreens.getTop().getMarker());
    mScreens.pop();

    final Row france = rows(searchTab(viewer)).get(2);
    assertEquals("A partly downloaded country can be deleted or downloaded", 2, france.getActions().size());
    click(france.getActions().get(1));
    assertConfirmation("France_Lyon\n" + size(FakeStorage.MAP_SIZE));
    mScreens.pop();
    click(france);
    assertConfirmation("France_Lyon\n" + size(FakeStorage.MAP_SIZE));
    mScreens.pop();
    assertSame("The search stays below the bulk-action confirmation", viewer, mScreens.getTop());
  }

  @Test
  public void searchUpdatesTheStatusesOfFoundMaps()
  {
    final MapsViewerScreen viewer = openViewer();
    final MapsSearch search = viewer.getSearch();
    search.onSearchSubmitted("Italy");
    results(MapSearch.timestamp, new MapSearchListener.Result("Italy", "Italy"));
    FakeStorage.setStatus("Italy", CountryItem.STATUS_PROGRESS, false);
    final Row italy = rows(searchTab(viewer)).get(0);
    assertTrue(text(italy.getTexts().get(0)).startsWith("Downloading…"));
    assertNull(italy.getOnClickDelegate());

    search.onSearchTextChanged("Nowhere");
    results(MapSearch.timestamp);
    assertEquals(mContext.getString(R.string.search_not_found),
                 text(searchTab(viewer).getItemList().getNoItemsMessage()));

    search.onSearchTextChanged("");
    assertNull(searchTab(viewer).getItemList());
  }

  @Test
  public void searchDoesNotShowTheResultsOfAClearedQuery()
  {
    final MapsViewerScreen viewer = openViewer();
    final MapsSearch search = viewer.getSearch();
    search.onSearchTextChanged("Italy");
    results(MapSearch.timestamp, new MapSearchListener.Result("Italy", "Italy"));
    search.onSearchTextChanged("Germany");
    assertTrue("Replacing one non-empty query immediately clears its old results", searchTab(viewer).isLoading());
    results(MapSearch.timestamp, new MapSearchListener.Result("Germany", "Germany"));
    assertEquals(List.of("Germany"), titles(rows(searchTab(viewer))));
  }

  @Test
  public void staleSearchRowsCannotStartAnAction()
  {
    final MapsViewerScreen viewer = openViewer();
    final MapsSearch search = viewer.getSearch();
    search.onSearchSubmitted("Italy");
    results(MapSearch.timestamp, new MapSearchListener.Result("Italy", "Italy"));
    final Row staleItaly = rows(searchTab(viewer)).get(0);

    search.onSearchSubmitted("Germany");
    click(staleItaly);

    assertSame(viewer, mScreens.getTop());
    assertTrue(FakeStorage.downloaded.isEmpty());
  }

  @Test
  public void anUnansweredSearchIsRestartedWhenTheScreenResumes()
  {
    final MapsViewerScreen viewer = openViewer();
    final MapsSearch search = viewer.getSearch();
    search.onSearchSubmitted("Germany");
    final long oldTimestamp = MapSearch.timestamp;

    search.onResume(mContext.getLifecycleOwner());

    assertNotEquals(oldTimestamp, MapSearch.timestamp);
    assertEquals(List.of("Germany", "Germany"), MapSearch.queries);
    results(oldTimestamp, new MapSearchListener.Result("Italy", "Italy"));
    assertTrue(searchTab(viewer).isLoading());
    results(MapSearch.timestamp, new MapSearchListener.Result("Germany", "Germany"));
    assertEquals(List.of("Germany"), titles(rows(searchTab(viewer))));
  }

  @Test
  public void strictHostsGetASearchFirstFlow()
  {
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(6);
    final MapsViewerScreen viewer = openViewer();

    assertTrue(viewer.onGetTemplate() instanceof SearchTemplate);
    viewer.getSearch().onSearchSubmitted("Italy");
    results(MapSearch.timestamp, new MapSearchListener.Result("Italy", "Italy"));
    assertEquals(List.of("Italy"), titles(rows((SearchTemplate) viewer.onGetTemplate())));
  }

  @Test
  public void backTabNavigatesBack()
  {
    for (int i = 0; i < 10; ++i)
      FakeStorage.add("Map" + i, FakeStorage.ROOT, CountryItem.STATUS_DONE, true);
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(10);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    click(row(content(viewer), mNext));
    content(viewer);
    viewer.onTabSelected("back");
    viewer.onTabSelected("back");
    assertSame("A stale Back-tab event cannot leave the viewer", viewer, mScreens.getTop());
    content(viewer);
    viewer.onTabSelected("back");
    assertFalse(titles(rows(content(viewer).getSingleList())).contains(mBack));
    assertNotOnTop(viewer);
    // A repeated tap must not close the screen below.
    viewer.onTabSelected("back");
    assertSame(mRoot, mScreens.getTop());
  }

  @Test
  public void tabsKeepTheirPages()
  {
    for (int i = 0; i < 10; ++i)
      FakeStorage.add("Map" + i, FakeStorage.ROOT, CountryItem.STATUS_DONE, true);
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(8);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    click(row(content(viewer), mNext));
    assertTrue(rowCount(content(viewer)) <= 8);
    assertTrue(titles(rows(content(viewer).getSingleList())).contains(mBack));
    selectTab(viewer, MapsViewer.Type.Updatable);
    assertFalse(titles(rows(content(viewer).getSingleList())).contains(mBack));
    selectTab(viewer, MapsViewer.Type.Mine);
    assertTrue(titles(rows(content(viewer).getSingleList())).contains(mBack));
  }

  @Test
  public void actionsFromAnInactiveTabAreIgnored()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    final Action staleDelete = row(content(viewer), "Germany").getActions().get(0);
    selectTab(viewer, MapsViewer.Type.Updatable);

    click(staleDelete);

    assertSame(viewer, mScreens.getTop());
    assertTrue(FakeStorage.deleted.isEmpty());
  }

  @Test
  public void templateHasValidTabs()
  {
    final MapsViewerScreen viewer = openViewer();
    TabTemplate template = (TabTemplate) viewer.onGetTemplate();
    assertEquals(4, template.getTabs().size());
    assertEquals(Action.APP_ICON, template.getHeaderAction());
    assertEquals(MapsViewer.Type.Search.contentId, template.getActiveTabContentId());

    selectTab(viewer, MapsViewer.Type.Mine);
    template = (TabTemplate) viewer.onGetTemplate();
    assertEquals(MapsViewer.Type.Mine.contentId, template.getActiveTabContentId());
  }

  @Test
  public void statusChangesRefreshOnlyTheShownScreen()
  {
    final MapsViewerScreen viewer = openViewer();
    assertEquals(1, subscribers());
    FakeStorage.nearMe.add("Italy");
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    click(row(rows(searchTab(viewer)), "Italy"));
    assertNotSame(viewer, mScreens.getTop());
    assertEquals("The covered viewer is refreshed when it is shown again", 0, subscribers());
    mScreens.pop();
    assertEquals(1, subscribers());
    back();
    assertNotOnTop(viewer);
    assertEquals(0, subscribers());
  }

  @Test
  public void statusNotificationsRefreshVisibleMaps()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    org.mockito.Mockito.clearInvocations(mAppManager);
    FakeStorage.setStatus("France_Lyon", CountryItem.STATUS_DONE, true);
    FakeStorage.notify("France_Lyon", CountryItem.STATUS_DONE);
    assertEquals(List.of("France", "France_Lyon", "France_Paris", "Germany", "World"),
                 titles(rows(content(viewer).getSingleList())));
    org.mockito.Mockito.verify(mAppManager).invalidate();
  }

  private static int actionIcon(@NonNull Row row, int index)
  {
    return Objects.requireNonNull(row.getActions().get(index).getIcon()).getIcon().getResId();
  }

  @NonNull
  private MapsViewerScreen openViewer()
  {
    final MapsViewerScreen viewer = new MapsViewerScreen(mContext, mOrganicMaps);
    mScreens.push(viewer);
    return viewer;
  }

  @NonNull
  private Screen assertConfirmation(@NonNull String text)
  {
    final Screen confirmation = mScreens.getTop();
    assertEquals(DownloadMapsScreen.MARKER, confirmation.getMarker());
    assertEquals(text, text(((MessageTemplate) confirmation.onGetTemplate()).getMessage()));
    return confirmation;
  }

  @NonNull
  private static List<Action> confirmationActions(@NonNull Screen confirmation)
  {
    return ((MessageTemplate) confirmation.onGetTemplate()).getActions();
  }

  @NonNull
  private String size(long bytes)
  {
    return StringUtils.getFileSizeString(mContext, bytes);
  }

  private static int subscribers()
  {
    int count = 0;
    for (final Object callback : FakeStorage.callbacks)
    {
      if (callback != null)
        ++count;
    }
    return count;
  }

  private static void results(long timestamp, @NonNull MapSearchListener.Result... results)
  {
    SearchEngine.INSTANCE.onMapSearchResults(results, timestamp, true);
  }

  @NonNull
  private static SearchTemplate searchTab(@NonNull MapsViewerScreen viewer)
  {
    return (SearchTemplate) ((TabTemplate) viewer.onGetTemplate()).getTabContents().getTemplate();
  }

  @NonNull
  private static List<Row> rows(@NonNull SearchTemplate template)
  {
    return rows(template.getItemList());
  }

  @NonNull
  private static List<Row> rows(@NonNull ItemList list)
  {
    final List<Row> rows = new ArrayList<>();
    for (final Item item : list.getItems())
      rows.add((Row) item);
    return rows;
  }

  @NonNull
  private static List<String> titles(@NonNull List<Row> rows)
  {
    final List<String> titles = new ArrayList<>();
    for (final Row row : rows)
      titles.add(text(row.getTitle()));
    return titles;
  }

  private void back()
  {
    mContext.getOnBackPressedDispatcher().onBackPressed();
  }

  private void assertNotOnTop(@NonNull Screen screen)
  {
    assertSame(mRoot, mScreens.getTop());
    assertFalse(mScreens.getScreenStack().contains(screen));
  }

  private static void selectTab(@NonNull MapsViewerScreen viewer, @NonNull MapsViewer.Type type)
  {
    viewer.onTabSelected(type.contentId);
  }

  @NonNull
  private static ListTemplate content(@NonNull MapsViewerScreen viewer)
  {
    return (ListTemplate) ((TabTemplate) viewer.onGetTemplate()).getTabContents().getTemplate();
  }

  private static int rowCount(@NonNull ListTemplate list)
  {
    return listRows(list).size();
  }

  @NonNull
  private static Row row(@NonNull ListTemplate list, @NonNull String title)
  {
    return row(listRows(list), title);
  }

  @NonNull
  private static Row row(@NonNull List<Row> rows, @NonNull String title)
  {
    for (final Row row : rows)
    {
      if (title.equals(text(row.getTitle())))
        return row;
    }
    throw new AssertionError("No row " + title);
  }

  @NonNull
  private static String text(CarText text)
  {
    return String.valueOf(text);
  }

  private static void click(@NonNull Row row)
  {
    row.getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
  }

  private static void click(@NonNull Action action)
  {
    action.getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
  }

  @NonNull
  private Screen screen()
  {
    return new Screen(mContext) {
      @NonNull
      @Override
      public Template onGetTemplate()
      {
        return new MessageTemplate.Builder("Screen").build();
      }
    };
  }

  @Implements(OrganicMaps.class)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }

  @Implements(SearchEngine.class)
  public static class MapSearch
  {
    static final List<String> queries = new ArrayList<>();
    static long timestamp;

    @Implementation
    protected static void searchMaps(Context context, String query, long timestamp)
    {
      queries.add(query);
      MapSearch.timestamp = timestamp;
    }
  }
}
