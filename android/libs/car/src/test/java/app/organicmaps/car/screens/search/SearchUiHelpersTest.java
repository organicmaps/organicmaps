package app.organicmaps.car.screens.search;

import static org.junit.Assert.assertEquals;

import androidx.car.app.testing.TestCarContext;
import app.organicmaps.car.R;
import app.organicmaps.sdk.search.Popularity;
import app.organicmaps.sdk.search.SearchResult;
import app.organicmaps.sdk.util.Distance;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
public class SearchUiHelpersTest
{
  @Test
  @Config(qualifiers = "ar-rEG")
  public void closingCountdownUsesLocalizedDigits()
  {
    final TestCarContext context = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    final SearchResult.Description description =
        new SearchResult.Description("", "", Distance.EMPTY, "", SearchResult.OPEN_NOW_YES, 0, 5, false);
    final SearchResult result =
        new SearchResult("", description, 0, 0, new int[0], new int[0], Popularity.defaultInstance());

    final String time = "٥ " + context.getString(app.organicmaps.sdk.R.string.minute);
    assertEquals(context.getString(R.string.closes_in, time),
                 SearchUiHelpers.getOpeningHoursText(context, result).toString());
  }
}
