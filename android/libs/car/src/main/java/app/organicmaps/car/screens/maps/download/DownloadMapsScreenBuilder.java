package app.organicmaps.car.screens.maps.download;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.CarContext;
import app.organicmaps.routing.ResultCodesHelper;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.util.Assert;
import java.util.Objects;

public class DownloadMapsScreenBuilder
{
  public enum DownloaderType
  {
    FirstLaunch,
    BuildRoute,
    OnMap,
    Viewer
  }

  private DownloaderType mDownloaderType = null;

  @NonNull
  final CarContext mCarContext;
  @NonNull
  final OrganicMaps mOrganicMapsContext;

  @Nullable
  String[] mMissingMaps;

  int mResultCode = 0;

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
  public DownloadMapsScreenBuilder setResultCode(int resultCode)
  {
    mResultCode = resultCode;
    return this;
  }

  @NonNull
  public DownloadMapsScreen build()
  {
    Objects.requireNonNull(mDownloaderType);

    if (mDownloaderType == DownloaderType.BuildRoute)
    {
      Assert.debug(mMissingMaps != null, "mMissingMaps must be initialized");
      Assert.debug(ResultCodesHelper.isDownloadable(mResultCode, mMissingMaps.length),
                   "Invalid result code for downloadable maps");
    }
    else if (mDownloaderType == DownloaderType.OnMap)
    {
      Assert.debug(mMissingMaps != null, "mMissingMaps must be initialized");
      Assert.debug(mMissingMaps.length == 1, "mMissingMaps must contain exactly one element");
    }
    else if (mDownloaderType == DownloaderType.FirstLaunch)
      Assert.debug(mMissingMaps == null, "mMissingMaps must be null for FirstLaunch");
    else if (mDownloaderType == DownloaderType.Viewer)
      Assert.debug(mMissingMaps != null && mMissingMaps.length > 0, "mMissingMaps must not be empty");

    return switch (mDownloaderType)
    {
      case FirstLaunch -> new DownloadMapsForFirstLaunchScreen(this);
      case BuildRoute -> new DownloadMapsForRouteScreen(this);
      case OnMap -> new DownloadMapsForOnMapScreen(this);
      case Viewer -> new DownloadMapsForViewerScreen(this);
    };
  }
}
