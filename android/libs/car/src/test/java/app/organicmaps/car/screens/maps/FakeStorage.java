package app.organicmaps.car.screens.maps;

import androidx.annotation.NonNull;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

/** Serves a maps tree in place of the native storage and records the storage requests. */
@Implements(MapManager.class)
public final class FakeStorage
{
  public static final String ROOT = "Countries";

  private static final class Node
  {
    final String parent;
    int status;
    boolean present;

    Node(String parent, int status, boolean present)
    {
      this.parent = parent;
      this.status = status;
      this.present = present;
    }
  }

  private static final Map<String, Node> sNodes = new LinkedHashMap<>();
  /** Maps with the latest version, while their status may still be outdated because of terrain. */
  public static final Set<String> latest = new HashSet<>();
  /** Maps around any location. */
  public static final List<String> nearMe = new ArrayList<>();
  public static final List<String> downloaded = new ArrayList<>();
  public static final List<String> updated = new ArrayList<>();
  public static final List<String> cancelled = new ArrayList<>();
  public static final List<String> deleted = new ArrayList<>();
  public static final List<MapManager.StorageCallback> callbacks = new ArrayList<>();

  public static void reset()
  {
    sNodes.clear();
    latest.clear();
    nearMe.clear();
    downloaded.clear();
    updated.clear();
    cancelled.clear();
    deleted.clear();
    callbacks.clear();
  }

  public static void add(@NonNull String id, @NonNull String parent, int status, boolean present)
  {
    sNodes.put(id, new Node(parent, status, present));
  }

  public static void setStatus(@NonNull String id, int status, boolean present)
  {
    final Node node = sNodes.get(id);
    node.status = status;
    node.present = present;
  }

  @Implementation
  protected static String nativeGetRoot()
  {
    return ROOT;
  }

  @Implementation
  protected static boolean nativeIsLeaf(String id)
  {
    return getChildren(id).isEmpty();
  }

  @Implementation
  protected static int nativeGetStatus(String id)
  {
    final List<String> leaves = new ArrayList<>();
    collectLeaves(id, leaves);
    if (leaves.size() == 1)
      return sNodes.get(leaves.get(0)).status;
    // A group has the status of its most important leaf.
    int status = CountryItem.STATUS_DONE;
    for (final String leaf : leaves)
    {
      final int leafStatus = sNodes.get(leaf).status;
      if (leafStatus == CountryItem.STATUS_UPDATABLE || leafStatus == CountryItem.STATUS_FAILED
          || (leafStatus == CountryItem.STATUS_DOWNLOADABLE && status == CountryItem.STATUS_DONE))
        status = leafStatus;
    }
    return status;
  }

  @Implementation
  protected static void nativeGetAttributes(CountryItem item)
  {
    final List<String> leaves = new ArrayList<>();
    collectLeaves(item.id, leaves);
    item.name = item.id;
    item.totalChildCount = leaves.size();
    item.childCount = 0;
    item.size = 0;
    item.downloadSize = 0;
    item.status = nativeGetStatus(item.id);
    item.present = false;
    for (final String leaf : leaves)
    {
      final Node node = sNodes.get(leaf);
      if (node.present)
      {
        item.present = true;
        ++item.childCount;
        item.size += 100;
      }
      if (node.status != CountryItem.STATUS_DONE)
        item.downloadSize += 10;
    }
  }

  @Implementation
  protected static void nativeListItems(String root, double lat, double lon, boolean hasLocation, boolean myMapsMode,
                                        List<CountryItem> result)
  {
    if (hasLocation && !myMapsMode)
    {
      for (final String id : nearMe)
      {
        final CountryItem item = new CountryItem(id);
        nativeGetAttributes(item);
        item.category = CountryItem.CATEGORY_NEAR_ME;
        if (!item.present)
          result.add(item);
      }
    }
    for (final String child : getChildren(root))
    {
      final CountryItem item = new CountryItem(child);
      nativeGetAttributes(item);
      item.category = myMapsMode ? CountryItem.CATEGORY_DOWNLOADED : CountryItem.CATEGORY_AVAILABLE;
      if (!myMapsMode || item.present)
        result.add(item);
    }
  }

  @Implementation
  protected static boolean nativeHasLatestVersion(String id)
  {
    return latest.contains(id);
  }

  @Implementation
  protected static long[] nativeGetOverallProgressBytes(String[] countries)
  {
    return new long[] {0, 0};
  }

  @Implementation
  protected static boolean nativeHasUnsavedEditorChanges(String id)
  {
    return false;
  }

  @Implementation
  protected static void nativeEnableDownloadOn3g()
  {}

  @Implementation
  protected static int nativeSubscribe(MapManager.StorageCallback callback)
  {
    callbacks.add(callback);
    return callbacks.size();
  }

  @Implementation
  protected static void nativeUnsubscribe(int slot)
  {
    callbacks.set(slot - 1, null);
  }

  @Implementation
  protected static void nativeDownload(String id, boolean withTerrain)
  {
    downloaded.add(id);
  }

  @Implementation
  protected static void nativeUpdate(String id)
  {
    updated.add(id);
  }

  @Implementation
  protected static void nativeCancel(String id, boolean withTerrain)
  {
    cancelled.add(id);
  }

  @Implementation
  protected static void nativeDelete(String id)
  {
    deleted.add(id);
  }

  @NonNull
  private static List<String> getChildren(@NonNull String id)
  {
    final List<String> children = new ArrayList<>();
    for (final Map.Entry<String, Node> node : sNodes.entrySet())
    {
      if (id.equals(node.getValue().parent))
        children.add(node.getKey());
    }
    return children;
  }

  private static void collectLeaves(@NonNull String id, @NonNull List<String> leaves)
  {
    final List<String> children = getChildren(id);
    if (children.isEmpty())
      leaves.add(id);
    for (final String child : children)
      collectLeaves(child, leaves);
  }
}
