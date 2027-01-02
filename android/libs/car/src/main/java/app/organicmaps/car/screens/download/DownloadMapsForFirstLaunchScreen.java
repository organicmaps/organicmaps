package app.organicmaps.car.screens.download;

import android.location.Location;
import android.text.TextUtils;
import androidx.annotation.NonNull;
import androidx.car.app.model.Action;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.R;
import app.organicmaps.car.util.UserActionRequired;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;

class DownloadMapsForFirstLaunchScreen extends DownloadMapsScreen implements UserActionRequired
{
  DownloadMapsForFirstLaunchScreen(@NonNull final DownloadMapsScreenBuilder builder)
  {
    super(builder);
    disableCancelAction();
    for (String id : DownloaderHelpers.WORLD_MAPS)
      getMissingMaps().add(CountryItem.fill(id));
  }

  @Override
  public void onResume(@NonNull LifecycleOwner owner)
  {
    super.onResume(owner);
    // Only the optional region after the World maps follows the latest location.
    final var maps = getMissingMaps();
    if (maps.size() > DownloaderHelpers.WORLD_MAPS.length)
      maps.remove(DownloaderHelpers.WORLD_MAPS.length);
    final Location location = getLocationHelper().getSavedLocation();
    if (location == null)
      return;
    final String countryId = MapManager.nativeFindCountry(location.getLatitude(), location.getLongitude());
    if (TextUtils.isEmpty(countryId))
      return;
    final CountryItem countryItem = CountryItem.fill(countryId);
    if (!countryItem.present)
      maps.add(countryItem);
  }

  @NonNull
  @Override
  protected String getTitle()
  {
    return getCarContext().getString(R.string.download_map_title);
  }

  @NonNull
  @Override
  protected String getText(@NonNull String mapsSize)
  {
    return getCarContext().getString(R.string.download_resources, mapsSize);
  }

  @NonNull
  @Override
  protected Action getHeaderAction()
  {
    return Action.APP_ICON;
  }
}
