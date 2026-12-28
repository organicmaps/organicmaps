package app.organicmaps;

import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.ERR_DISK_ERROR;
import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.ERR_DOWNLOAD_ERROR;
import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.ERR_DOWNLOAD_SUCCESS;
import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.ERR_FILE_IN_PROGRESS;
import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.ERR_NOT_ENOUGH_FREE_SPACE;
import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.ERR_NO_MORE_FILES;
import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.ERR_STORAGE_DISCONNECTED;
import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.nativeCancelCurrentFile;
import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.nativeGetBytesToDownload;
import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.nativeGetMissingWorldFiles;
import static app.organicmaps.sdk.DownloadResourcesLegacyActivity.nativeStartNextFileDownload;

import android.annotation.SuppressLint;
import android.app.Dialog;
import android.content.ClipData;
import android.content.ComponentName;
import android.content.Intent;
import android.location.Location;
import android.net.Uri;
import android.os.Bundle;
import android.text.TextUtils;
import android.view.View;
import android.widget.Button;
import android.widget.CheckBox;
import android.widget.TextView;
import android.widget.Toast;
import androidx.activity.result.ActivityResultLauncher;
import androidx.activity.result.contract.ActivityResultContracts;
import androidx.annotation.CallSuper;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.StringRes;
import androidx.core.view.ViewCompat;
import androidx.lifecycle.ViewModel;
import androidx.lifecycle.ViewModelProvider;
import app.organicmaps.base.BaseMwmFragmentActivity;
import app.organicmaps.downloader.MapFileImport;
import app.organicmaps.downloader.MapManagerHelper;
import app.organicmaps.intent.Factory;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.location.LocationListener;
import app.organicmaps.sdk.util.Config;
import app.organicmaps.sdk.util.ConnectionState;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.util.UiUtils;
import app.organicmaps.util.Utils;
import app.organicmaps.util.WindowInsetUtils.PaddingInsetsListener;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import com.google.android.material.progressindicator.LinearProgressIndicator;
import java.util.ArrayList;
import java.util.List;
import java.util.Objects;

@SuppressLint("StringFormatMatches")
public class DownloadResourcesLegacyActivity extends BaseMwmFragmentActivity
{
  private static final String TAG = DownloadResourcesLegacyActivity.class.getSimpleName();

  private TextView mTvMessage;
  private LinearProgressIndicator mProgress;
  private Button mBtnDownload;
  private CheckBox mChbDownloadCountry;

  private String mCurrentCountry;

  @Nullable
  private Dialog mAlertDialog;

  @NonNull
  private ActivityResultLauncher<Intent> mApiRequest;

  private boolean mAreResourcesDownloaded;
  // Native progress restarts from the files still missing at every check.
  private int mCompletedBytes;
  // Files and the launcher can host separate setup screens for the same native World queue.
  @Nullable
  private static MapFileImport sOwner;
  private MapFileImport mImports;

  // Each setup task must keep its own identity and grants through recreation.
  public static final class SetupImports extends ViewModel
  {
    final MapFileImport imports = new MapFileImport();

    @Override
    protected void onCleared()
    {
      imports.cancel();
    }
  }

  private static final int DOWNLOAD = 0;
  private static final int PAUSE = 1;
  private static final int RESUME = 2;
  private static final int TRY_AGAIN = 3;
  private static final int PROCEED_TO_MAP = 4;
  private static final int BTN_COUNT = 5;

  private View.OnClickListener[] mBtnListeners;
  private String[] mBtnNames;

  private int mCountryDownloadListenerSlot;

  private final LocationListener mLocationListener = new LocationListener() {
    @Override
    public void onLocationUpdated(@NonNull Location location)
    {
      if (mCurrentCountry != null)
        return;

      final double lat = location.getLatitude();
      final double lon = location.getLongitude();
      mCurrentCountry = MapManager.nativeFindCountry(lat, lon);
      if (TextUtils.isEmpty(mCurrentCountry))
      {
        mCurrentCountry = null;
        return;
      }

      int status = MapManager.nativeGetStatus(mCurrentCountry);
      String name = MapManager.nativeGetName(mCurrentCountry);

      if (status != CountryItem.STATUS_DONE)
      {
        UiUtils.show(mChbDownloadCountry);
        String checkBoxText;
        if (status == CountryItem.STATUS_UPDATABLE)
          checkBoxText = String.format(getString(R.string.update_country_ask), name);
        else
          checkBoxText = String.format(getString(R.string.download_country_ask), name);

        mChbDownloadCountry.setText(checkBoxText);
      }

      MwmApplication.from(DownloadResourcesLegacyActivity.this).getLocationHelper().removeListener(this);
    }
  };

  private final app.organicmaps.sdk.DownloadResourcesLegacyActivity.Listener mResourcesDownloadListener =
      new app.organicmaps.sdk.DownloadResourcesLegacyActivity.Listener() {
        @Override
        public void onProgress(final int percent)
        {
          if (!isFinishing())
            mProgress.setProgressCompat(mCompletedBytes + percent, true);
        }

        @Override
        public void onFinish(final int errorCode)
        {
          if (sOwner != mImports || isFinishing())
            return;
          if (errorCode == ERR_DOWNLOAD_SUCCESS)
            doDownload();
          else
            finishFilesDownload(errorCode);
        }
      };

  private final MapManager.StorageCallback mCountryDownloadListener = new MapManager.StorageCallback() {
    @Override
    public void onStatusChanged(List<MapManager.StorageCallbackData> data)
    {
      for (MapManager.StorageCallbackData item : data)
      {
        if (!item.countryId.equals(mCurrentCountry))
          continue;

        // The map is usable while its terrain is still downloading or has failed.
        if (MapManager.nativeHasLatestVersion(mCurrentCountry))
        {
          mAreResourcesDownloaded = true;
          showMap();
          return;
        }
        if (item.newStatus == CountryItem.STATUS_FAILED)
        {
          MapManagerHelper.showError(DownloadResourcesLegacyActivity.this, item, null);
          return;
        }
      }
    }

    @Override
    public void onProgress(String countryId, MapManager.Progress progress)
    {
      // The map bytes only: the screen leaves when the map is ready, the terrain follows it.
      if (!countryId.equals(mCurrentCountry) || progress.mwmTotal == 0)
        return;

      mProgress.setProgressCompat((int) (progress.mwmDownloaded * 1000 / progress.mwmTotal), true);
    }
  };

  @CallSuper
  @Override
  protected void onSafeCreate(@Nullable Bundle savedInstanceState)
  {
    super.onSafeCreate(savedInstanceState);
    UiUtils.setLightStatusBar(this, true);
    setContentView(R.layout.activity_download_resources);
    final View view = getWindow().getDecorView().findViewById(android.R.id.content);
    ViewCompat.setOnApplyWindowInsetsListener(view, PaddingInsetsListener.allSides());
    initViewsAndListeners();
    mApiRequest = registerForActivityResult(new ActivityResultContracts.StartActivityForResult(), result -> {
      setResult(result.getResultCode(), result.getData());
      finish();
    });

    Utils.keepScreenOn(true, getWindow());
    setAction(DOWNLOAD);
    mImports = new ViewModelProvider(this).get(SetupImports.class).imports;
    final Intent intent = getIntent();
    final List<Uri> files = MwmActivity.isIntentConsumed(null, intent) ? null : Factory.getLocalFiles(intent);
    // A normal launch checks the requirements on resume. A local file can satisfy them offline.
    if (!mImports.hasDelivery() && (files == null || !prepareFilesDownload(false)))
      return;

    sOwner = mImports;
    mBtnDownload.setEnabled(false);
    mImports.observe(this, remaining -> {
      sOwner = null;
      keepRemainingFiles(intent, remaining);
      mBtnDownload.setEnabled(true);
      prepareFilesDownload(false);
    });
    if (!mImports.hasDelivery())
      mImports.schedule(MwmApplication.from(this), files, intent.getType(), true /* duringSetup */);
  }

  static void keepRemainingFiles(@NonNull Intent intent, @NonNull List<Uri> remaining)
  {
    intent.putExtra(MwmActivity.EXTRA_CONSUMED, remaining.isEmpty());
    if (remaining.isEmpty())
      return;

    // Retain exactly the grants for the bookmark handoff, even after a mixed delivery.
    final ClipData grants = ClipData.newRawUri(null, remaining.get(0));
    for (int i = 1; i < remaining.size(); ++i)
      grants.addItem(new ClipData.Item(remaining.get(i)));
    intent.setClipData(grants);
    intent.setAction(Intent.ACTION_SEND_MULTIPLE);
    intent.setDataAndType(null, "*/*");
    intent.putParcelableArrayListExtra(Intent.EXTRA_STREAM, new ArrayList<>(remaining));
  }

  @CallSuper
  @Override
  protected void onSafeDestroy()
  {
    super.onSafeDestroy();
    if (sOwner == mImports && (!isChangingConfigurations() || !mImports.hasDelivery()))
    {
      if (!mImports.hasDelivery())
        nativeCancelCurrentFile();
      sOwner = null;
    }
    mApiRequest.unregister();
    mApiRequest = null;
    Utils.keepScreenOn(Config.isKeepScreenOnEnabled(), getWindow());
    if (mCountryDownloadListenerSlot != 0)
    {
      MapManager.nativeUnsubscribe(mCountryDownloadListenerSlot);
      mCountryDownloadListenerSlot = 0;
    }
  }

  @CallSuper
  @Override
  protected void onResume()
  {
    super.onResume();
    if (isFinishing())
      return;
    // Another task may have supplied some or all of the missing files.
    if (!mAreResourcesDownloaded && mCountryDownloadListenerSlot == 0 && sOwner != mImports)
      prepareFilesDownload(true);
    if (!isFinishing())
      MwmApplication.from(this).getLocationHelper().addListener(mLocationListener);
  }

  @Override
  protected void onPause()
  {
    super.onPause();
    MwmApplication.from(this).getLocationHelper().removeListener(mLocationListener);
    if (mAlertDialog != null && mAlertDialog.isShowing())
      mAlertDialog.dismiss();
    mAlertDialog = null;
  }

  private void setDownloadMessage(int bytesToDownload)
  {
    mTvMessage.setText(getString(R.string.download_resources, StringUtils.getFileSizeString(this, bytesToDownload)));
    mTvMessage.append("\n\n" + TextUtils.join(", ", nativeGetMissingWorldFiles()));
  }

  private void showBusyAndFinish()
  {
    Toast.makeText(this, R.string.map_import_busy, Toast.LENGTH_LONG).show();
    finish();
  }

  /** Returns true only when files are still missing and this screen may proceed. */
  private boolean prepareFilesDownload(boolean checkSpace)
  {
    if (sOwner != null && sOwner != mImports)
    {
      showBusyAndFinish();
      return false;
    }
    final int bytes = nativeGetBytesToDownload(checkSpace);
    if (bytes == ERR_FILE_IN_PROGRESS)
      showBusyAndFinish();
    else if (bytes < 0)
      showErrorDialog(bytes);
    else if (bytes == 0)
    {
      mAreResourcesDownloaded = true;
      showMap();
    }
    else
    {
      setDownloadMessage(bytes);
      // Keep the scale and the position across Continue, Try again and a return to this screen.
      if (bytes > mProgress.getMax())
      {
        mProgress.setMax(bytes);
        mProgress.setProgressCompat(0, false);
      }
      mCompletedBytes = mProgress.getMax() - bytes;
      return true;
    }
    return false;
  }

  private void initViewsAndListeners()
  {
    mTvMessage = findViewById(R.id.download_message);
    mProgress = findViewById(R.id.progressbar);
    mBtnDownload = findViewById(R.id.btn_download_resources);
    mChbDownloadCountry = findViewById(R.id.chb_download_country);

    mBtnListeners = new View.OnClickListener[BTN_COUNT];
    mBtnNames = new String[BTN_COUNT];

    mBtnListeners[DOWNLOAD] = v -> onDownloadClicked();
    mBtnNames[DOWNLOAD] = getString(R.string.download);

    mBtnListeners[PAUSE] = v -> onPauseClicked();
    mBtnNames[PAUSE] = getString(R.string.pause);

    mBtnListeners[RESUME] = v -> onDownloadClicked();
    mBtnNames[RESUME] = getString(R.string.continue_button);

    mBtnListeners[TRY_AGAIN] = v -> onDownloadClicked();
    mBtnNames[TRY_AGAIN] = getString(R.string.try_again);

    mBtnListeners[PROCEED_TO_MAP] = v -> onProceedToMapClicked();
    mBtnNames[PROCEED_TO_MAP] = getString(R.string.download_resources_continue);
  }

  private void setAction(int action)
  {
    mBtnDownload.setOnClickListener(mBtnListeners[action]);
    mBtnDownload.setText(mBtnNames[action]);
  }

  private void doDownload()
  {
    if (nativeStartNextFileDownload(mResourcesDownloadListener) == ERR_NO_MORE_FILES)
      finishFilesDownload(ERR_NO_MORE_FILES);
  }

  private void onDownloadClicked()
  {
    // Check again at the actual start, including Resume or Retry in a stale task.
    if (!prepareFilesDownload(true))
      return;
    sOwner = mImports;
    setAction(PAUSE);
    doDownload();
  }

  private void onPauseClicked()
  {
    if (sOwner != mImports)
      return;
    nativeCancelCurrentFile();
    sOwner = null;
    setAction(RESUME);
  }

  private void onProceedToMapClicked()
  {
    mAreResourcesDownloaded = true;
    showMap();
  }

  /**
   * This screen is shown while the resources required to start are still downloading, so the payload
   * has not reached {@link MwmActivity} yet. Say it explicitly, otherwise a relaunch from Recents lets
   * {@link SplashActivity} treat a shared file as already imported. Only fills in what is still
   * unknown: an existing mark came from someone better informed, and downgrading it revives the replay.
   */
  @Override
  protected void prepareIntentForCoreRestart(@NonNull Intent intent, @Nullable Bundle savedInstanceState)
  {
    if (!intent.hasExtra(MwmActivity.EXTRA_CONSUMED))
      intent.putExtra(MwmActivity.EXTRA_CONSUMED, false);
  }

  public void showMap()
  {
    if (!mAreResourcesDownloaded)
      return;

    // Re-use original intent to retain all flags and payload.
    // https://github.com/organicmaps/organicmaps/issues/6944
    final Intent intent = Objects.requireNonNull(getIntent());
    intent.setComponent(new ComponentName(this, MwmActivity.class));

    // Disable animation because MwmActivity should appear exactly over this one
    intent.addFlags(Intent.FLAG_ACTIVITY_NO_ANIMATION | Intent.FLAG_ACTIVITY_CLEAR_TOP);

    // See {@link SplashActivity.processNavigation()}
    if (Factory.isStartedForApiResult(intent))
    {
      // Wait for the result from MwmActivity for API callers.
      mApiRequest.launch(intent);
      return;
    }

    startActivity(intent);
    finish();
  }

  private void finishFilesDownload(int result)
  {
    sOwner = null;
    if (result == ERR_NO_MORE_FILES)
    {
      // The legacy download bypasses Storage registration.
      Framework.nativeReloadWorldMaps();

      if (mCurrentCountry != null && mChbDownloadCountry.isChecked())
      {
        CountryItem item = CountryItem.fill(mCurrentCountry);
        UiUtils.hide(mChbDownloadCountry);
        mTvMessage.setText(getString(R.string.downloading_country_can_proceed, item.name));
        mProgress.setMax(1000);
        mProgress.setProgressCompat(0, true);

        mCountryDownloadListenerSlot = MapManager.nativeSubscribe(mCountryDownloadListener);
        MapManagerHelper.startDownload(this, mCurrentCountry);
        setAction(PROCEED_TO_MAP);
      }
      else
      {
        mAreResourcesDownloaded = true;
        showMap();
      }
    }
    else
    {
      showErrorDialog(result);
    }
  }

  private void showErrorDialog(int result)
  {
    if (mAlertDialog != null && mAlertDialog.isShowing())
      return;

    @StringRes
    final int titleId;
    @StringRes
    final int messageId = switch (result)
    {
      case ERR_NOT_ENOUGH_FREE_SPACE ->
      {
        titleId = R.string.routing_not_enough_space;
        yield R.string.not_enough_free_space_on_sdcard;
      }
      case ERR_STORAGE_DISCONNECTED ->
      {
        titleId = R.string.disconnect_usb_cable_title;
        yield R.string.disconnect_usb_cable;
      }
      case ERR_DOWNLOAD_ERROR ->
      {
        titleId = R.string.connection_failure;
        yield(ConnectionState.INSTANCE.isConnected() ? R.string.download_has_failed
                                                     : R.string.common_check_internet_connection_dialog);
      }
      case ERR_DISK_ERROR ->
      {
        titleId = R.string.disk_error_title;
        yield R.string.disk_error;
      }
      default -> throw new AssertionError("Unexpected result code = " + result);
    };

    setAction(TRY_AGAIN);
    mAlertDialog = new MaterialAlertDialogBuilder(this, R.style.MwmTheme_AlertDialog)
                       .setTitle(titleId)
                       .setMessage(messageId)
                       .setCancelable(true)
                       .setPositiveButton(R.string.try_again,
                                          (dialog, which) -> {
                                            // A retry can immediately show another error.
                                            dialog.dismiss();
                                            onDownloadClicked();
                                          })
                       .show();
  }
}
