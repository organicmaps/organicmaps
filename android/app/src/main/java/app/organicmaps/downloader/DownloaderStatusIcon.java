package app.organicmaps.downloader;

import android.util.SparseIntArray;
import android.view.View;
import android.widget.ImageView;
import androidx.annotation.AttrRes;
import androidx.annotation.DrawableRes;
import androidx.annotation.StringRes;
import app.organicmaps.R;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.util.ThemeUtils;
import app.organicmaps.util.UiUtils;
import app.organicmaps.widget.WheelProgressView;

public class DownloaderStatusIcon
{
  private final View mFrame;
  protected final ImageView mIcon;
  private final WheelProgressView mProgress;

  private static final SparseIntArray sIconsCache = new SparseIntArray();

  public DownloaderStatusIcon(View frame)
  {
    mFrame = frame;
    mIcon = mFrame.findViewById(R.id.downloader_status);
    mProgress = mFrame.findViewById(R.id.downloader_progress_wheel);
  }

  public DownloaderStatusIcon setOnIconClickListener(View.OnClickListener listener)
  {
    mIcon.setOnClickListener(listener);
    return this;
  }

  public DownloaderStatusIcon setOnCancelClickListener(View.OnClickListener listener)
  {
    mProgress.setOnClickListener(listener);
    return this;
  }

  void setCancelDescription(String description)
  {
    mProgress.setContentDescription(description);
  }

  private @DrawableRes int resolveIcon(@AttrRes int iconAttr)
  {
    int res = sIconsCache.get(iconAttr);
    if (res == 0)
    {
      res = ThemeUtils.getResource(mFrame.getContext(), R.attr.downloaderTheme, iconAttr);
      sIconsCache.put(iconAttr, res);
    }

    return res;
  }

  protected CharSequence getActionDescription(@StringRes int action)
  {
    return mIcon.getContext().getText(action);
  }

  protected void setIcon(@AttrRes int icon, @StringRes int action)
  {
    mIcon.setImageResource(resolveIcon(icon));
    mIcon.setContentDescription(getActionDescription(action));
  }

  protected void updateIcon(CountryItem country)
  {
    switch (country.status)
    {
    case CountryItem.STATUS_DONE -> setIcon(R.attr.status_done, R.string.menu);
    case CountryItem.STATUS_DOWNLOADABLE, CountryItem.STATUS_PARTLY ->
      setIcon(R.attr.status_downloadable, R.string.downloader_download_map);
    case CountryItem.STATUS_FAILED -> setIcon(R.attr.status_failed, R.string.downloader_retry);
    case CountryItem.STATUS_UPDATABLE -> setIcon(R.attr.status_updatable, R.string.downloader_update_map);
    default -> throw new IllegalArgumentException("Inappropriate item status: " + country.status);
    }
  }

  public void update(CountryItem country)
  {
    boolean pending = (country.status == CountryItem.STATUS_ENQUEUED);
    boolean inProgress =
        (country.status == CountryItem.STATUS_PROGRESS || country.status == CountryItem.STATUS_APPLYING || pending);

    UiUtils.showIf(inProgress, mProgress);
    UiUtils.showIf(!inProgress, mIcon);
    mProgress.setPending(pending);

    if (inProgress)
    {
      if (!pending)
        mProgress.setProgress(Math.round(country.progress));
      return;
    }

    updateIcon(country);
  }

  public void show(boolean show)
  {
    UiUtils.showIf(show, mFrame);
  }

  public static void clearCache()
  {
    sIconsCache.clear();
  }
}
