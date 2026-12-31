package app.organicmaps.car.screens.maps.view;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotSame;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.content.Context;
import android.location.Location;
import android.os.Looper;
import androidx.annotation.NonNull;
import androidx.car.app.AppManager;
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
import androidx.car.app.model.SectionedItemList;
import androidx.car.app.model.TabTemplate;
import androidx.car.app.model.Template;
import androidx.car.app.testing.TestCarContext;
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
  private static final List<String> ROOT_MAPS = List.of("France", "Germany", "Italy", "World");
  private static final String CONTROLS = "Controls";

  private final RoutingController mRouting = mock(RoutingController.class);
  private final ConstraintManager mConstraints = mock(ConstraintManager.class);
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
    mContext.overrideCarService(AppManager.class, mock(AppManager.class));
    mContext.overrideCarService(ConstraintManager.class, mConstraints);
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(20);
    mContext.getLifecycleOwner().mRegistry.setCurrentState(Lifecycle.State.RESUMED);
    mScreens = mContext.getCarService(ScreenManager.class);
    mRoot = screen();
    mScreens.push(mRoot);
    mNext = mContext.getString(R.string.next_button);
    mBack = mContext.getString(R.string.back);
  }

  @After
  public void tearDown()
  {
    for (final MockedStatic<?> mocked : mStatics)
      mocked.close();
  }

  @Test
  public void allMapsBrowseFolders()
  {
    final MapsViewerScreen viewer = openViewer();
    ListTemplate list = content(viewer);
    assertEquals(ROOT_MAPS, titles(maps(list)));
    assertEquals(List.of("Maps"), headers(list));
    assertEquals("Only the search, bulk actions are not offered for the whole world", 1, list.getActions().size());
    assertTrue(row(list, "France").isBrowsable());

    click(row(list, "France"));
    assertSame("Folders are opened in the tab", viewer, mScreens.getTop());
    list = content(viewer);
    assertEquals("A short list has the controls only above it", List.of(CONTROLS, "France"), headers(list));
    assertEquals("The folder back is titled with the parent", List.of("Maps"), titles(controls(list)));
    assertEquals(List.of("France_Lyon", "France_Paris"), titles(maps(list)));
    assertEquals("Download all and delete all", 2, list.getActions().size());
    assertEquals(1, row(list, "France_Paris").getActions().size());
    assertTrue(row(list, "France_Lyon").getActions().isEmpty());

    click(controls(list).get(0));
    assertEquals(ROOT_MAPS, titles(maps(content(viewer))));
    click(row(content(viewer), "France"));
    back();
    assertEquals(ROOT_MAPS, titles(maps(content(viewer))));
    back();
    assertNotOnTop(viewer);
  }

  @Test
  public void repeatedTapsNavigateOnce()
  {
    final MapsViewerScreen viewer = openViewer();
    final ListTemplate root = content(viewer);
    click(row(root, "France"));
    // The host may deliver the taps on the previous template.
    click(row(root, "France"));
    final ListTemplate folder = content(viewer);
    assertEquals(List.of("France_Lyon", "France_Paris"), titles(maps(folder)));

    click(controls(folder).get(0));
    click(controls(folder).get(0));
    assertEquals(ROOT_MAPS, titles(maps(content(viewer))));
    assertSame(viewer, mScreens.getTop());

    click(row(content(viewer), "Italy"));
    final Screen confirmation = mScreens.getTop();
    click(row(folder, "France_Lyon"));
    click(controls(folder).get(0));
    assertSame("The covered viewer ignores the taps", confirmation, mScreens.getTop());
    mScreens.pop();
    assertEquals(ROOT_MAPS, titles(maps(content(viewer))));
  }

  @Test
  public void worldMapsCannotBeDeleted()
  {
    final ListTemplate list = content(openViewer());
    assertTrue(row(list, "World").getActions().isEmpty());
    assertEquals(1, row(list, "Germany").getActions().size());
  }

  @Test
  public void myMapsShowOnlyDownloadedMaps()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    final ListTemplate list = content(viewer);
    assertEquals(List.of("France", "Germany", "World"), titles(maps(list)));
    assertTrue("Nothing to search", list.getActions().isEmpty());

    click(row(list, "France"));
    assertEquals(List.of("France_Paris"), titles(maps(page())));
    assertEquals("Only delete all", 1, page().getActions().size());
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
    assertTrue(list.getSectionedLists().isEmpty());
    assertEquals(mContext.getString(R.string.downloader_no_downloaded_maps_title),
                 text(list.getSingleList().getNoItemsMessage()));
  }

  @Test
  public void updatesListOnlyOutdatedMaps()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Updatable);
    final ListTemplate list = content(viewer);
    assertEquals(List.of("Germany"), titles(maps(list)));
    assertTrue("Outdated maps are deleted from other tabs", row(list, "Germany").getActions().isEmpty());
    assertEquals("Update all", 1, list.getActions().size());

    click(list.getActions().get(0));
    assertConfirmation("Germany\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void updatesFindOutdatedMapsInFoldersWithOtherStatuses()
  {
    // A folder status shows only its most important map.
    FakeStorage.setStatus("France_Lyon", CountryItem.STATUS_PROGRESS, false);
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_FAILED, true);
    FakeStorage.add("France_Metz", "France", CountryItem.STATUS_FAILED, false);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Updatable);
    ListTemplate list = content(viewer);
    assertEquals(List.of("France", "Germany"), titles(maps(list)));

    click(row(list, "France"));
    list = page();
    assertEquals("A failed update keeps the old map, a failed download is not an update", List.of("France_Nice"),
                 titles(maps(list)));
    click(list.getActions().get(0));
    assertConfirmation("France_Nice\n" + size(FakeStorage.MAP_SIZE));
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
  public void emptiedFolderIsClosed()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    click(row(content(viewer), "France"));
    assertEquals(List.of("France_Paris"), titles(maps(content(viewer))));

    FakeStorage.setStatus("France_Paris", CountryItem.STATUS_DOWNLOADABLE, false);
    final ListTemplate list = content(viewer);
    assertEquals(List.of("Maps"), headers(list));
    assertEquals(List.of("Germany", "World"), titles(maps(list)));
  }

  @Test
  public void mapsCannotBeChangedWhileNavigating()
  {
    when(mRouting.isNavigating()).thenReturn(true);
    final MapsViewerScreen viewer = openViewer();
    ListTemplate list = content(viewer);
    assertTrue(list.getActions().isEmpty());
    assertNull(row(list, "Italy").getOnClickDelegate());
    assertTrue(row(list, "Germany").getActions().isEmpty());

    click(row(list, "France"));
    list = page();
    assertTrue(list.getActions().isEmpty());
    assertNull(row(list, "France_Lyon").getOnClickDelegate());
  }

  @Test
  public void downloadingMapIsMarked()
  {
    FakeStorage.setStatus("Italy", CountryItem.STATUS_PROGRESS, false);
    final Row italy = row(content(openViewer()), "Italy");
    final List<CarText> texts = italy.getTexts();
    assertTrue(texts.toString(), text(texts.get(texts.size() - 1)).startsWith("Downloading…"));
    assertNull(italy.getOnClickDelegate());
  }

  @Test
  public void downloadOpensTheConfirmation()
  {
    final ListTemplate list = content(openViewer());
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
  public void folderDownloadCountsTheSharedTerrainOnce()
  {
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_UPDATABLE, true);
    FakeStorage.terrain.put("France_Lyon", Set.of("N45E004", "N45E005"));
    FakeStorage.terrain.put("France_Nice", Set.of("N43E007", "N45E005"));
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));
    click(page().getActions().get(0));
    assertConfirmation("Maps (2): " + size(2 * FakeStorage.MAP_SIZE + 3 * FakeStorage.TERRAIN_SIZE));
  }

  @Test
  public void folderActionsUseTheCurrentStatuses()
  {
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_DOWNLOADABLE, false);
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));
    final Screen folder = mScreens.getTop();
    final ListTemplate list = page();

    FakeStorage.setStatus("France_Lyon", CountryItem.STATUS_DONE, true);
    FakeStorage.setStatus("France_Nice", CountryItem.STATUS_DONE, true);
    click(list.getActions().get(0));
    assertSame("Nothing to download anymore", folder, mScreens.getTop());

    FakeStorage.setStatus("France_Nice", CountryItem.STATUS_DOWNLOADABLE, false);
    click(list.getActions().get(0));
    assertConfirmation("France_Nice\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void confirmationSkipsTheMapsAlreadyDownloading()
  {
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_DOWNLOADABLE, false);
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));
    click(page().getActions().get(0));
    final Screen confirmation = assertConfirmation("Maps (2): " + size(2 * FakeStorage.MAP_SIZE));

    // The phone started a download meanwhile.
    FakeStorage.setStatus("France_Lyon", CountryItem.STATUS_PROGRESS, false);
    click(confirmationActions(confirmation).get(0));
    assertEquals(List.of("France_Nice"), FakeStorage.downloaded);
  }

  @Test
  public void confirmationDoesNotDownloadWhileNavigating()
  {
    final ListTemplate list = content(openViewer());
    click(row(list, "Italy"));
    final Screen confirmation = mScreens.getTop();
    when(mRouting.isNavigating()).thenReturn(true);
    click(confirmationActions(confirmation).get(0));
    assertTrue(FakeStorage.downloaded.isEmpty());
    assertFalse(mScreens.getScreenStack().contains(confirmation));
  }

  @Test
  public void deleteAllDeletesTheDownloadedMapsOfTheFolder()
  {
    FakeStorage.add("France_Nice", "France", CountryItem.STATUS_DONE, true);
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));
    final Screen folder = mScreens.getTop();
    click(page().getActions().get(1));
    final Screen confirmation = mScreens.getTop();
    assertEquals(DeleteMapsScreen.MARKER, confirmation.getMarker());
    final MessageTemplate template = (MessageTemplate) confirmation.onGetTemplate();
    assertEquals("The folder size counts the shared terrain once",
                 "France\nMaps (2): " + size(2 * FakeStorage.LOCAL_SIZE), text(template.getMessage()));

    click(template.getActions().get(0));
    assertEquals(List.of("France_Paris", "France_Nice"), FakeStorage.deleted);
    assertEquals("Downloads are cancelled before the deletion", List.of("France_Paris", "France_Nice"),
                 FakeStorage.cancelled);
    assertSame(folder, mScreens.getTop());
  }

  @Test
  public void deleteIsSkippedWhenNavigationStarts()
  {
    final ListTemplate list = content(openViewer());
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
      FakeStorage.add("Map" + i, "France", CountryItem.STATUS_DOWNLOADABLE, false);
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(10);
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));

    // The parent and next rows above and below the 6 maps.
    ListTemplate list = content(viewer);
    assertEquals(List.of(CONTROLS, "France", CONTROLS), headers(list));
    assertEquals(List.of("Maps", mNext), titles(controls(list)));
    assertEquals(List.of("France_Lyon", "France_Paris", "Map0", "Map1", "Map2", "Map3"), titles(maps(list)));
    assertEquals(10, rowCount(list));

    final Row next = row(list, mNext);
    click(next);
    click(next);
    list = content(viewer);
    assertEquals("A repeated tap opens one page", List.of("Map4", "Map5", "Map6", "Map7", "Map8", "Map9"),
                 titles(maps(list)));
    assertEquals("The last page fits without the next row", List.of("Maps", mBack), titles(controls(list)));
    assertEquals("Each page has the folder actions", 2, list.getActions().size());
    assertEquals(10, rowCount(list));

    back();
    assertEquals(List.of("France_Lyon", "France_Paris", "Map0", "Map1", "Map2", "Map3"), titles(maps(content(viewer))));
    click(row(content(viewer), mNext));
    click(row(content(viewer), mBack));
    assertEquals("Map3", titles(maps(content(viewer))).get(5));
    // The folder back closes the folder from any page.
    click(row(content(viewer), mNext));
    click(controls(content(viewer)).get(0));
    assertEquals(ROOT_MAPS, titles(maps(content(viewer))));
  }

  @Test
  public void controlsFitTheShortestList()
  {
    for (int i = 0; i < 10; ++i)
      FakeStorage.add("Map" + i, "France", CountryItem.STATUS_DOWNLOADABLE, false);
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(6);
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));

    final List<String> shown = new ArrayList<>();
    ListTemplate list = content(viewer);
    assertEquals("The controls are not repeated", List.of(CONTROLS, "France"), headers(list));
    while (true)
    {
      assertTrue(String.valueOf(rowCount(list)), rowCount(list) <= 6);
      shown.addAll(titles(maps(list)));
      if (!titles(controls(list)).contains(mNext))
        break;
      click(row(list, mNext));
      list = content(viewer);
    }
    assertEquals(List.of("Maps", mBack), titles(controls(list)));
    assertEquals(List.of("France_Lyon", "France_Paris", "Map0", "Map1", "Map2", "Map3", "Map4", "Map5", "Map6", "Map7",
                         "Map8", "Map9"),
                 shown);
  }

  @Test
  public void pagesHaveAtMost100Rows()
  {
    for (int i = 100; i < 250; ++i)
      FakeStorage.add("Map" + i, "France", CountryItem.STATUS_DOWNLOADABLE, false);
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(1000);
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));
    final ListTemplate list = content(viewer);
    assertEquals(100, rowCount(list));
    assertEquals(List.of("Maps", mNext), titles(controls(list)));
  }

  @Test
  public void nearMeMapsAreListedFirst()
  {
    FakeStorage.nearMe.addAll(List.of("Italy", "Germany"));
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    final MapsViewerScreen viewer = openViewer();
    final ListTemplate list = content(viewer);
    assertEquals(List.of("Near me", "Maps"), headers(list));
    assertEquals("Downloaded maps are not near me", List.of("Italy"), titles(list.getSectionedLists().get(0)));
    assertEquals(ROOT_MAPS, titles(list.getSectionedLists().get(1)));

    click(row(list, "France"));
    assertEquals("Only the top folder has maps near me", List.of(CONTROLS, "France"), headers(content(viewer)));
    back();
    selectTab(viewer, MapsViewer.Type.Mine);
    assertEquals(List.of("Maps"), headers(content(viewer)));
    selectTab(viewer, MapsViewer.Type.All);

    click(row(content(viewer), "Italy"));
    assertConfirmation("Italy\n" + size(FakeStorage.MAP_SIZE));
  }

  @Test
  public void nearMeMapsArePaginated()
  {
    for (int i = 0; i < 4; ++i)
      FakeStorage.add("Map" + i, FakeStorage.ROOT, CountryItem.STATUS_DOWNLOADABLE, false);
    FakeStorage.nearMe.add("Italy");
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(6);
    final MapsViewerScreen viewer = openViewer();
    ListTemplate list = content(viewer);
    assertEquals(List.of(CONTROLS, "Near me", "Maps"), headers(list));
    assertEquals(List.of(mNext), titles(controls(list)));
    assertEquals(List.of("Italy"), titles(list.getSectionedLists().get(1)));
    assertEquals(List.of("France", "Germany", "Italy", "Map0"), titles(maps(list)));

    click(row(list, mNext));
    list = content(viewer);
    assertEquals(List.of(CONTROLS, "Maps"), headers(list));
    assertEquals(List.of(mBack), titles(controls(list)));
    assertEquals(List.of("Map1", "Map2", "Map3", "World"), titles(maps(list)));
  }

  @Test
  public void searchFindsMaps()
  {
    final MapsViewerScreen viewer = openViewer();
    final MapsSearchScreen search = openSearch(viewer);
    SearchTemplate template = search(search);
    assertTrue(template.isShowKeyboardByDefault());
    assertNull(template.getItemList());
    assertEquals(mContext.getString(R.string.downloader_search_field_hint), template.getSearchHint());
    final ListTemplate root = content(viewer);
    click(root.getActions().get(0));
    assertSame("A double tap must not open a second search", search, mScreens.getTop());

    search.onSearchTextChanged("Lyo");
    final long stale = MapSearch.timestamp;
    search.onSearchTextChanged("Lyon");
    assertEquals(List.of("Lyo", "Lyon"), MapSearch.queries);
    assertTrue(search(search).isLoading());
    results(stale, new MapSearchListener.Result("Italy", "Italy"));
    assertTrue("Stale results are ignored", search(search).isLoading());

    results(MapSearch.timestamp, new MapSearchListener.Result("France_Lyon", "Lyon"),
            new MapSearchListener.Result("France_Paris", "Paris"),
            new MapSearchListener.Result("France_Lyon", "Sainte-Foy-lès-Lyon"),
            new MapSearchListener.Result("France", "France"));
    template = search(search);
    assertFalse(template.isShowKeyboardByDefault());
    final List<Row> rows = rows(template);
    assertEquals("Each map is shown once", List.of("France_Lyon", "France_Paris", "France"), titles(rows));
    assertEquals("The best found place", "Lyon", text(rows.get(0).getTexts().get(0)));
    assertEquals("Search rows have no actions", List.of(), rows.get(1).getActions());
    assertNull("Downloaded maps are deleted from their folders", rows.get(1).getOnClickDelegate());

    click(rows.get(0));
    assertEquals(DownloadMapsScreen.MARKER, mScreens.getTop().getMarker());
    mScreens.pop();

    final Row france = rows(search(search)).get(2);
    click(france);
    assertSame("The found folder is opened in the viewer", viewer, mScreens.getTop());
    assertEquals(List.of("France_Lyon", "France_Paris"), titles(maps(content(viewer))));
    click(france);
    assertEquals(List.of(CONTROLS, "France"), headers(content(viewer)));
    back();
    assertEquals(ROOT_MAPS, titles(maps(content(viewer))));
  }

  @Test
  public void searchUpdatesTheStatusesOfFoundMaps()
  {
    final MapsSearchScreen search = openSearch(openViewer());
    search.onSearchSubmitted("Italy");
    results(MapSearch.timestamp, new MapSearchListener.Result("Italy", "Italy"));
    FakeStorage.setStatus("Italy", CountryItem.STATUS_PROGRESS, false);
    final Row italy = rows(search(search)).get(0);
    assertTrue(text(italy.getTexts().get(0)).startsWith("Downloading…"));
    assertNull(italy.getOnClickDelegate());

    search.onSearchTextChanged("Nowhere");
    results(MapSearch.timestamp);
    assertEquals(mContext.getString(R.string.search_not_found), text(search(search).getItemList().getNoItemsMessage()));

    search.onSearchTextChanged("");
    assertNull(search(search).getItemList());
  }

  @Test
  public void searchDoesNotShowTheResultsOfAClearedQuery()
  {
    final MapsSearchScreen search = openSearch(openViewer());
    search.onSearchTextChanged("Italy");
    results(MapSearch.timestamp, new MapSearchListener.Result("Italy", "Italy"));
    search.onSearchTextChanged("");
    search.onSearchTextChanged("Germany");
    assertTrue(search(search).isLoading());
  }

  @Test
  public void backTabNavigatesBack()
  {
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));
    viewer.onTabSelected("back");
    assertEquals(ROOT_MAPS, titles(maps(content(viewer))));
    viewer.onTabSelected("back");
    assertNotOnTop(viewer);
    // A repeated tap must not close the screen below.
    viewer.onTabSelected("back");
    assertSame(mRoot, mScreens.getTop());
  }

  @Test
  public void tabsKeepTheirFolders()
  {
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));
    selectTab(viewer, MapsViewer.Type.Mine);
    assertEquals(List.of("France", "Germany", "World"), titles(maps(content(viewer))));
    back();
    assertNotOnTop(viewer);
  }

  @Test
  public void templateHasValidTabs()
  {
    final MapsViewerScreen viewer = openViewer();
    TabTemplate template = (TabTemplate) viewer.onGetTemplate();
    assertEquals(4, template.getTabs().size());
    assertEquals(Action.APP_ICON, template.getHeaderAction());
    assertEquals(MapsViewer.Type.All.contentId, template.getActiveTabContentId());

    selectTab(viewer, MapsViewer.Type.Mine);
    template = (TabTemplate) viewer.onGetTemplate();
    assertEquals(MapsViewer.Type.Mine.contentId, template.getActiveTabContentId());
  }

  @Test
  public void statusChangesRefreshOnlyTheShownScreen()
  {
    final MapsViewerScreen viewer = openViewer();
    assertEquals(1, subscribers());
    click(row(content(viewer), "France"));
    assertEquals("Opening a folder keeps one subscription", 1, subscribers());
    click(row(content(viewer), "France_Lyon"));
    assertNotSame(viewer, mScreens.getTop());
    assertEquals("The covered viewer is refreshed when it is shown again", 0, subscribers());
    mScreens.pop();
    assertEquals(1, subscribers());
    back();
    back();
    assertNotOnTop(viewer);
    assertEquals(0, subscribers());
  }

  @NonNull
  private MapsViewerScreen openViewer()
  {
    final MapsViewerScreen viewer = new MapsViewerScreen(mContext, mOrganicMaps);
    mScreens.push(viewer);
    return viewer;
  }

  @NonNull
  private MapsSearchScreen openSearch(@NonNull MapsViewerScreen viewer)
  {
    click(content(viewer).getActions().get(0));
    return (MapsSearchScreen) mScreens.getTop();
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
  private static SearchTemplate search(@NonNull MapsSearchScreen search)
  {
    return (SearchTemplate) search.onGetTemplate();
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

  private static void idle()
  {
    shadowOf(Looper.getMainLooper()).idle();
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

  /** The list of the top screen. */
  @NonNull
  private ListTemplate page()
  {
    final Screen top = mScreens.getTop();
    if (top instanceof MapsViewerScreen viewer)
      return content(viewer);
    return (ListTemplate) top.onGetTemplate();
  }

  /** The rows of the folder maps, below the maps near me. */
  @NonNull
  private static List<Row> maps(@NonNull ListTemplate list)
  {
    if (list.getSingleList() != null)
      return rows(list.getSingleList());
    final List<SectionedItemList> sections = list.getSectionedLists();
    for (int i = sections.size() - 1; i >= 0; --i)
    {
      if (!CONTROLS.equals(text(sections.get(i).getHeader())))
        return rows(sections.get(i).getItemList());
    }
    throw new AssertionError("No maps");
  }

  /** The controls above the maps. */
  @NonNull
  private static List<Row> controls(@NonNull ListTemplate list)
  {
    final SectionedItemList first = list.getSectionedLists().get(0);
    assertEquals(CONTROLS, text(first.getHeader()));
    return rows(first.getItemList());
  }

  private static int rowCount(@NonNull ListTemplate list)
  {
    int count = 0;
    for (final SectionedItemList section : list.getSectionedLists())
      count += section.getItemList().getItems().size();
    return count;
  }

  @NonNull
  private static List<String> headers(@NonNull ListTemplate list)
  {
    final List<String> headers = new ArrayList<>();
    for (final SectionedItemList section : list.getSectionedLists())
      headers.add(text(section.getHeader()));
    return headers;
  }

  @NonNull
  private static List<String> titles(@NonNull SectionedItemList section)
  {
    return titles(rows(section.getItemList()));
  }

  @NonNull
  private static Row row(@NonNull ListTemplate list, @NonNull String title)
  {
    final List<ItemList> lists = new ArrayList<>();
    if (list.getSingleList() != null)
      lists.add(list.getSingleList());
    for (final SectionedItemList section : list.getSectionedLists())
      lists.add(section.getItemList());
    for (final ItemList items : lists)
    {
      for (final Row row : rows(items))
      {
        if (title.equals(text(row.getTitle())))
          return row;
      }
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
