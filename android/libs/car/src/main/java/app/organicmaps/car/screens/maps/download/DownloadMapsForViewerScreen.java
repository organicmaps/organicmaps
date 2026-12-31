package app.organicmaps.car.screens.maps.download;

import androidx.annotation.NonNull;
import androidx.car.app.model.Action;
import app.organicmaps.car.R;
import app.organicmaps.sdk.downloader.CountryItem;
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

  // Unlike the full download size, it accounts for the diffs of the outdated maps.
  @Override
  protected long getDownloadSize(@NonNull List<CountryItem> countries)
  {
    long size = 0;
    for (final CountryItem country : countries)
      size += country.downloadSize;
    return size;
  }

  @NonNull
  @Override
  protected Action getHeaderAction()
  {
    return Action.BACK;
  }
}
