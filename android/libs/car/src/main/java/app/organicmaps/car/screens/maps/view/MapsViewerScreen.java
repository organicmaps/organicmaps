package app.organicmaps.car.screens.maps.view;

import androidx.activity.OnBackPressedCallback;
import androidx.annotation.NonNull;
import androidx.car.app.CarContext;
import androidx.car.app.constraints.ConstraintManager;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.Tab;
import androidx.car.app.model.TabContents;
import androidx.car.app.model.TabTemplate;
import androidx.car.app.model.Template;
import androidx.core.graphics.drawable.IconCompat;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.R;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.screens.BaseScreen;
import app.organicmaps.sdk.downloader.MapManager;
import java.util.EnumMap;
import java.util.List;
import java.util.Map;
import java.util.Objects;

public class MapsViewerScreen extends BaseScreen implements TabTemplate.TabCallback
{
  // TabTemplate allows only the app icon in the header, so the back navigation is a tab.
  private static final String BACK_TAB_ID = "back";

  @NonNull
  private final Map<MapsViewer.Type, MapsViewer> mViewers = new EnumMap<>(MapsViewer.Type.class);
  @NonNull
  private MapsViewer.Type mActiveType = MapsViewer.Type.All;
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

  public MapsViewerScreen(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext)
  {
    super(carContext, organicMapsContext);
    final int maxRows =
        carContext.getCarService(ConstraintManager.class).getContentLimit(ConstraintManager.CONTENT_LIMIT_TYPE_LIST);
    for (final MapsViewer.Type type : MapsViewer.Type.values())
      mViewers.put(type, new MapsViewer(carContext, organicMapsContext, type, maxRows, this::invalidate));

    carContext.getOnBackPressedDispatcher().addCallback(this, new OnBackPressedCallback(true) {
      @Override
      public void handleOnBackPressed()
      {
        navigateBack();
      }
    });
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

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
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
    builder.setTabContents(new TabContents.Builder(getActiveViewer().buildTemplate()).build());
    return builder.build();
  }

  @Override
  public void onTabSelected(@NonNull String tabContentId)
  {
    if (BACK_TAB_ID.equals(tabContentId))
    {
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

  private void navigateBack()
  {
    if (!getActiveViewer().navigateBack())
      finish();
  }

  @NonNull
  private MapsViewer getActiveViewer()
  {
    return Objects.requireNonNull(mViewers.get(mActiveType));
  }
}
