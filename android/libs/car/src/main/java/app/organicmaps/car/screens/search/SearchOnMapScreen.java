package app.organicmaps.car.screens.search;

import android.text.TextUtils;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.CarContext;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.Header;
import androidx.car.app.model.ItemList;
import androidx.car.app.model.ListTemplate;
import androidx.car.app.model.OnClickListener;
import androidx.car.app.model.Row;
import androidx.car.app.model.Template;
import androidx.car.app.navigation.model.MapWithContentTemplate;
import androidx.core.graphics.drawable.IconCompat;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.R;
import app.organicmaps.car.util.UiHelpers;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.car.screens.BaseMapScreen;
import app.organicmaps.sdk.search.SearchEngine;
import app.organicmaps.sdk.search.SearchListener;
import app.organicmaps.sdk.search.SearchRecents;
import app.organicmaps.sdk.search.SearchResult;
import app.organicmaps.sdk.util.Language;
import java.util.ArrayList;
import java.util.List;

public class SearchOnMapScreen extends BaseMapScreen implements SearchListener, SearchResultsScreen
{
  private final int MAX_RESULTS_SIZE;

  @NonNull
  private final String mQuery;
  @NonNull
  private final String mLocale;
  private final boolean mIsCategory;
  @Nullable
  private final OnPlaceSelectedListener mOnPlaceSelected;

  @Nullable
  private ItemList mResults = null;
  @NonNull
  private List<OnClickListener> mResultActions = new ArrayList<>();

  private SearchOnMapScreen(@NonNull Builder builder)
  {
    super(builder.mCarContext, builder.mOrganicMapsContext, builder.mSurfaceRenderer);
    final ConstraintManager constraintManager = getCarContext().getCarService(ConstraintManager.class);
    MAX_RESULTS_SIZE = constraintManager.getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_PLACE_LIST);

    mQuery = builder.mQuery;
    mLocale = builder.mLocale;
    mIsCategory = builder.mIsCategory;
    mOnPlaceSelected = builder.mOnPlaceSelected;
  }

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
    final MapWithContentTemplate.Builder builder = new MapWithContentTemplate.Builder();
    builder.setMapController(UiHelpers.createMapController(getCarContext(), getSurfaceRenderer(), getLocationHelper()));
    builder.setContentTemplate(createResultsListTemplate());
    return builder.build();
  }

  @NonNull
  private ListTemplate createResultsListTemplate()
  {
    final ListTemplate.Builder builder = new ListTemplate.Builder();
    builder.setHeader(createHeader());
    if (mResults == null)
      builder.setLoading(true);
    else
      builder.setSingleList(mResults);

    return builder.build();
  }

  @Override
  public void onResultsUpdate(@NonNull SearchResult[] results, long timestamp)
  {
    if (mResults != null)
      return;

    final ItemList.Builder builder = new ItemList.Builder();
    builder.setNoItemsMessage(getCarContext().getString(R.string.search_not_found));
    final int resultsSize = Math.min(results.length, MAX_RESULTS_SIZE);
    final List<OnClickListener> actions = new ArrayList<>(resultsSize);
    for (int i = 0; i < resultsSize; i++)
    {
      final OnClickListener action = createResultAction(results[i], i);
      builder.addItem(createResultItem(results[i], action));
      actions.add(action);
    }
    mResults = builder.build();
    mResultActions = actions;

    invalidate();
  }

  @Override
  public boolean selectResult(int index)
  {
    if (index < 0 || index >= mResultActions.size())
      return false;
    mResultActions.get(index).onClick();
    return true;
  }

  @NonNull
  private OnClickListener createResultAction(@NonNull SearchResult result, int resultIndex)
  {
    if (result.type != SearchResult.TYPE_RESULT)
      return ()
                 -> getScreenManager().push(new Builder(getCarContext(), getOrganicMapsContext(), getSurfaceRenderer())
                                                .setQuery(result.suggestion)
                                                .setOnPlaceSelected(mOnPlaceSelected)
                                                .build());

    return () ->
    {
      SearchRecents.add(result.getTitle(getCarContext()), getCarContext());
      SearchEngine.INSTANCE.cancel();
      if (mOnPlaceSelected != null)
        mOnPlaceSelected.onPlaceSelected(SearchUiHelpers.toPlace(getCarContext(), result));
      else
        SearchEngine.INSTANCE.showResult(resultIndex);
    };
  }

  @NonNull
  private Row createResultItem(@NonNull SearchResult result, @NonNull OnClickListener action)
  {
    final Row.Builder builder = new Row.Builder();
    if (result.type == SearchResult.TYPE_RESULT)
    {
      final String title = result.getTitle(getCarContext());
      builder.setTitle(title);
      builder.addText(result.description.description);

      final CharSequence openingHours = SearchUiHelpers.getOpeningHoursText(getCarContext(), result);
      final CharSequence distance = SearchUiHelpers.getDistanceText(result);
      final CharSequence openingHoursAndDistanceText = SearchUiHelpers.concatenateStrings(openingHours, distance);
      if (!TextUtils.isEmpty(openingHoursAndDistanceText))
        builder.addText(openingHoursAndDistanceText);
      if (distance.length() == 0)
      {
        // All non-browsable rows must have a distance span attached to either its title or texts
        builder.setBrowsable(true);
      }
    }
    else
    {
      builder.setBrowsable(true);
      builder.setTitle(result.suggestion);
      builder.setImage(
          new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), R.drawable.ic_search)).build());
    }
    builder.setOnClickListener(action);
    return builder.build();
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
    SearchEngine.INSTANCE.cancel();

    final MapObject location = getLocationHelper().getMyPosition();
    final boolean hasLocation = location != null;
    final double lat = hasLocation ? location.getLat() : 0;
    final double lon = hasLocation ? location.getLon() : 0;

    SearchEngine.INSTANCE.searchInteractive(mQuery, mIsCategory, mLocale, System.nanoTime(), true /* isMapAndTable */,
                                            hasLocation, lat, lon);
  }

  @Override
  public void onStop(@NonNull LifecycleOwner owner)
  {
    super.onStop(owner);
    SearchEngine.INSTANCE.removeListener(this);
    SearchEngine.INSTANCE.cancel();
  }

  @NonNull
  private Header createHeader()
  {
    final Header.Builder builder = new Header.Builder();
    builder.setStartHeaderAction(Action.BACK);
    builder.setTitle(mQuery);
    return builder.build();
  }

  /**
   * A builder of {@link SearchOnMapScreen}.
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
    private boolean mIsCategory;
    @Nullable
    private OnPlaceSelectedListener mOnPlaceSelected;

    public Builder(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext,
                   @NonNull Renderer surfaceRenderer)
    {
      mCarContext = carContext;
      mOrganicMapsContext = organicMapsContext;
      mSurfaceRenderer = surfaceRenderer;
      mLocale = Language.getKeyboardLocale(mCarContext);
    }

    public Builder setCategory(@NonNull String category)
    {
      mIsCategory = true;
      mQuery = category;
      return this;
    }

    public Builder setQuery(@NonNull String query)
    {
      mIsCategory = false;
      mQuery = query;
      return this;
    }

    public Builder setLocale(@NonNull String locale)
    {
      mLocale = locale;
      return this;
    }

    /// Replaces opening the place of a chosen result.
    @NonNull
    public Builder setOnPlaceSelected(@Nullable OnPlaceSelectedListener listener)
    {
      mOnPlaceSelected = listener;
      return this;
    }

    @NonNull
    public SearchOnMapScreen build()
    {
      if (mQuery.isEmpty())
        throw new IllegalStateException("Search query is empty");
      return new SearchOnMapScreen(this);
    }
  }
}
