package app.organicmaps.sdk.downloader;

import android.text.TextUtils;
import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import app.organicmaps.sdk.util.StringUtils;

/**
 * Class representing a single item in countries hierarchy.
 * Fields are filled by native code.
 */
// Used by JNI.
@Keep
@SuppressWarnings("unused")
public final class CountryItem implements Comparable<CountryItem>
{
  private static String sRootId;

  // Must correspond to ItemCategory in MapManager.cpp
  public static final int CATEGORY_NEAR_ME = 0;
  public static final int CATEGORY_DOWNLOADED = 1;
  public static final int CATEGORY_AVAILABLE = 2;
  public static final int CATEGORY__LAST = CATEGORY_AVAILABLE;

  // Must correspond to NodeStatus in storage_defines.hpp
  public static final int STATUS_UNKNOWN = 0;
  public static final int STATUS_PROGRESS = 1; // Downloading or updating an mwm or its terrain.
  public static final int STATUS_APPLYING = 2; // Applying downloaded diff for an old mwm.
  public static final int STATUS_ENQUEUED = 3; // An mwm is waiting for downloading in the queue.
  public static final int STATUS_FAILED = 4; // An error happened while downloading
  public static final int STATUS_UPDATABLE = 5; // A newer mwm in countries.json, or missing or failed terrain.
  public static final int STATUS_DONE = 6; // Downloaded mwm(s) is up to date. No need to update it.
  public static final int STATUS_DOWNLOADABLE = 7; // An mwm can be downloaded but not downloaded yet.
  public static final int STATUS_PARTLY = 8; // Leafs of group node has a mix of STATUS_DONE and STATUS_DOWNLOADABLE.

  // Must correspond to NodeErrorCode in storage_defines.hpp
  public static final int ERROR_NONE = 0;
  public static final int ERROR_UNKNOWN = 1;
  public static final int ERROR_OOM = 2;
  public static final int ERROR_NO_INTERNET = 3;

  public final String id;
  public String directParentId;
  public String topmostParentId;

  public String name;
  public String directParentName;
  public String topmostParentName;
  public String description;

  public long size;
  public long downloadSize;

  public int childCount;
  public int totalChildCount;

  public int category;
  public int status;
  // Map files only. The combined status also includes terrain.
  public int mapStatus;
  public int errorCode;
  public boolean present;

  /**
   * This value represents the percentage of download (values span from 0 to 95, the rest is validation)
   */
  public float progress;
  // Map files only. The combined progress also includes terrain.
  public float mapProgress;
  public long downloadedBytes;
  public long bytesToDownload;

  // Internal ID for grouping under headers in the list
  public int headerId;
  // Internal field to store search result name
  @Nullable
  public String searchResultName;

  private static void ensureRootIdKnown()
  {
    if (sRootId == null)
      sRootId = MapManager.nativeGetRoot();
  }

  public CountryItem(String id)
  {
    this.id = id;
  }

  @Override
  public int hashCode()
  {
    return id.hashCode();
  }

  @SuppressWarnings("SimplifiableIfStatement")
  @Override
  public boolean equals(Object other)
  {
    if (this == other)
      return true;

    if (other == null || getClass() != other.getClass())
      return false;

    return id.equals(((CountryItem) other).id);
  }

  @Override
  public int compareTo(@NonNull CountryItem another)
  {
    int catDiff = (category - another.category);
    if (catDiff != 0)
      return catDiff;

    return name.compareTo(another.name);
  }

  public void update()
  {
    MapManager.nativeGetAttributes(this);

    ensureRootIdKnown();
    if (TextUtils.equals(sRootId, directParentId))
      directParentId = "";
  }

  public void updateProgress(MapManager.Progress progress)
  {
    updateProgress(progress.getDownloadedBytes(), progress.getTotalBytes());
    updateMapProgress(progress.mwmDownloaded, progress.mwmTotal);
  }

  // Also called from JNI.
  private void updateMapProgress(long downloadedBytes, long bytesToDownload)
  {
    mapProgress = toPercent(downloadedBytes, bytesToDownload);
  }

  public void updateProgress(long downloadedBytes, long bytesToDownload)
  {
    this.downloadedBytes = downloadedBytes;
    this.bytesToDownload = bytesToDownload;
    progress = toPercent(downloadedBytes, bytesToDownload);
  }

  // Reserve the final 5% for validation, registration, and applying diffs.
  private static float toPercent(long downloadedBytes, long bytesToDownload)
  {
    return bytesToDownload == 0 ? 0 : downloadedBytes * 95.0f / bytesToDownload;
  }

  public long getDisplaySize(boolean downloadedMode)
  {
    if (status == STATUS_DONE || (status == STATUS_PARTLY && downloadedMode))
      return size;
    if (isDownloading(status))
      return bytesToDownload;
    return downloadSize;
  }

  @NonNull
  public static CountryItem fill(String countryId)
  {
    CountryItem res = new CountryItem(countryId);
    res.update();
    return res;
  }

  public static boolean isDownloading(int status)
  {
    return status == STATUS_ENQUEUED || status == STATUS_PROGRESS || status == STATUS_APPLYING;
  }

  public static boolean isRoot(String id)
  {
    ensureRootIdKnown();
    return sRootId.equals(id);
  }

  public static String getRootId()
  {
    ensureRootIdKnown();
    return sRootId;
  }

  public boolean isExpandable()
  {
    return (totalChildCount > 1);
  }

  @Override
  public String toString()
  {
    return "{ id: \"" + id + "\", directParentId: \"" + directParentId + "\", topmostParentId: \"" + topmostParentId
  + "\", category: \"" + category + "\", name: \"" + name + "\", directParentName: \"" + directParentName
  + "\", topmostParentName: \"" + topmostParentName + "\", present: " + present + ", status: " + status
  + ", mapStatus: " + mapStatus + ", errorCode: " + errorCode + ", headerId: " + headerId + ", size: " + size
  + ", downloadSize: " + downloadSize + ", childCount: " + childCount + ", totalChildCount: " + totalChildCount
  + ", progress: " + StringUtils.formatUsingUsLocale("%.2f", progress) + "% }";
  }
}
