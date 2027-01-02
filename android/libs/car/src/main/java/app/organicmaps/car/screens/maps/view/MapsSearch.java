package app.organicmaps.car.screens.maps.view;

import android.text.TextUtils;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.Screen;
import androidx.car.app.model.Action;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.SearchTemplate;
import androidx.lifecycle.DefaultLifecycleObserver;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.R;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.search.MapSearchListener;
import app.organicmaps.sdk.search.SearchEngine;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;
import java.util.function.BooleanSupplier;

/**
 * The Search tab: suggests the nearby maps and finds maps by the names of places in them, like the search of the
 * phone downloader.
 */
final class MapsSearch implements SearchTemplate.SearchCallback, MapSearchListener, DefaultLifecycleObserver
{
  @NonNull
  private final Screen mScreen;
  @NonNull
  private final MapsViewer mViewer;
  private final int mMaxResults;
  @NonNull
  private String mQuery = "";
  private long mTimestamp;
  /** {@code null} until the first results of the query arrive. */
  @Nullable
  private List<Result> mResults;

  /**
   * @param screen shows the tab and subscribes to the search results while it exists.
   * @param viewer creates the Search rows and handles their actions.
   */
  MapsSearch(@NonNull Screen screen, @NonNull MapsViewer viewer, int maxResults)
  {
    mScreen = screen;
    mViewer = viewer;
    mMaxResults = maxResults;
    screen.getLifecycle().addObserver(this);
  }

  @Override
  public void onCreate(@NonNull LifecycleOwner owner)
  {
    SearchEngine.INSTANCE.addMapListener(this);
  }

  @Override
  public void onDestroy(@NonNull LifecycleOwner owner)
  {
    SearchEngine.INSTANCE.removeMapListener(this);
  }

  /** Tab contents ignore the header, so the template has none. */
  @NonNull
  SearchTemplate buildTemplate()
  {
    return buildTemplate(false);
  }

  @NonNull
  SearchTemplate buildStandaloneTemplate()
  {
    return buildTemplate(true);
  }

  @NonNull
  private SearchTemplate buildTemplate(boolean standalone)
  {
    // The keyboard would hide the suggestions whenever the tab is opened.
    final SearchTemplate.Builder builder =
        new SearchTemplate.Builder(this)
            .setSearchHint(mScreen.getCarContext().getString(R.string.downloader_search_field_hint))
            .setInitialSearchText(mQuery)
            .setShowKeyboardByDefault(false);
    if (standalone)
      builder.setHeaderAction(Action.BACK);
    final boolean isNavigating = RoutingController.get().isNavigating();
    final String query = mQuery;
    final long timestamp = mTimestamp;
    final BooleanSupplier isCurrent = () -> mQuery.equals(query) && mTimestamp == timestamp;
    if (mQuery.isEmpty())
    {
      final List<CountryItem> nearMe = mViewer.loadNearMe();
      if (nearMe.isEmpty())
        return builder.build();
      final ItemList.Builder list = new ItemList.Builder();
      for (final CountryItem item : nearMe.subList(0, Math.min(nearMe.size(), mMaxResults)))
        list.addItem(mViewer.createSearchRow(item, null, isNavigating, isCurrent));
      return builder.setItemList(list.build()).build();
    }
    if (mResults == null)
      return builder.setLoading(true).build();

    final ItemList.Builder list =
        new ItemList.Builder().setNoItemsMessage(mScreen.getCarContext().getString(R.string.search_not_found));
    for (final Result result : mResults)
    {
      final CountryItem item = CountryItem.fill(result.countryId());
      list.addItem(mViewer.createSearchRow(item, getDetails(item, result.matchedString()), isNavigating, isCurrent));
    }
    return builder.setItemList(list.build()).build();
  }

  @Override
  public void onSearchTextChanged(@NonNull String searchText)
  {
    if (mQuery.equals(searchText))
      return;
    mQuery = searchText;
    mTimestamp = System.nanoTime();
    // The results of the previous query must not be shown for the new one.
    mResults = null;
    if (mQuery.isEmpty())
    {
      mScreen.invalidate();
      return;
    }
    // The results update the template: car hosts may close the keyboard on every template update.
    SearchEngine.searchMaps(mScreen.getCarContext(), mQuery, mTimestamp);
  }

  @Override
  public void onSearchSubmitted(@NonNull String searchText)
  {
    onSearchTextChanged(searchText);
    mScreen.invalidate();
  }

  @Override
  public void onMapSearchResults(@NonNull Result[] results, long timestamp, boolean isLast)
  {
    if (timestamp != mTimestamp)
      return;
    // Many places of one map are found: keep its best match to save the few rows of car lists.
    final Set<String> countryIds = new HashSet<>();
    mResults = new ArrayList<>(results.length);
    for (final Result result : results)
    {
      if (mResults.size() == mMaxResults)
        break;
      if (countryIds.add(result.countryId()))
        mResults.add(result);
    }
    mScreen.invalidate();
  }

  @Override
  public void onResume(@NonNull LifecycleOwner owner)
  {
    if (!mQuery.isEmpty() && mResults == null)
    {
      mTimestamp = System.nanoTime();
      SearchEngine.searchMaps(mScreen.getCarContext(), mQuery, mTimestamp);
    }
  }

  /** The found place and the country tell apart the maps with similar names. */
  @NonNull
  private static String getDetails(@NonNull CountryItem item, @Nullable String matchedName)
  {
    final List<String> details = new ArrayList<>(2);
    if (!TextUtils.isEmpty(matchedName) && !matchedName.equals(item.name))
      details.add(matchedName);
    if (!TextUtils.isEmpty(item.topmostParentName) && !item.topmostParentName.equals(item.name))
      details.add(item.topmostParentName);
    return TextUtils.join(" • ", details);
  }
}
