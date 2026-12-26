package app.organicmaps.downloader;

import android.util.SparseIntArray;
import android.view.View;
import android.widget.ImageView;
import androidx.annotation.AttrRes;
import androidx.annotation.DrawableRes;
import app.organicmaps.R;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.util.ThemeUtils;
import app.organicmaps.util.UiUtils;
import app.organicmaps.widget.WheelProgressView;

public class DownloaderStatusIcon
{
  protected final ImageView mIcon;
  private final WheelProgressView mProgress;

  private static final SparseIntArray sIconsCache = new SparseIntArray();

  public DownloaderStatusIcon(View frame)
  {
    mIcon = frame.findViewById(R.id.downloader_status);
    mProgress = frame.findViewById(R.id.downloader_progress_wheel);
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

  protected int getStatus(CountryItem country)
  {
    return country.status;
  }

  protected float getProgress(CountryItem country)
  {
    return country.progress;
  }

  protected @AttrRes int selectIcon(CountryItem country)
  {
    final int status = getStatus(country);
    return switch (status)
    {
      case CountryItem.STATUS_DONE -> R.attr.status_done;
      case CountryItem.STATUS_DOWNLOADABLE, CountryItem.STATUS_PARTLY -> R.attr.status_downloadable;
      case CountryItem.STATUS_FAILED -> R.attr.status_failed;
      case CountryItem.STATUS_UPDATABLE -> R.attr.status_updatable;
      default -> throw new IllegalArgumentException("Inappropriate item status: " + status);
    };
  }

  private @DrawableRes int resolveIcon(@AttrRes int iconAttr)
  {
    int res = sIconsCache.get(iconAttr);
    if (res == 0)
    {
      res = ThemeUtils.getResource(mIcon.getContext(), R.attr.downloaderTheme, iconAttr);
      sIconsCache.put(iconAttr, res);
    }

    return res;
  }

  protected void updateIcon(CountryItem country)
  {
    @AttrRes
    int iconAttr = selectIcon(country);
    @DrawableRes
    int icon = resolveIcon(iconAttr);

    mIcon.setImageResource(icon);
  }

  public void update(CountryItem country)
  {
    final int status = getStatus(country);
    boolean pending = (status == CountryItem.STATUS_ENQUEUED);
    boolean inProgress = CountryItem.isDownloading(status);

    UiUtils.showIf(inProgress, mProgress);
    UiUtils.showIf(!inProgress, mIcon);
    mProgress.setPending(pending);

    if (inProgress)
    {
      if (!pending)
        mProgress.setProgress(Math.round(getProgress(country)));
      return;
    }

    updateIcon(country);
  }

  public static void clearCache()
  {
    sIconsCache.clear();
  }
}
