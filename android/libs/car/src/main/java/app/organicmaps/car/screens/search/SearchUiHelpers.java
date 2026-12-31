package app.organicmaps.car.screens.search;

import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.TextUtils;
import androidx.annotation.NonNull;
import androidx.car.app.CarContext;
import androidx.car.app.model.CarColor;
import androidx.car.app.model.DistanceSpan;
import androidx.car.app.model.ForegroundCarColorSpan;
import app.organicmaps.car.R;
import app.organicmaps.car.util.Colors;
import app.organicmaps.sdk.car.RoutingHelpers;
import app.organicmaps.sdk.search.SearchResult;
import java.util.function.IntConsumer;

public final class SearchUiHelpers
{
  private static final String DELIMITER = " • ";

  // Keep the original result indexes for taps, even when the host only has room for part of the list.
  static void forEachVisibleResult(@NonNull SearchResult[] results, int limit, @NonNull IntConsumer show)
  {
    int last = Math.min(results.length, limit) - 1;
    if (last < 0)
      return;

    for (int i = 0; i < last; ++i)
      show.accept(i);

    if (limit > 1 && limit < results.length && results[0].isBookmark)
    {
      // Bookmarks and suggestions can fill the host's list before the first map result.
      for (int i = last; i < results.length; ++i)
      {
        if (results[i].isBookmark || results[i].type != SearchResult.TYPE_RESULT)
          continue;
        last = i;
        break;
      }
    }

    show.accept(last);
  }

  @NonNull
  public static CharSequence concatenateStrings(@NonNull CharSequence... data)
  {
    final SpannableStringBuilder result = new SpannableStringBuilder();
    for (final CharSequence str : data)
    {
      if (TextUtils.isEmpty(str))
        continue;
      if (result.length() != 0)
        result.append(DELIMITER);
      result.append(str);
    }

    return result;
  }

  @NonNull
  public static CharSequence getDistanceText(@NonNull SearchResult searchResult)
  {
    if (!searchResult.description.distance.isValid())
      return "";

    final SpannableStringBuilder distance = new SpannableStringBuilder(" ");
    distance.setSpan(DistanceSpan.create(RoutingHelpers.createDistance(searchResult.description.distance)), 0, 1,
                     Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
    distance.setSpan(ForegroundCarColorSpan.create(Colors.DISTANCE), 0, 1, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
    return distance;
  }

  @NonNull
  public static CharSequence getOpeningHoursText(@NonNull CarContext carContext, @NonNull SearchResult searchResult)
  {
    final SpannableStringBuilder result = new SpannableStringBuilder();

    String text = "";
    CarColor color = Colors.DEFAULT;
    switch (searchResult.description.openNow)
    {
    case SearchResult.OPEN_NOW_YES:
      if (searchResult.description.minutesUntilClosed < 60) // less than 1 hour
      {
        final String time = searchResult.description.minutesUntilClosed + " " + carContext.getString(R.string.minute);
        text = carContext.getString(R.string.closes_in, time);
        color = Colors.OPENING_HOURS_CLOSES_SOON;
      }
      else
      {
        text = carContext.getString(R.string.editor_time_open);
        color = Colors.OPENING_HOURS_OPEN;
      }
      break;
    case SearchResult.OPEN_NOW_NO:
      if (searchResult.description.minutesUntilOpen < 60) // less than 1 hour
      {
        final String time = searchResult.description.minutesUntilOpen + " " + carContext.getString(R.string.minute);
        text = carContext.getString(R.string.opens_in, time);
      }
      else
        text = carContext.getString(R.string.closed);
      color = Colors.OPENING_HOURS_CLOSED;
      break;
    }

    result.append(text);
    result.setSpan(ForegroundCarColorSpan.create(color), 0, result.length(), Spanned.SPAN_INCLUSIVE_EXCLUSIVE);

    return result;
  }
}
