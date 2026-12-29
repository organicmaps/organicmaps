package app.organicmaps.search;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.CALLS_REAL_METHODS;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.when;
import static org.mockito.Mockito.withSettings;

import android.app.Application;
import android.view.View;
import androidx.fragment.app.FragmentActivity;
import app.organicmaps.sdk.search.SearchRecents;
import app.organicmaps.widget.SearchToolbarController;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 28, shadows = SearchHistoryFragmentTest.Recents.class)
public class SearchHistoryFragmentTest
{
  @Test
  public void clearingWhileStoppedUpdatesTheExistingHistoryTab()
  {
    try (var config = mockStatic(app.organicmaps.sdk.util.Config.class);
         var activity = Robolectric.buildActivity(FragmentActivity.class).setup())
    {
      config.when(app.organicmaps.sdk.util.Config::isSearchHistoryEnabled).thenReturn(true);
      var parent = mock(SearchFragment.class);
      when(parent.requireController()).thenReturn(mock(SearchToolbarController.class));
      var history =
          mock(SearchHistoryFragment.class, withSettings().useConstructor().defaultAnswer(CALLS_REAL_METHODS));
      doReturn(parent).when(history).getParentFragment();
      activity.get().getSupportFragmentManager().beginTransaction().add(android.R.id.content, history).commitNow();
      assertEquals(View.VISIBLE, history.requirePlaceholder().getVisibility());
      SearchRecents.add("Cabin", activity.get());
      assertEquals(2, history.getRecyclerView().getAdapter().getItemCount());
      assertEquals(View.GONE, history.requirePlaceholder().getVisibility());

      activity.pause().stop();
      SearchRecents.setEnabled(false);
      config.verify(() -> app.organicmaps.sdk.util.Config.setSearchHistoryEnabled(false));
      activity.restart().start().resume();

      assertEquals(0, history.getRecyclerView().getAdapter().getItemCount());
      assertEquals(View.VISIBLE, history.requirePlaceholder().getVisibility());
    }
  }

  @Test
  public void enablingHistoryDiscardsLegacyTitles()
  {
    try (var config = mockStatic(app.organicmaps.sdk.util.Config.class))
    {
      Recents.title = "Cabin";
      config.when(app.organicmaps.sdk.util.Config::isSearchHistoryEnabled).thenReturn(false);
      SearchRecents.setEnabled(true);
      config.verify(() -> app.organicmaps.sdk.util.Config.setSearchHistoryEnabled(true));
      config.when(app.organicmaps.sdk.util.Config::isSearchHistoryEnabled).thenReturn(true);
      SearchRecents.refresh();
      assertEquals(0, SearchRecents.getSize());
    }
  }

  @Implements(SearchRecents.class)
  public static class Recents
  {
    private static String title;

    @Implementation
    protected static void nativeAdd(String locale, String query)
    {
      title = query;
    }

    @Implementation
    protected static void nativeGetList(List<String> queries)
    {
      if (title != null)
        queries.add(title);
    }

    @Implementation
    protected static void nativeClear()
    {
      title = null;
    }
  }
}
