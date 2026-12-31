package app.organicmaps.search;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import app.organicmaps.sdk.search.Popularity;
import app.organicmaps.sdk.search.SearchResult;
import app.organicmaps.sdk.util.Distance;
import org.junit.Test;

public class SearchFragmentTest
{
  @Test
  public void keepBookmarkRowsOnSubmitUnlessThereIsAMapResult()
  {
    final SearchResult.Description description =
        new SearchResult.Description("", "", Distance.EMPTY, "", SearchResult.OPEN_NOW_UNKNOWN, 0, 0, false);
    final SearchResult bookmark =
        new SearchResult("Cafe", description, 1, 2, new int[0], new int[0], Popularity.defaultInstance(), true);
    final SearchResult place =
        new SearchResult("Cafe", description, 1, 2, new int[0], new int[0], Popularity.defaultInstance(), false);
    final SearchResult suggestion = new SearchResult("Cafe", "Cafe ", 0, 0, new int[0], new int[0]);

    assertFalse(SearchFragment.hasOnlyBookmarkResults(null));
    assertFalse(SearchFragment.hasOnlyBookmarkResults(new SearchResult[0]));
    assertFalse(SearchFragment.hasOnlyBookmarkResults(new SearchResult[] {suggestion}));
    assertTrue(SearchFragment.hasOnlyBookmarkResults(new SearchResult[] {bookmark}));
    assertTrue(SearchFragment.hasOnlyBookmarkResults(new SearchResult[] {bookmark, bookmark, suggestion}));
    assertFalse(SearchFragment.hasOnlyBookmarkResults(new SearchResult[] {bookmark, suggestion, place}));
    assertFalse(SearchFragment.hasOnlyBookmarkResults(new SearchResult[] {place, bookmark}));
  }
}
