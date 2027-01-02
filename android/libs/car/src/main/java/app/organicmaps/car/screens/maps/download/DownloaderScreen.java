package app.organicmaps.car.screens.maps.download;

import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.car.app.CarContext;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.Header;
import androidx.car.app.model.Pane;
import androidx.car.app.model.PaneTemplate;
import androidx.car.app.model.Row;
import androidx.car.app.model.Template;
import androidx.core.graphics.drawable.IconCompat;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.car.R;
import app.organicmaps.car.screens.ErrorScreen;
import app.organicmaps.downloader.ErrorCodeHelper;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.screens.BaseScreen;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.sdk.util.concurrency.UiThread;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Set;
import java.util.function.BooleanSupplier;

class DownloaderScreen extends BaseScreen
{
  private static final long PROGRESS_UPDATE_DELAY_MS = 500;

  /** The maps that are not ready yet. */
  @NonNull
  private final Set<String> mMissingMaps = new LinkedHashSet<>();
  /** Maps this screen started; don't cancel another flow's transfer or forget completed maps' terrain. */
  @NonNull
  private final Set<String> mOwnedTransfers = new LinkedHashSet<>();
  @NonNull
  private final String mTitle;
  private final boolean mIsCancelActionDisabled;
  private final boolean mWithTerrain;
  @NonNull
  private final BooleanSupplier mCanDownload;
  /** The maps queued by this screen, {@code null} until queued. The ready maps would inflate the progress. */
  @Nullable
  private String[] mTransfers;

  private int mSubscriptionSlot = 0;
  private boolean mIsDownloadFailed = false;
  private boolean mIsComplete = false;
  private boolean mIsCancelled = false;
  private int mErrorCode = 0;
  private boolean mIsErrorPending = false;
  private boolean mIsProgressUpdatePending = false;
  private int mShownPercent = -1;

  @NonNull
  private final Runnable mShowError = this::showError;
  @NonNull
  private final Runnable mUpdateProgress = this::updateProgress;

  @NonNull
  private final MapManager.StorageCallback mStorageCallback = new MapManager.StorageCallback() {
    @Override
    public void onStatusChanged(@NonNull final List<MapManager.StorageCallbackData> data)
    {
      int errorCode = 0;
      boolean isFailed = false;
      for (final MapManager.StorageCallbackData item : data)
      {
        if (!mMissingMaps.contains(item.countryId))
          continue;

        // Terrain may continue or fail in the background once the map is usable.
        if (MapManager.nativeHasLatestVersion(item.countryId))
          mMissingMaps.remove(item.countryId);
        else if (item.newStatus == CountryItem.STATUS_FAILED && !isFailed)
        {
          isFailed = true;
          errorCode = item.errorCode;
        }
      }

      if (mMissingMaps.isEmpty())
        complete();
      else if (isFailed)
        onError(errorCode);
      else
        scheduleProgressUpdate();
    }

    @Override
    public void onProgress(String countryId, MapManager.Progress progress)
    {
      if (progress.mwmTotal > 0 && mMissingMaps.contains(countryId))
        scheduleProgressUpdate();
    }
  };

  DownloaderScreen(@NonNull final CarContext carContext, @NonNull OrganicMaps organicMapsContext,
                   @NonNull final List<CountryItem> missingMaps, final boolean isCancelActionDisabled,
                   final boolean withTerrain, @NonNull BooleanSupplier canDownload)
  {
    super(carContext, organicMapsContext);
    setMarker(DownloadMapsScreen.MARKER);
    setResult(false);

    MapManager.nativeEnableDownloadOn3g();

    for (final CountryItem item : missingMaps)
      mMissingMaps.add(item.id);
    // The pane is refreshed only while its row title stays the same.
    mTitle = missingMaps.size() == 1
               ? DownloaderHelpers.getCountryName(missingMaps.get(0))
               : carContext.getString(R.string.downloader_status_maps) + " (" + missingMaps.size() + ")";
    mIsCancelActionDisabled = isCancelActionDisabled;
    mWithTerrain = withTerrain;
    mCanDownload = canDownload;
  }

  @Override
  public void onResume(@NonNull LifecycleOwner owner)
  {
    super.onResume(owner);
    mIsDownloadFailed = false;
    if (!mCanDownload.getAsBoolean())
    {
      UiThread.runLater(this::finish);
      return;
    }
    // The downloads may report their statuses synchronously.
    if (mSubscriptionSlot == 0)
      mSubscriptionSlot = MapManager.nativeSubscribe(mStorageCallback);
    for (final String map : new ArrayList<>(mMissingMaps))
    {
      if (mMissingMaps.contains(map))
        queue(map);
    }
    mMissingMaps.removeIf(MapManager::nativeHasLatestVersion);
    if (mTransfers == null)
      mTransfers = mMissingMaps.toArray(new String[0]);
    if (mMissingMaps.isEmpty())
      complete();
  }

  @Override
  public void onPause(@NonNull LifecycleOwner owner)
  {
    super.onPause(owner);
    if (!mIsDownloadFailed && !mIsComplete)
      cancelMapsDownloading();
    UiThread.cancelDelayedTasks(mShowError);
    UiThread.cancelDelayedTasks(mUpdateProgress);
    mIsErrorPending = false;
    mIsProgressUpdatePending = false;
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
    final long[] progress = getProgressBytes();
    mShownPercent = getPercent(progress);

    final Row.Builder row = new Row.Builder().setTitle(mTitle).setImage(
        new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), R.drawable.ic_download)).build());
    if (progress[1] == 0)
      row.addText(getCarContext().getString(R.string.downloading));
    else
    {
      row.addText(getCarContext().getString(R.string.downloader_loading_ios) + " "
                  + StringUtils.formatPercent(mShownPercent / 100.0, false));
      if (progress[0] == 0)
        row.addText(StringUtils.getFileSizeString(getCarContext(), progress[1]));
      else
        row.addText(StringUtils.getFileSizeString(getCarContext(), progress[0]) + " / "
                    + StringUtils.getFileSizeString(getCarContext(), progress[1]));
    }

    final Pane.Builder pane = new Pane.Builder().addRow(row.build());
    final Header.Builder header =
        new Header.Builder().setTitle(getCarContext().getString(R.string.notification_channel_downloader));
    if (mIsCancelActionDisabled)
      header.setStartHeaderAction(Action.APP_ICON);
    else
    {
      header.setStartHeaderAction(Action.BACK);
      pane.addAction(getCancelAction());
    }
    // Unlike the message of a MessageTemplate, the pane row texts can change in a refresh.
    return new PaneTemplate.Builder(pane.build()).setHeader(header.build()).build();
  }

  private void queue(@NonNull String map)
  {
    final int status = MapManager.nativeGetStatus(map);
    // A full download of an outdated map would ignore the diffs. The update also covers the outdated terrain.
    if (status == CountryItem.STATUS_UPDATABLE && mWithTerrain)
    {
      mOwnedTransfers.add(map);
      MapManager.startUpdate(map);
    }
    else if (MapManager.nativeHasLatestVersion(map) || DownloaderHelpers.isInProgress(status))
      return;
    else if (status == CountryItem.STATUS_FAILED)
    {
      // Unlike a new download, the retry keeps the diff and the downloaded files.
      mOwnedTransfers.add(map);
      MapManager.retryDownload(map);
    }
    else
    {
      mOwnedTransfers.add(map);
      MapManager.startDownload(new String[] {map}, mWithTerrain);
    }
  }

  private void complete()
  {
    mIsComplete = true;
    setResult(true);
    UiThread.runLater(this::finish);
  }

  /** Progress arrives for every downloaded chunk, the template needs much less frequent updates. */
  private void scheduleProgressUpdate()
  {
    if (mIsProgressUpdatePending)
      return;
    mIsProgressUpdatePending = true;
    UiThread.runLater(mUpdateProgress, PROGRESS_UPDATE_DELAY_MS);
  }

  private void updateProgress()
  {
    mIsProgressUpdatePending = false;
    // Hosts without app-driven refresh apply every refresh at once, so refresh only on a visible change.
    if (getPercent(getProgressBytes()) != mShownPercent)
      invalidate();
  }

  @NonNull
  private long[] getProgressBytes()
  {
    // The screen finishes with the maps, so terrain bytes would keep it short of 100%.
    return mTransfers == null ? new long[] {0, 0} : MapManager.getOverallProgressBytes(mTransfers);
  }

  private static int getPercent(@NonNull long[] progress)
  {
    return progress[1] == 0 ? 0 : (int) (100 * progress[0] / progress[1]);
  }

  /** The screen can't be changed from the storage callback, it may be called during the screen updates. */
  private void onError(int errorCode)
  {
    if (mIsErrorPending || mIsDownloadFailed)
      return;
    mIsErrorPending = true;
    mErrorCode = errorCode;
    UiThread.runLater(mShowError);
  }

  private void showError()
  {
    mIsErrorPending = false;
    if (getScreenManager().getTop() != this)
      return;
    mIsDownloadFailed = true;
    final ErrorScreen.Builder builder = new ErrorScreen.Builder(getCarContext(), getOrganicMapsContext())
                                            .setTitle(R.string.country_status_download_failed)
                                            .setErrorMessage(ErrorCodeHelper.getErrorCodeStrRes(mErrorCode))
                                            .setPositiveButton(R.string.downloader_retry, null);
    if (!mIsCancelActionDisabled)
      builder.setNegativeButton(R.string.cancel, () -> {
        // The other maps keep downloading while the error is shown.
        cancelMapsDownloading();
        finish();
      });
    getScreenManager().push(builder.build());
  }

  private void cancelMapsDownloading()
  {
    if (mIsCancelled)
      return;
    mIsCancelled = true;
    for (final String map : mOwnedTransfers)
      MapManager.cancel(map, mWithTerrain);
  }

  @NonNull
  private Action getCancelAction()
  {
    return new Action.Builder()
        .setTitle(getCarContext().getString(R.string.cancel))
        .setOnClickListener(() -> {
          if (getScreenManager().getTop() != this)
            return;
          cancelMapsDownloading();
          finish();
        })
        .build();
  }
}
