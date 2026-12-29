package app.organicmaps.sdk.search;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;

import android.content.Context;
import app.organicmaps.sdk.util.Config;
import org.junit.Test;

public class SearchRecentsTest
{
  @Test
  public void disabledHistoryIgnoresSelectionsAndReturnsNoSuggestions()
  {
    try (var config = mockStatic(Config.class))
    {
      config.when(Config::isSearchHistoryEnabled).thenReturn(false);
      assertFalse(SearchRecents.add("Private cabin", mock(Context.class)));
      SearchRecents.refresh();
      assertEquals(0, SearchRecents.getSize());
    }
  }
}
