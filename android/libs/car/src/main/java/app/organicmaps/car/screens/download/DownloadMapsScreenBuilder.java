package app.organicmaps.car.screens.download;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.CarContext;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.util.Assert;
import java.util.Objects;

public class DownloadMapsScreenBuilder
{
  public enum DownloaderType
  {
    FirstLaunch,
    BuildRoute,
    View
  }

  private DownloaderType mDownloaderType = null;

  @NonNull
  final CarContext mCarContext;
  @NonNull
  final OrganicMaps mOrganicMapsContext;

  @Nullable
  String[] mMissingMaps;

  public DownloadMapsScreenBuilder(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext)
  {
    mCarContext = carContext;
    mOrganicMapsContext = organicMapsContext;
  }

  @NonNull
  public DownloadMapsScreenBuilder setDownloaderType(@NonNull DownloaderType downloaderType)
  {
    mDownloaderType = downloaderType;
    return this;
  }

  @NonNull
  public DownloadMapsScreenBuilder setMissingMaps(@NonNull String[] missingMaps)
  {
    mMissingMaps = missingMaps;
    return this;
  }

  @NonNull
  public DownloadMapsScreen build()
  {
    Objects.requireNonNull(mDownloaderType);

    if (mDownloaderType == DownloaderType.BuildRoute)
    {
      Assert.debug(mMissingMaps != null && mMissingMaps.length > 0, "A route download needs missing maps");
    }
    else if (mDownloaderType == DownloaderType.View)
    {
      Assert.debug(mMissingMaps != null, "mMissingMaps must be initialized");
      Assert.debug(mMissingMaps.length == 1, "mMissingMaps must contain exactly one element");
    }
    else if (mDownloaderType == DownloaderType.FirstLaunch)
      Assert.debug(mMissingMaps == null, "mMissingMaps must be null for FirstLaunch");

    return switch (mDownloaderType)
    {
      case FirstLaunch -> new DownloadMapsForFirstLaunchScreen(this);
      case BuildRoute -> new app.organicmaps.car.screens.download.DownloadMapsForRouteScreen(this);
      case View -> new DownloadMapsForViewScreen(this);
    };
  }
}
