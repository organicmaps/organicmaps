package app.organicmaps.widget.placepage;

import android.content.Context;
import android.view.View;
import android.widget.TextView;
import androidx.annotation.Nullable;
import app.organicmaps.R;
import app.organicmaps.downloader.DownloaderStatusIcon;
import app.organicmaps.downloader.MapManagerHelper;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.util.UiUtils;
import java.util.List;

/** Keeps the preview downloader and the contribution actions in sync for the selected region. */
final class PlacePageMapActions implements MapManager.StorageCallback
{
  private final DownloaderStatusIcon mDownloaderIcon;
  private final TextView mDownloaderInfo;
  private final View mTopSpace;
  private final View mEdit;
  private final View mAddBusiness;
  private final View mAddPlace;
  private final TextView mUpdate;
  private final TextView mDescription;

  @Nullable
  private CountryItem mCountry;
  private int mSubscription;

  PlacePageMapActions(View frame, View.OnClickListener listener)
  {
    mDownloaderIcon = new DownloaderStatusIcon(frame.findViewById(R.id.downloader_status_frame));
    mDownloaderInfo = frame.findViewById(R.id.tv__downloader_details);
    mTopSpace = frame.findViewById(R.id.edit_top_space);
    mEdit = frame.findViewById(R.id.tv__place_editor);
    mAddBusiness = frame.findViewById(R.id.tv__add_organisation);
    mAddPlace = frame.findViewById(R.id.tv__place_add);
    mUpdate = frame.findViewById(R.id.update_map_for_editing);
    mDescription = frame.findViewById(R.id.update_map_description);
    mEdit.setOnClickListener(listener);
    mAddBusiness.setOnClickListener(listener);
    mAddPlace.setOnClickListener(listener);
  }

  void refresh()
  {
    final RoutingController routing = RoutingController.get();
    final boolean navigating = routing.isNavigating();
    final String id = navigating ? null : MapManager.nativeGetSelectedCountry();
    if (mCountry != null && !mCountry.id.equals(id))
      detach();
    if (id != null && mCountry == null)
      mCountry = CountryItem.fill(id);

    final boolean hideEditor = navigating || routing.isPlanning();
    final boolean needsMap = !hideEditor && mCountry != null && Editor.nativeNeedsMapForEditing();
    if (needsMap && MapManager.nativeHasLatestVersion(id))
    {
      // The map can already be ready while terrain is still downloading.
      detach();
      Editor.nativeRefreshPlaceAfterMapUpdate();
      return;
    }

    final int status = mCountry == null ? CountryItem.STATUS_UNKNOWN : mCountry.status;
    final boolean downloading = isDownloading(status);
    final boolean update = needsMap
                        && (status == CountryItem.STATUS_UPDATABLE
                            || (mCountry.present && (downloading || status == CountryItem.STATUS_FAILED)));
    refreshEditor(hideEditor, update ? mCountry : null);

    final boolean preview = downloading || status == CountryItem.STATUS_DOWNLOADABLE
                         || status == CountryItem.STATUS_PARTLY || (status == CountryItem.STATUS_FAILED && !update);
    if (!preview && !update)
    {
      detach();
      return;
    }

    if (mSubscription == 0)
    {
      mSubscription = MapManager.nativeSubscribe(this);
      mDownloaderIcon.setOnIconClickListener(v -> MapManagerHelper.warn3gAndDownload(v.getContext(), id, null))
          .setOnCancelClickListener(v -> MapManager.cancel(id));
    }
    mDownloaderIcon.show(preview);
    UiUtils.showIf(preview, mDownloaderInfo);
    if (preview)
      updateDownloader(mCountry);
  }

  private void refreshEditor(boolean hidden, @Nullable CountryItem update)
  {
    final boolean edit = !hidden && Editor.nativeShouldShowEditPlace();
    final boolean addBusiness = !hidden && Editor.nativeShouldShowAddBusiness();
    final boolean addPlace = !hidden && Editor.nativeShouldShowAddPlace();
    final boolean visible = edit || addBusiness || addPlace;
    UiUtils.showIf(visible, mTopSpace);
    UiUtils.showIf(edit && update == null, mEdit);
    UiUtils.showIf(addBusiness && update == null, mAddBusiness);
    UiUtils.showIf(addPlace && update == null, mAddPlace);
    UiUtils.showIf(visible && update != null, mUpdate, mDescription);
    if (!visible)
      return;
    if (update == null)
    {
      final boolean canEdit = Editor.nativeCanEditPlace();
      mEdit.setEnabled(canEdit);
      mAddBusiness.setEnabled(canEdit);
      mAddPlace.setEnabled(canEdit);
      return;
    }

    final Context context = mUpdate.getContext();
    mDescription.setText(context.getString(R.string.contribute_to_osm_update_map_description, update.name));
    final boolean downloading = isDownloading(update.status);
    mUpdate.setEnabled(!downloading);
    final String id = update.id;
    if (update.status == CountryItem.STATUS_FAILED)
    {
      mUpdate.setText(R.string.downloader_retry);
      mUpdate.setOnClickListener(v -> MapManagerHelper.warn3gAndRetry(context, id, null));
    }
    else
    {
      mUpdate.setText(downloading ? R.string.downloading : R.string.contribute_to_osm_update_map);
      mUpdate.setOnClickListener(
          v -> MapManagerHelper.warnOn3gUpdate(context, id, () -> MapManagerHelper.startUpdate(context, id)));
    }
  }

  private static boolean isDownloading(int status)
  {
    return switch (status)
    {
      case CountryItem.STATUS_ENQUEUED, CountryItem.STATUS_PROGRESS, CountryItem.STATUS_APPLYING -> true;
      default -> false;
    };
  }

  private void updateDownloader(CountryItem country)
  {
    mDownloaderIcon.update(country);
    final Context context = mDownloaderInfo.getContext();
    String size = StringUtils.getFileSizeString(context, country.getDisplaySize(false));
    if (country.isExpandable())
      size += StringUtils.formatUsingUsLocale("  •  %s: %d", context.getString(R.string.downloader_status_maps),
                                              country.totalChildCount);
    mDownloaderInfo.setText(size);
  }

  @Override
  public void onStatusChanged(List<MapManager.StorageCallbackData> data)
  {
    final CountryItem country = mCountry;
    for (MapManager.StorageCallbackData item : data)
      if (country.id.equals(item.countryId))
      {
        // Refreshing can unsubscribe this observer. Wait until storage finishes notifying it.
        UiThread.runLater(() -> {
          if (mCountry == country)
          {
            country.update();
            refresh();
          }
        });
        return;
      }
  }

  @Override
  public void onProgress(String countryId, MapManager.Progress progress)
  {
    if (progress.getTotalBytes() == 0 || !mCountry.id.equals(countryId) || !isDownloading(mCountry.status))
      return;
    mCountry.updateProgress(progress);
    updateDownloader(mCountry);
  }

  void detach()
  {
    if (mSubscription != 0)
    {
      MapManager.nativeUnsubscribe(mSubscription);
      mSubscription = 0;
      mDownloaderIcon.setOnIconClickListener(null).setOnCancelClickListener(null);
      mDownloaderIcon.show(false);
      UiUtils.hide(mDownloaderInfo);
    }
    mCountry = null;
  }
}
