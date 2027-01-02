package app.organicmaps.car.screens.search;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.clearInvocations;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.verifyNoMoreInteractions;

import androidx.car.app.AppManager;
import androidx.car.app.ScreenManager;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.SearchTemplate;
import androidx.car.app.suggestion.SuggestionManager;
import androidx.car.app.testing.TestCarContext;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.screens.MapScreen;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.search.SearchEngine;
import app.organicmaps.sdk.search.SearchRecents;
import app.organicmaps.sdk.util.log.Logger;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(shadows = {SearchHistoryTest.Sdk.class, SearchHistoryTest.Recents.class, SearchHistoryTest.Engine.class})
public class SearchHistoryTest
{
  @Test
  public void disabledHistoryOpensSearchWithoutAHistoryPrompt()
  {
    try (var config = mockStatic(app.organicmaps.sdk.util.Config.class); var logger = mockStatic(Logger.class))
    {
      config.when(app.organicmaps.sdk.util.Config::isSearchHistoryEnabled).thenReturn(false);
      var context = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
      context.overrideCarService(ConstraintManager.class, mock(ConstraintManager.class));
      var screen = new SearchScreen.Builder(context, mock(OrganicMaps.class), mock(Renderer.class)).build();
      var template = (SearchTemplate) screen.onGetTemplate();
      assertTrue(template.isShowKeyboardByDefault());
      assertFalse(template.isLoading());
      assertNull(template.getItemList());
    }
  }

  @Test
  public void clearingHistoryRemovesSuggestionsFromConnectedHosts()
  {
    try (var logger = mockStatic(Logger.class))
    {
      var context = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
      var suggestions = mock(SuggestionManager.class);
      context.overrideCarService(SuggestionManager.class, suggestions);
      var app = mock(AppManager.class);
      context.overrideCarService(AppManager.class, app);
      context.overrideCarService(ConstraintManager.class, mock(ConstraintManager.class));
      var lifecycle = context.getLifecycleOwner().mRegistry;
      lifecycle.setCurrentState(Lifecycle.State.RESUMED);
      var screens = context.getCarService(ScreenManager.class);
      var maps = mock(OrganicMaps.class);
      var renderer = mock(Renderer.class);
      screens.push(new MapScreen(context, maps, renderer));
      screens.push(new SearchScreen.Builder(context, maps, renderer).build());
      clearInvocations(app);
      SearchRecents.clear();
      verify(suggestions).updateSuggestions(List.of());
      verify(app).invalidate();
      lifecycle.setCurrentState(Lifecycle.State.DESTROYED);
      SearchRecents.clear();
      verifyNoMoreInteractions(suggestions);
    }
  }

  @Implements(OrganicMaps.class)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }

  @Implements(SearchRecents.class)
  public static class Recents
  {
    @Implementation
    protected static void nativeClear()
    {}
  }

  @Implements(SearchEngine.class)
  public static class Engine
  {
    @Implementation
    public void cancel()
    {}
  }
}
