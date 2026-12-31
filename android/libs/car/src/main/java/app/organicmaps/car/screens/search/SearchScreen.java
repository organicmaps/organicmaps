package app.organicmaps.car.screens.search;

import android.text.TextUtils;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.CarContext;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.Action;
import androidx.car.app.model.ActionStrip;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.Row;
import androidx.car.app.model.SearchTemplate;
import androidx.car.app.model.Template;
import androidx.core.graphics.drawable.IconCompat;
import androidx.lifecycle.Lifecycle;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.R;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.car.screens.BaseMapScreen;
import app.organicmaps.sdk.search.SearchEngine;
import app.organicmaps.sdk.search.SearchListener;
import app.organicmaps.sdk.search.SearchRecents;
import app.organicmaps.sdk.search.SearchResult;
import app.organicmaps.sdk.util.Language;

public class SearchScreen extends BaseMapScreen implements SearchTemplate.SearchCallback, SearchListener
{
  private final int MAX_RESULTS_SIZE;

  @NonNull
  private String mQuery;
  @NonNull
  private String mLocale;
  private long mSearchTimestamp;

  @Nullable
  private ItemList mResults = null;

  private SearchScreen(@NonNull Builder builder)
  {
    super(builder.mCarContext, builder.mOrganicMapsContext, builder.mSurfaceRenderer);
    final ConstraintManager constraintManager = getCarContext().getCarService(ConstraintManager.class);
    MAX_RESULTS_SIZE = constraintManager.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST);

    mLocale = builder.mLocale;
    mQuery = builder.mQuery;
  }

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
    final SearchTemplate.Builder builder = new SearchTemplate.Builder(this);
    builder.setHeaderAction(Action.BACK);
    builder.setShowKeyboardByDefault(false);
    if (mQuery.isEmpty() && mResults == null)
    {
      if (!loadRecents())
        builder.setShowKeyboardByDefault(true);
    }
    if (!mQuery.isEmpty() && mResults != null && !mResults.getItems().isEmpty())
      builder.setActionStrip(createActionStrip());
    if (mResults == null)
      builder.setLoading(true);
    else
      builder.setItemList(mResults);
    builder.setInitialSearchText(mQuery);
    builder.setSearchHint(getCarContext().getString(R.string.search));
    return builder.build();
  }

  @Override
  public void onSearchTextChanged(@NonNull String searchText)
  {
    if (mQuery.equals(searchText))
      return;
    mQuery = searchText;
    mLocale = Language.getKeyboardLocale(getCarContext());

    SearchEngine.INSTANCE.cancel();
    mResults = null;
    if (mQuery.isEmpty())
    {
      mSearchTimestamp = 0;
      invalidate();
      return;
    }

    startSearch();
  }

  private void startSearch()
  {
    final MapObject location = getLocationHelper().getMyPosition();
    final boolean hasLocation = location != null;
    final double lat = hasLocation ? location.getLat() : 0;
    final double lon = hasLocation ? location.getLon() : 0;

    // Don't push a template on every keystroke: car hosts may close the keyboard and search box, and the first query
    // could replace the list with a loading template. onResultsUpdate() publishes the new results.
    mSearchTimestamp = System.nanoTime();
    SearchEngine.INSTANCE.search(getCarContext(), mQuery, false, mSearchTimestamp, hasLocation, lat, lon);
  }

  @Override
  public void onSearchSubmitted(@NonNull String searchText)
  {
    onSearchTextChanged(searchText);
    invalidate();
  }

  @Override
  public void onStart(@NonNull LifecycleOwner owner)
  {
    super.onStart(owner);
    SearchEngine.INSTANCE.addListener(this);
  }

  @Override
  public void onResume(@NonNull LifecycleOwner owner)
  {
    super.onResume(owner);
    // The outgoing screen cancels its search between this screen’s start and resume.
    if (!mQuery.isEmpty())
      startSearch();
  }

  @Override
  public void onStop(@NonNull LifecycleOwner owner)
  {
    super.onStop(owner);
    mSearchTimestamp = 0;
    mResults = null;
    SearchEngine.INSTANCE.removeListener(this);
    SearchEngine.INSTANCE.cancel();
  }

  @Override
  public void onResultsUpdate(@NonNull SearchResult[] results, long timestamp)
  {
    if (timestamp != mSearchTimestamp)
      return;
    final ItemList.Builder builder = new ItemList.Builder();
    builder.setNoItemsMessage(getCarContext().getString(R.string.search_not_found));
    final int resultsSize = Math.min(results.length, MAX_RESULTS_SIZE);
    for (int i = 0; i < resultsSize; i++)
      builder.addItem(createResultItem(results, i));
    mResults = builder.build();
    invalidate();
  }

  @NonNull
  private Row createResultItem(@NonNull SearchResult[] results, int resultIndex)
  {
    final SearchResult result = results[resultIndex];
    final Row.Builder builder = new Row.Builder();
    if (result.type == SearchResult.TYPE_RESULT)
    {
      final String title = result.getTitle(getCarContext());
      final CharSequence description =
          SearchUiHelpers.concatenateStrings(SearchUiHelpers.getDistanceText(result), result.description.description,
                                             SearchUiHelpers.getOpeningHoursText(getCarContext(), result));
      final String region = result.description.region;
      builder.setTitle(title);
      if (!TextUtils.isEmpty(description))
        builder.addText(description);
      if (!TextUtils.isEmpty(region))
        builder.addText(region);
      builder.setOnClickListener(() -> {
        if (!canUseResults())
          return;
        if (SearchEngine.INSTANCE.getCachedResults() != results)
        {
          mResults = null;
          startSearch();
          invalidate();
          return;
        }
        SearchRecents.add(title, getCarContext());
        SearchEngine.INSTANCE.cancel();
        SearchEngine.INSTANCE.selectResult(resultIndex);
      });
    }
    else
    {
      builder.setBrowsable(true);
      builder.setTitle(result.suggestion);
      builder.setImage(
          new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), R.drawable.ic_search)).build());
      builder.setOnClickListener(() -> onSearchSubmitted(result.suggestion));
    }
    return builder.build();
  }

  private boolean loadRecents()
  {
    final CarIcon iconRecent =
        new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), R.drawable.ic_search_recent)).build();

    final ItemList.Builder builder = new ItemList.Builder();
    builder.setNoItemsMessage(getCarContext().getString(R.string.search_history_text));
    SearchRecents.refresh();
    final int recentsSize = Math.min(SearchRecents.getSize(), MAX_RESULTS_SIZE);
    for (int i = 0; i < recentsSize; ++i)
    {
      final Row.Builder itemBuilder = new Row.Builder();
      final String title = SearchRecents.get(i);
      itemBuilder.setTitle(title);
      itemBuilder.setImage(iconRecent);
      itemBuilder.setOnClickListener(() -> onSearchSubmitted(title));
      builder.addItem(itemBuilder.build());
    }
    mResults = builder.build();

    return recentsSize != 0;
  }

  @NonNull
  private ActionStrip createActionStrip()
  {
    final Action.Builder builder = new Action.Builder();
    builder.setIcon(
        new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), R.drawable.ic_show_on_map)).build());
    builder.setOnClickListener(() -> {
      if (canUseResults())
        getScreenManager().push(
            new SearchOnMapScreen.Builder(getCarContext(), getOrganicMapsContext(), getSurfaceRenderer())
                .setQuery(mQuery)
                .setLocale(mLocale)
                .build());
    });

    return new ActionStrip.Builder().addAction(builder.build()).build();
  }

  private boolean canUseResults()
  {
    // The host can deliver an old tap after the driver cleared the query or left this screen.
    return !mQuery.isEmpty() && mResults != null && getLifecycle().getCurrentState().isAtLeast(Lifecycle.State.RESUMED);
  }

  /**
   * A builder of {@link SearchScreen}.
   */
  public static final class Builder
  {
    @NonNull
    private final CarContext mCarContext;
    @NonNull
    private final OrganicMaps mOrganicMapsContext;
    @NonNull
    private final Renderer mSurfaceRenderer;

    @NonNull
    private String mQuery = "";
    @NonNull
    private String mLocale;

    public Builder(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext,
                   @NonNull Renderer surfaceRenderer)
    {
      mCarContext = carContext;
      mOrganicMapsContext = organicMapsContext;
      mSurfaceRenderer = surfaceRenderer;

      mLocale = Language.getKeyboardLocale(mCarContext);
    }

    @NonNull
    public Builder setQuery(@NonNull String query)
    {
      mQuery = query;
      return this;
    }

    public Builder setLocale(@NonNull String locale)
    {
      mLocale = locale;
      return this;
    }

    @NonNull
    public SearchScreen build()
    {
      return new SearchScreen(this);
    }
  }
}
