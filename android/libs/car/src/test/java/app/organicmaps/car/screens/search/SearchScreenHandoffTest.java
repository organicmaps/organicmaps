package app.organicmaps.car.screens.search;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.when;

import android.content.Context;
import androidx.car.app.AppManager;
import androidx.car.app.OnDoneCallback;
import androidx.car.app.ScreenManager;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.model.Row;
import androidx.car.app.model.SearchTemplate;
import androidx.car.app.navigation.model.MapWithContentTemplate;
import androidx.car.app.testing.TestCarContext;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.sdk.Map;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.search.Popularity;
import app.organicmaps.sdk.search.SearchEngine;
import app.organicmaps.sdk.search.SearchRecents;
import app.organicmaps.sdk.search.SearchResult;
import app.organicmaps.sdk.util.Distance;
import app.organicmaps.sdk.util.Language;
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
@Config(sdk = 34, application = android.app.Application.class,
        shadows = {SearchScreenHandoffTest.Sdk.class, SearchScreenHandoffTest.Search.class,
                   SearchScreenHandoffTest.Locale.class})
public class SearchScreenHandoffTest
{
  private TestCarContext mContext;
  private SearchScreen mSearch;

  @Before
  public void showSearch()
  {
    Search.timestamp = 0;
    Search.query = null;
    Search.selected = -1;
    Search.shown = -1;

    mContext = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    mContext.overrideCarService(AppManager.class, mock(AppManager.class));
    final ConstraintManager limits = mock(ConstraintManager.class);
    when(limits.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST)).thenReturn(5);
    when(limits.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_PLACE_LIST)).thenReturn(5);
    mContext.overrideCarService(ConstraintManager.class, limits);
    final OrganicMaps sdk = mock(OrganicMaps.class);
    when(sdk.getLocationHelper()).thenReturn(mock(LocationHelper.class));
    mSearch = new SearchScreen.Builder(mContext, sdk, mock(Renderer.class)).setQuery("coffee").build();
    mContext.getLifecycleOwner().getRegistry().setCurrentState(Lifecycle.State.RESUMED);
    mContext.getCarService(ScreenManager.class).push(mSearch);
  }

  @After
  public void closeSearch()
  {
    mContext.getLifecycleOwner().getRegistry().setCurrentState(Lifecycle.State.DESTROYED);
  }

  @Test
  public void resumingRestartsOwnQuery()
  {
    final ScreenManager stack = mContext.getCarService(ScreenManager.class);
    final long firstRequest = Search.timestamp;
    final SearchResult coffee = new SearchResult("Cafe", "Cafe", 0, 0, new int[0], new int[0]);
    SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {coffee}, firstRequest);
    assertEquals("Cafe", firstTitle(mSearch));

    stack.push(new SearchOnMapScreen.Builder(mContext, mSearch.getOrganicMapsContext(), mock(Renderer.class))
                   .setQuery("hotel")
                   .build());
    final SearchResult hotel = new SearchResult("Hotel", "Hotel", 0, 0, new int[0], new int[0]);
    final long mapRequest = Search.timestamp;
    assertTrue(mapRequest > firstRequest);
    SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {hotel}, mapRequest);
    stack.pop();
    assertTrue(Search.timestamp > mapRequest);
    assertEquals("coffee", Search.query);
    SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {hotel}, firstRequest);
    assertTrue(((SearchTemplate) mSearch.onGetTemplate()).isLoading());
    SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {coffee}, Search.timestamp);
    assertEquals("Cafe", firstTitle(mSearch));
  }

  @Test
  public void clearingTheQueryInvalidatesThePreviousRowsAndMapAction()
  {
    final long request = Search.timestamp;
    SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {result("Cafe")}, request);
    final SearchTemplate template = (SearchTemplate) mSearch.onGetTemplate();
    final Row row = (Row) template.getItemList().getItems().get(0);
    mSearch.onSearchTextChanged("");
    SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[0], request + 1);
    row.getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
    assertEquals(-1, Search.selected);
    assertEquals(request, Search.timestamp);
    template.getActionStrip().getActions().get(0).getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
    assertEquals(mSearch, mContext.getCarService(ScreenManager.class).getTop());
  }

  @Test
  public void obsoleteTapRefreshesTheQueryAndOnlyTheCurrentRowIsSelected()
  {
    final SearchResult coffee = result("Cafe");
    SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {coffee}, Search.timestamp);
    final Row old = (Row) ((SearchTemplate) mSearch.onGetTemplate()).getItemList().getItems().get(0);
    final long previous = Search.timestamp;
    SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[0], previous + 1);
    try (MockedStatic<SearchRecents> ignored = mockStatic(SearchRecents.class))
    {
      old.getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
      assertEquals(-1, Search.selected);
      assertTrue(Search.timestamp > previous);
      assertTrue(((SearchTemplate) mSearch.onGetTemplate()).isLoading());
      SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {coffee}, Search.timestamp);
      final Row current = (Row) ((SearchTemplate) mSearch.onGetTemplate()).getItemList().getItems().get(0);
      current.getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
      assertEquals(0, Search.selected);
    }
  }

  @Test
  public void interactiveSearchRefreshesAnObsoleteTapAndShowsTheCurrentResult()
  {
    final SearchOnMapScreen screen =
        new SearchOnMapScreen.Builder(mContext, mSearch.getOrganicMapsContext(), mock(Renderer.class))
            .setQuery("coffee")
            .build();
    mContext.getCarService(ScreenManager.class).push(screen);

    try (MockedStatic<Map> map = mockStatic(Map.class);
         MockedStatic<SearchRecents> recents = mockStatic(SearchRecents.class))
    {
      final long request = Search.timestamp;
      SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {result("Cafe")}, request);
      assertEquals("Cafe", firstMapRow(screen).getTitle().toString());
      final SearchResult updated = result("Cafe next door");
      SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {updated}, request);
      final Row visible = firstMapRow(screen);
      assertEquals("Cafe next door", visible.getTitle().toString());

      SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {result("Hotel")}, request + 1);
      assertEquals("Cafe next door", firstMapRow(screen).getTitle().toString());
      visible.getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
      assertEquals(-1, Search.shown);
      assertTrue(Search.timestamp > request);
      assertEquals("coffee", Search.query);
      assertTrue(mapResults(screen).isLoading());

      SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {updated}, Search.timestamp);
      firstMapRow(screen).getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
      assertEquals(0, Search.shown);
    }
  }

  private static SearchResult result(String title)
  {
    return new SearchResult(title, new SearchResult.Description("", "", Distance.EMPTY, "", 0, 0, 0, false), 1, 2,
                            new int[0], new int[0], Popularity.defaultInstance());
  }

  private static ListTemplate mapResults(SearchOnMapScreen screen)
  {
    return (ListTemplate) ((MapWithContentTemplate) screen.onGetTemplate()).getContentTemplate();
  }

  private static Row firstMapRow(SearchOnMapScreen screen)
  {
    return (Row) mapResults(screen).getSingleList().getItems().get(0);
  }

  private static String firstTitle(SearchScreen screen)
  {
    final SearchTemplate template = (SearchTemplate) screen.onGetTemplate();
    return ((Row) template.getItemList().getItems().get(0)).getTitle().toString();
  }

  @Implements(SearchEngine.class)
  public static class Search
  {
    static int selected;
    static int shown;
    static long timestamp;
    static String query;

    @Implementation
    protected static void nativeSelectResult(int index)
    {
      selected = index;
    }

    @Implementation
    protected static void nativeShowResult(int index)
    {
      shown = index;
    }

    @Implementation
    protected boolean search(Context context, String text, boolean category, long request, boolean hasPosition,
                             double lat, double lon)
    {
      timestamp = request;
      query = text;
      return true;
    }

    @Implementation
    protected void cancel()
    {
      query = null;
    }

    @Implementation
    protected boolean searchInteractive(String text, boolean category, String locale, long request, boolean mapAndTable,
                                        boolean hasPosition, double lat, double lon)
    {
      timestamp = request;
      query = text;
      return true;
    }
  }

  @Implements(OrganicMaps.class)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }

  @Implements(Language.class)
  public static class Locale
  {
    @Implementation
    protected static String getDefaultLocale()
    {
      return "en";
    }
  }
}
