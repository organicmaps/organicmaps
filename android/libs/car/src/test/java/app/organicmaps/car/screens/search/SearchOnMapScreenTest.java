package app.organicmaps.car.screens.search;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.anyInt;
import static org.mockito.Mockito.clearInvocations;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import androidx.car.app.AppManager;
import androidx.car.app.ScreenManager;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.navigation.model.MapController;
import androidx.car.app.navigation.model.MapWithContentTemplate;
import androidx.car.app.testing.TestCarContext;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.util.UiHelpers;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.search.Popularity;
import app.organicmaps.sdk.search.SearchEngine;
import app.organicmaps.sdk.search.SearchResult;
import app.organicmaps.sdk.util.Distance;
import app.organicmaps.sdk.util.log.Logger;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(shadows = {SearchOnMapScreenTest.Sdk.class, SearchOnMapScreenTest.Engine.class})
public class SearchOnMapScreenTest
{
  @Test
  public void separateCoordinateBatchesUseOneListTemplate()
  {
    try (var logger = mockStatic(Logger.class); var helpers = mockStatic(UiHelpers.class))
    {
      var context = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
      var app = mock(AppManager.class);
      var limits = mock(ConstraintManager.class);
      when(limits.getContentLimit(anyInt())).thenReturn(6);
      context.overrideCarService(AppManager.class, app);
      context.overrideCarService(ConstraintManager.class, limits);
      var maps = mock(OrganicMaps.class);
      var renderer = mock(Renderer.class);
      var location = mock(LocationHelper.class);
      when(maps.getLocationHelper()).thenReturn(location);
      helpers.when(() -> UiHelpers.createMapController(context, renderer, location))
          .thenReturn(new MapController.Builder().build());
      var lifecycle = context.getLifecycleOwner().mRegistry;
      lifecycle.setCurrentState(Lifecycle.State.RESUMED);
      var screen = new SearchOnMapScreen.Builder(context, maps, renderer).setQuery("geo:52,21 geo:49,2").build();
      context.getCarService(ScreenManager.class).push(screen);
      clearInvocations(app);

      var description =
          new SearchResult.Description("", "", Distance.EMPTY, "", SearchResult.OPEN_NOW_UNKNOWN, 0, 0, false);
      var first =
          new SearchResult("52,21", description, 52, 21, new int[0], new int[0], Popularity.defaultInstance(), false);
      var second =
          new SearchResult("49,2", description, 49, 2, new int[0], new int[0], Popularity.defaultInstance(), false);
      SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {first}, Engine.timestamp);
      SearchEngine.INSTANCE.onResultsUpdate(new SearchResult[] {first, second}, Engine.timestamp);
      verify(app, never()).invalidate();
      SearchEngine.INSTANCE.onResultsEnd(Engine.timestamp);
      verify(app).invalidate();
      var template = (MapWithContentTemplate) screen.onGetTemplate();
      var list = (ListTemplate) template.getContentTemplate();
      assertEquals(2, list.getSingleList().getItems().size());
      lifecycle.setCurrentState(Lifecycle.State.DESTROYED);
    }
  }

  @Implements(OrganicMaps.class)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }

  @Implements(SearchEngine.class)
  public static class Engine
  {
    static long timestamp;

    @Implementation
    public void cancel()
    {}

    @Implementation
    public boolean searchInteractive(String query, boolean category, String locale, long request, boolean mapAndTable,
                                     boolean hasLocation, double lat, double lon)
    {
      timestamp = request;
      return true;
    }
  }
}
