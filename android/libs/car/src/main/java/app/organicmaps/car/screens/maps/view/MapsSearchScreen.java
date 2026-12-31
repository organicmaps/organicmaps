package app.organicmaps.car.screens.maps.view;

import android.text.TextUtils;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.CarContext;
import androidx.car.app.model.Action;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.SearchTemplate;
import androidx.car.app.model.Template;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.R;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.screens.BaseScreen;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.search.MapSearchListener;
import app.organicmaps.sdk.search.SearchEngine;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

/** Finds maps by the names of places in them, like the search of the phone downloader. */
final class MapsSearchScreen extends BaseScreen implements SearchTemplate.SearchCallback, MapSearchListener
{
  static final String MARKER = MapsSearchScreen.class.getSimpleName();

  @NonNull
  private final MapsViewer mViewer;
  private final int mMaxResults;
  @NonNull
  private String mQuery = "";
  private long mTimestamp;
  /** {@code null} until the first results of the query arrive. */
  @Nullable
  private List<Result> mResults;
  private int mSubscriptionSlot = 0;

  @NonNull
  private final MapManager.StorageCallback mStorageCallback = new MapManager.StorageCallback() {
    @Override
    public void onStatusChanged(@NonNull List<MapManager.StorageCallbackData> data)
    {
      invalidate();
    }

    @Override
    public void onProgress(String countryId, MapManager.Progress progress)
    {}
  };

  MapsSearchScreen(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext, @NonNull MapsViewer viewer,
                   int maxResults)
  {
    super(carContext, organicMapsContext);
    setMarker(MARKER);
    mViewer = viewer;
    mMaxResults = maxResults;
  }

  @Override
  public void onCreate(@NonNull LifecycleOwner owner)
  {
    super.onCreate(owner);
    SearchEngine.INSTANCE.addMapListener(this);
  }

  @Override
  public void onResume(@NonNull LifecycleOwner owner)
  {
    super.onResume(owner);
    if (mSubscriptionSlot == 0)
      mSubscriptionSlot = MapManager.nativeSubscribe(mStorageCallback);
  }

  @Override
  public void onPause(@NonNull LifecycleOwner owner)
  {
    super.onPause(owner);
    if (mSubscriptionSlot != 0)
    {
      MapManager.nativeUnsubscribe(mSubscriptionSlot);
      mSubscriptionSlot = 0;
    }
  }

  @Override
  public void onDestroy(@NonNull LifecycleOwner owner)
  {
    super.onDestroy(owner);
    SearchEngine.INSTANCE.removeMapListener(this);
  }

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
    final SearchTemplate.Builder builder =
        new SearchTemplate.Builder(this)
            .setHeaderAction(Action.BACK)
            .setSearchHint(getCarContext().getString(R.string.downloader_search_field_hint))
            .setInitialSearchText(mQuery)
            .setShowKeyboardByDefault(mQuery.isEmpty());
    if (mQuery.isEmpty())
      return builder.build();
    if (mResults == null)
      return builder.setLoading(true).build();

    final boolean isNavigating = RoutingController.get().isNavigating();
    final ItemList.Builder list =
        new ItemList.Builder().setNoItemsMessage(getCarContext().getString(R.string.search_not_found));
    for (final Result result : mResults.subList(0, Math.min(mResults.size(), mMaxResults)))
    {
      final CountryItem item = CountryItem.fill(result.countryId());
      list.addItem(mViewer.createSearchRow(item, getDetails(item, result.matchedString()), isNavigating, this::finish));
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
    if (mQuery.isEmpty())
    {
      mResults = null;
      invalidate();
      return;
    }
    // The results update the template: car hosts may close the keyboard on every template update.
    SearchEngine.searchMaps(getCarContext(), mQuery, mTimestamp);
  }

  @Override
  public void onSearchSubmitted(@NonNull String searchText)
  {
    onSearchTextChanged(searchText);
    invalidate();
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
      if (countryIds.add(result.countryId()))
        mResults.add(result);
    }
    invalidate();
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
