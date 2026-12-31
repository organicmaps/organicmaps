package app.organicmaps.car.screens.maps.download;

import androidx.annotation.NonNull;
import androidx.car.app.model.Action;
import app.organicmaps.car.R;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.routing.RoutingController;
import java.util.ArrayList;
import java.util.List;

final class DownloadMapsForViewerScreen extends DownloadMapsScreen
{
  DownloadMapsForViewerScreen(@NonNull final DownloadMapsScreenBuilder builder)
  {
    super(builder);
  }

  @NonNull
  @Override
  protected String getTitle()
  {
    return getCarContext().getString(R.string.download_maps);
  }

  @NonNull
  @Override
  protected String getText(@NonNull String mapsSize)
  {
    final List<CountryItem> maps = getMissingMaps();
    if (maps.size() == 1)
      return DownloaderHelpers.getCountryName(maps.get(0)) + "\n" + mapsSize;
    return getCarContext().getString(R.string.downloader_status_maps) + " (" + maps.size() + "): " + mapsSize;
  }

  /**
   * Unlike the full download size, it accounts for the diffs of the outdated maps and the retries of the failed ones.
   * Neighbouring maps share terrain blocks, so their terrain is counted once.
   */
  @Override
  protected long getDownloadSize(@NonNull List<CountryItem> countries)
  {
    long size = 0;
    final List<String> queued = new ArrayList<>();
    for (final CountryItem country : countries)
    {
      size += country.downloadSize;
      if (country.status == CountryItem.STATUS_DOWNLOADABLE || country.status == CountryItem.STATUS_UPDATABLE)
      {
        queued.add(country.id);
        size -= getTerrainSize(new String[] {country.id});
      }
    }
    return size + getTerrainSize(queued.toArray(new String[0]));
  }

  @Override
  protected boolean canDownload()
  {
    // Navigation may have started after this screen was opened, the downloads would slow it down.
    return !RoutingController.get().isNavigating();
  }

  @NonNull
  @Override
  protected List<CountryItem> getMapsToDownload()
  {
    final List<CountryItem> maps = new ArrayList<>();
    for (final CountryItem map : getMissingMaps())
    {
      final CountryItem current = CountryItem.fill(map.id);
      if (DownloaderHelpers.isDownloadable(current.status))
        maps.add(current);
    }
    return maps;
  }

  @NonNull
  @Override
  protected Action getHeaderAction()
  {
    return Action.BACK;
  }

  private static long getTerrainSize(@NonNull String[] countries)
  {
    if (countries.length == 0)
      return 0;
    return MapManager.nativeGetDownloadSize(countries, true) - MapManager.nativeGetDownloadSize(countries, false);
  }
}
