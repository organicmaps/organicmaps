package app.organicmaps.car.screens.search;

import static org.junit.Assert.assertEquals;

import app.organicmaps.sdk.search.Popularity;
import app.organicmaps.sdk.search.SearchResult;
import app.organicmaps.sdk.util.Distance;
import java.util.ArrayList;
import java.util.List;
import org.junit.Test;

public class SearchUiHelpersTest
{
  private static final SearchResult BOOKMARK = place(true);
  private static final SearchResult PLACE = place(false);
  private static final SearchResult SUGGESTION = new SearchResult("Cafe", "Cafe ", 0, 0, new int[0], new int[0]);

  private static SearchResult place(boolean bookmark)
  {
    final SearchResult.Description description =
        new SearchResult.Description("", "", Distance.EMPTY, "", SearchResult.OPEN_NOW_UNKNOWN, 0, 0, false);
    return new SearchResult("Cafe", description, 1, 2, new int[0], new int[0], Popularity.defaultInstance(), bookmark);
  }

  private static List<Integer> visible(int limit, SearchResult... results)
  {
    final List<Integer> indexes = new ArrayList<>();
    SearchUiHelpers.forEachVisibleResult(results, limit, indexes::add);
    return indexes;
  }

  @Test
  public void bookmarkPreviewLeavesRoomForAMapResult()
  {
    assertEquals(List.of(0, 1, 2, 3, 4, 8), visible(6, BOOKMARK, BOOKMARK, BOOKMARK, SUGGESTION, SUGGESTION, SUGGESTION,
                                                    SUGGESTION, SUGGESTION, PLACE));
    assertEquals(List.of(0, 1, 2, 3, 4, 5),
                 visible(6, BOOKMARK, BOOKMARK, BOOKMARK, SUGGESTION, SUGGESTION, SUGGESTION, SUGGESTION, SUGGESTION));
  }

  @Test
  public void ordinaryResultsAndAlreadyVisiblePlacesKeepTheirOrder()
  {
    assertEquals(List.of(0, 1, 2, 3, 4, 5), visible(6, BOOKMARK, PLACE, PLACE, PLACE, PLACE, PLACE, PLACE));
    assertEquals(List.of(0, 1), visible(6, PLACE, BOOKMARK));
    assertEquals(List.of(), visible(6));
  }
}
