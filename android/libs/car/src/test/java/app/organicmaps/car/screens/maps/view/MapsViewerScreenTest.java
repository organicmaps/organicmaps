package app.organicmaps.car.screens.maps.view;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.when;

import android.content.Context;
import android.location.Location;
import androidx.annotation.NonNull;
import androidx.car.app.AppManager;
import androidx.car.app.OnDoneCallback;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarText;
import androidx.car.app.model.Item;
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
import app.organicmaps.sdk.util.log.Logger;
import java.util.ArrayList;
import java.util.List;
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
  private final LocationHelper mLocation = mock(LocationHelper.class);
  private final OrganicMaps mOrganicMaps = mock(OrganicMaps.class);
  private final List<MockedStatic<?>> mStatics = new ArrayList<>();
  private TestCarContext mContext;
  private ScreenManager mScreens;
  private Screen mRoot;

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
    assertEquals(List.of("France", "Germany", "Italy", "World"), titles(maps(list)));
    assertEquals("Only the search, bulk actions are not offered for the whole world", 1, list.getActions().size());
    assertTrue(row(list, "France").isBrowsable());

    click(row(list, "France"));
    list = content(viewer);
    assertEquals(List.of("France_Lyon", "France_Paris"), titles(maps(list)));
    assertEquals("France", maps(list).getHeader().toString());
    assertEquals("A short list has the controls only above it", 2, list.getSectionedLists().size());
    assertEquals(List.of("Maps"), titles(list.getSectionedLists().get(0)));
    assertEquals("Download all and delete all", 2, list.getActions().size());
    assertEquals(1, row(list, "France_Paris").getActions().size());
    assertTrue(row(list, "France_Lyon").getActions().isEmpty());

    back();
    assertEquals(List.of("France", "Germany", "Italy", "World"), titles(maps(content(viewer))));
    back();
    assertNotOnTop(viewer);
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
    assertEquals(List.of("France_Paris"), titles(maps(content(viewer))));
    assertEquals("Only delete all", 1, content(viewer).getActions().size());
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
                 list.getSingleList().getNoItemsMessage().toString());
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
    assertEquals(DownloadMapsScreen.MARKER, mScreens.getTop().getMarker());
  }

  @Test
  public void upToDateMapsShowAMessage()
  {
    FakeStorage.setStatus("Germany", CountryItem.STATUS_DONE, true);
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Updatable);
    final ListTemplate list = content(viewer);
    assertEquals(mContext.getString(R.string.up_to_date), list.getSingleList().getNoItemsMessage().toString());
    assertTrue(list.getActions().isEmpty());
  }

  @Test
  public void emptiedFolderIsClosed()
  {
    final MapsViewerScreen viewer = openViewer();
    selectTab(viewer, MapsViewer.Type.Mine);
    click(row(content(viewer), "France"));
    FakeStorage.setStatus("France_Paris", CountryItem.STATUS_DOWNLOADABLE, false);
    assertEquals(List.of("Germany", "World"), titles(maps(content(viewer))));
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
    list = content(viewer);
    assertTrue(list.getActions().isEmpty());
    assertNull(row(list, "France_Lyon").getOnClickDelegate());
  }

  @Test
  public void downloadingMapIsMarked()
  {
    FakeStorage.setStatus("Italy", CountryItem.STATUS_PROGRESS, false);
    final Row italy = row(content(openViewer()), "Italy");
    final List<CarText> texts = italy.getTexts();
    assertTrue(texts.toString(), texts.get(texts.size() - 1).toString().startsWith("Downloading…"));
    assertNull(italy.getOnClickDelegate());
  }

  @Test
  public void downloadOpensTheConfirmation()
  {
    final ListTemplate list = content(openViewer());
    click(row(list, "Italy"));
    assertEquals(DownloadMapsScreen.MARKER, mScreens.getTop().getMarker());
    final Screen confirmation = mScreens.getTop();
    // A double tap must not open a second confirmation.
    click(row(list, "Italy"));
    assertSame(confirmation, mScreens.getTop());
  }

  @Test
  public void deleteAllDeletesTheDownloadedMapsOfTheFolder()
  {
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));
    final ListTemplate list = content(viewer);
    click(list.getActions().get(1));
    final Screen confirmation = mScreens.getTop();
    assertEquals(DeleteMapsScreen.MARKER, confirmation.getMarker());

    click(((MessageTemplate) confirmation.onGetTemplate()).getActions().get(0));
    assertEquals(List.of("France_Paris"), FakeStorage.deleted);
    assertEquals("Downloads are cancelled before the deletion", List.of("France_Paris"), FakeStorage.cancelled);
    assertSame(viewer, mScreens.getTop());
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
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(8);
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));

    // Back and next above and below the 4 maps.
    ListTemplate list = content(viewer);
    assertEquals(List.of("France_Lyon", "France_Paris", "Map0", "Map1"), titles(maps(list)));
    assertEquals(3, list.getSectionedLists().size());
    assertEquals(2, list.getSectionedLists().get(0).getItemList().getItems().size());
    assertEquals(list.getSectionedLists().get(0), list.getSectionedLists().get(2));

    click(row(list, mContext.getString(R.string.next_button)));
    list = content(viewer);
    assertEquals(List.of("Map2", "Map3"), titles(maps(list)));

    click(row(list, mContext.getString(R.string.next_button)));
    click(row(content(viewer), mContext.getString(R.string.next_button)));
    list = content(viewer);
    assertEquals("The last page fits without the next row", List.of("Map6", "Map7", "Map8", "Map9"),
                 titles(maps(list)));
    assertEquals("Only back and previous", 2, controls(list).size());

    back();
    assertEquals(List.of("Map4", "Map5"), titles(maps(content(viewer))));
    // The folder back closes the folder from any page.
    click(controls(content(viewer)).get(0));
    assertEquals(List.of("France", "Germany", "Italy", "World"), titles(maps(content(viewer))));
  }

  @Test
  public void nearMeMapsAreListedFirst()
  {
    FakeStorage.nearMe.addAll(List.of("Italy", "Germany"));
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    final MapsViewerScreen viewer = openViewer();
    ListTemplate list = content(viewer);
    assertEquals(List.of("Near me", "Maps"), headers(list));
    assertEquals("Downloaded maps are not near me", List.of("Italy"), titles(list.getSectionedLists().get(0)));
    assertEquals(List.of("France", "Germany", "Italy", "World"), titles(list.getSectionedLists().get(1)));

    click(row(list, "France"));
    assertEquals("Only the top folder has maps near me", List.of("Controls", "France"), headers(content(viewer)));
    back();
    selectTab(viewer, MapsViewer.Type.Mine);
    assertEquals(List.of("Maps"), headers(content(viewer)));
    selectTab(viewer, MapsViewer.Type.All);

    click(row(content(viewer), "Italy"));
    assertEquals(DownloadMapsScreen.MARKER, mScreens.getTop().getMarker());
  }

  @Test
  public void nearMeMapsArePaginated()
  {
    FakeStorage.nearMe.add("Italy");
    when(mLocation.getSavedLocation()).thenReturn(new Location("test"));
    when(mConstraints.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(4);
    final MapsViewerScreen viewer = openViewer();
    ListTemplate list = content(viewer);
    assertEquals(List.of("Controls", "Near me", "Maps", "Controls"), headers(list));
    assertEquals(List.of("Italy"), titles(list.getSectionedLists().get(1)));
    assertEquals(List.of("France"), titles(list.getSectionedLists().get(2)));

    click(row(list, mContext.getString(R.string.next_button)));
    list = content(viewer);
    assertEquals(List.of("Controls", "Maps", "Controls"), headers(list));
    assertEquals(List.of("Germany"), titles(list.getSectionedLists().get(1)));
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
    assertSame("A double tap must not open a second search", search, openSearch(viewer));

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

    click(rows(search(search)).get(2));
    assertSame(viewer, mScreens.getTop());
    assertEquals(List.of("France_Lyon", "France_Paris"), titles(maps(content(viewer))));
    back();
    assertEquals(List.of("France", "Germany", "Italy", "World"), titles(maps(content(viewer))));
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
  public void backTabNavigatesBack()
  {
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));
    viewer.onTabSelected("back");
    assertEquals(List.of("France", "Germany", "Italy", "World"), titles(maps(content(viewer))));
    viewer.onTabSelected("back");
    assertNotOnTop(viewer);
  }

  @Test
  public void tabsKeepTheirFolders()
  {
    final MapsViewerScreen viewer = openViewer();
    click(row(content(viewer), "France"));
    selectTab(viewer, MapsViewer.Type.Mine);
    assertEquals(List.of("France", "Germany", "World"), titles(maps(content(viewer))));
    selectTab(viewer, MapsViewer.Type.All);
    assertEquals(List.of("France_Lyon", "France_Paris"), titles(maps(content(viewer))));
  }

  @Test
  public void templateHasValidTabs()
  {
    final TabTemplate template = (TabTemplate) openViewer().onGetTemplate();
    assertEquals(4, template.getTabs().size());
    assertEquals(Action.APP_ICON, template.getHeaderAction());
    assertEquals(MapsViewer.Type.All.contentId, template.getActiveTabContentId());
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
    final List<Row> rows = new ArrayList<>();
    for (final Item item : template.getItemList().getItems())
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

  @NonNull
  private static SectionedItemList maps(@NonNull ListTemplate list)
  {
    final List<SectionedItemList> sections = list.getSectionedLists();
    return sections.size() == 1 ? sections.get(0) : sections.get(1);
  }

  @NonNull
  private static List<Row> controls(@NonNull ListTemplate list)
  {
    final List<Row> rows = new ArrayList<>();
    for (final Item item : list.getSectionedLists().get(0).getItemList().getItems())
      rows.add((Row) item);
    return rows;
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
    final List<String> titles = new ArrayList<>();
    for (final Item item : section.getItemList().getItems())
      titles.add(text(((Row) item).getTitle()));
    return titles;
  }

  @NonNull
  private static Row row(@NonNull ListTemplate list, @NonNull String title)
  {
    for (final SectionedItemList section : list.getSectionedLists())
    {
      for (final Item item : section.getItemList().getItems())
      {
        if (title.equals(text(((Row) item).getTitle())))
          return (Row) item;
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
