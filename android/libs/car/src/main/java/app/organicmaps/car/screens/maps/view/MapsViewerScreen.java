package app.organicmaps.car.screens.maps.view;

import androidx.activity.OnBackPressedCallback;
import androidx.annotation.NonNull;
import androidx.annotation.VisibleForTesting;
import androidx.car.app.CarContext;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.Tab;
import androidx.car.app.model.TabContents;
import androidx.car.app.model.TabTemplate;
import androidx.car.app.model.Template;
import androidx.core.graphics.drawable.IconCompat;
import app.organicmaps.car.R;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.screens.BaseScreen;
import java.util.EnumMap;
import java.util.Map;
import java.util.Objects;

/**
 * The maps tabs: Search finds the maps, the others list them and keep their page. Back returns to the previous
 * page of the active tab.
 */
public class MapsViewerScreen extends BaseScreen implements TabTemplate.TabCallback
{
  // TabTemplate allows only the app icon in the header, so the back navigation is a tab.
  private static final String BACK_TAB_ID = "back";
  private static final int STRICT_HOST_LIST_LIMIT = 6;

  @NonNull
  private final Map<MapsViewer.Type, MapsViewer> mViewers = new EnumMap<>(MapsViewer.Type.class);
  @NonNull
  private final MapsSearch mSearch;
  @NonNull
  private MapsViewer.Type mActiveType = MapsViewer.Type.Search;
  private int mDisplayedBackPageStartIndex;
  @NonNull
  private MapsViewer.Type mDisplayedBackPageType = MapsViewer.Type.Search;

  public MapsViewerScreen(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext)
  {
    super(carContext, organicMapsContext);
    final int maxRows = MapsViewer.getMaxRows(carContext);
    for (final MapsViewer.Type type : MapsViewer.Type.values())
      mViewers.put(type, new MapsViewer(this, organicMapsContext, type, maxRows));
    mSearch = new MapsSearch(this, Objects.requireNonNull(mViewers.get(MapsViewer.Type.Search)), maxRows);
    MapsStatusObserver.observe(this);

    carContext.getOnBackPressedDispatcher().addCallback(this, new OnBackPressedCallback(true) {
      @Override
      public void handleOnBackPressed()
      {
        navigateBack();
      }
    });
  }

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
    if (MapsViewer.getMaxRows(getCarContext()) <= STRICT_HOST_LIST_LIMIT)
      return mSearch.buildStandaloneTemplate();

    final TabTemplate.Builder builder = new TabTemplate.Builder(this);
    builder.setHeaderAction(Action.APP_ICON);
    builder.addTab(new Tab.Builder()
                       .setTitle(getCarContext().getString(R.string.back))
                       .setIcon(CarIcon.BACK)
                       .setContentId(BACK_TAB_ID)
                       .build());
    for (final MapsViewer.Type type : MapsViewer.Type.values())
    {
      builder.addTab(
          new Tab.Builder()
              .setTitle(getCarContext().getString(type.title))
              .setIcon(new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), type.icon)).build())
              .setContentId(type.contentId)
              .build());
    }
    builder.setActiveTabContentId(mActiveType.contentId);
    final Template contents =
        mActiveType == MapsViewer.Type.Search ? mSearch.buildTemplate() : getActiveViewer().buildTemplate();
    mDisplayedBackPageType = mActiveType;
    mDisplayedBackPageStartIndex = getActiveViewer().getStartIndex();
    builder.setTabContents(new TabContents.Builder(contents).build());
    return builder.build();
  }

  @Override
  public void onTabSelected(@NonNull String tabContentId)
  {
    if (BACK_TAB_ID.equals(tabContentId))
    {
      if (getScreenManager().getTop() != this || mDisplayedBackPageType != mActiveType
          || mDisplayedBackPageStartIndex != getActiveViewer().getStartIndex())
        return;
      // Keep the current tab selected in the host.
      invalidate();
      navigateBack();
      return;
    }
    for (final MapsViewer.Type type : MapsViewer.Type.values())
    {
      if (type.contentId.equals(tabContentId))
        mActiveType = type;
    }
    invalidate();
  }

  boolean isActive(@NonNull MapsViewer.Type type)
  {
    return mActiveType == type;
  }

  private void navigateBack()
  {
    if (!getActiveViewer().navigateBack())
      finish();
  }

  @NonNull
  @VisibleForTesting
  MapsSearch getSearch()
  {
    return mSearch;
  }

  @NonNull
  private MapsViewer getActiveViewer()
  {
    return Objects.requireNonNull(mViewers.get(mActiveType));
  }
}
