package app.organicmaps.car;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.CarContext;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.lifecycle.DefaultLifecycleObserver;
import app.organicmaps.car.screens.FreeDriveScreen;
import app.organicmaps.car.screens.MapScreen;
import app.organicmaps.car.screens.NavigationScreen;
import app.organicmaps.car.screens.maps.download.DownloadMapsScreenBuilder;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.display.DisplayManager;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.concurrency.UiThread;
import java.util.function.BooleanSupplier;

final class CarRegionDownloadPrompt
{
  private final CarContext mCarContext;
  private final OrganicMaps mOrganicMapsContext;
  private final DisplayManager mDisplayManager;
  private final BooleanSupplier mCanOffer;
  private final DefaultLifecycleObserver mScreenClosedObserver;
  private boolean mObservingViewport;
  @Nullable
  private String mPendingCountryId;
  @Nullable
  private String mLastOfferedCountryId;

  CarRegionDownloadPrompt(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext,
                          @NonNull DisplayManager displayManager, @NonNull BooleanSupplier canOffer,
                          @NonNull DefaultLifecycleObserver screenClosedObserver)
  {
    mCarContext = carContext;
    mOrganicMapsContext = organicMapsContext;
    mDisplayManager = displayManager;
    mCanOffer = canOffer;
    mScreenClosedObserver = screenClosedObserver;
  }

  void scheduleOffer()
  {
    // Let queued destinations and viewport reports settle before offering the region.
    if (mPendingCountryId != null)
      UiThread.runLater(this::showPendingCountry);
  }

  void setEnabled(boolean enabled)
  {
    if (enabled == mObservingViewport)
      return;
    if (enabled)
    {
      if (!mOrganicMapsContext.arePlatformAndCoreInitialized())
        return;
      MapManager.nativeSubscribeOnCountryChanged(this::onCurrentCountryChanged);
    }
    else
    {
      MapManager.nativeUnsubscribeOnCountryChanged();
      mPendingCountryId = null;
    }
    mObservingViewport = enabled;
  }

  private void onCurrentCountryChanged(@NonNull String countryId)
  {
    if (!mDisplayManager.isCarDisplayUsed() || countryId.equals(mLastOfferedCountryId))
      return;
    mLastOfferedCountryId = null;
    mPendingCountryId = countryId.isEmpty() ? null : countryId;
    // Installed regions look missing to CountryItem.fill() until registration completes.
    if (mCanOffer.getAsBoolean())
      scheduleOffer();
  }

  private void showPendingCountry()
  {
    if (mPendingCountryId == null || !mCanOffer.getAsBoolean())
      return;
    final ScreenManager screens = mCarContext.getCarService(ScreenManager.class);
    final Screen top = screens.getTop();
    // Route overview can leave the navigation screen visible after routing returns to planning (#14465).
    if (NavigationScreen.MARKER.equals(top.getMarker()) || RoutingController.get().isNavigating())
    {
      mPendingCountryId = null;
      return;
    }
    if (!(top instanceof MapScreen || top instanceof FreeDriveScreen))
    {
      top.getLifecycle().addObserver(mScreenClosedObserver);
      return;
    }
    final String countryId = mPendingCountryId;
    mPendingCountryId = null;
    if (CountryItem.fill(countryId).present)
      return;
    mLastOfferedCountryId = countryId;
    final Screen offer = new DownloadMapsScreenBuilder(mCarContext, mOrganicMapsContext)
                             .setDownloaderType(DownloadMapsScreenBuilder.DownloaderType.OnMap)
                             .setMissingMaps(new String[] {countryId})
                             .build();
    screens.pushForResult(offer, ignored -> {
      // Closing this offer also handles a return to the same region while it was open.
      if (countryId.equals(mPendingCountryId))
      {
        mLastOfferedCountryId = countryId;
        mPendingCountryId = null;
      }
    });
  }
}
