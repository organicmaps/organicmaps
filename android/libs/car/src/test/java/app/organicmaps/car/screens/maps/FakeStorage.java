package app.organicmaps.car.screens.maps;

import androidx.annotation.NonNull;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Map;
import java.util.Set;
import java.util.function.Consumer;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

/** Serves a maps tree in place of the native storage and records the storage requests. */
@Implements(MapManager.class)
public final class FakeStorage
{
  public static final String ROOT = "Countries";
  /** Bytes of a map file. */
  public static final long MAP_SIZE = 10L * 1024 * 1024;
  /** Bytes of a terrain block, neighbouring maps share them. */
  public static final long TERRAIN_SIZE = 5L * 1024 * 1024;
  /** Bytes of a downloaded map with its terrain. */
  public static final long LOCAL_SIZE = 100L * 1024 * 1024;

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
  /** Terrain blocks of the maps. */
  public static final Map<String, Set<String>> terrain = new HashMap<>();
  /** Maps with the latest version, while their status may still be outdated because of terrain. */
  public static final Set<String> latest = new HashSet<>();
  public static final Set<String> edited = new HashSet<>();
  /** Maps around any location. */
  public static final List<String> nearMe = new ArrayList<>();
  public static final List<String> downloaded = new ArrayList<>();
  public static final List<String> updated = new ArrayList<>();
  public static final List<String> retried = new ArrayList<>();
  public static final List<String> cancelled = new ArrayList<>();
  public static final List<String> deleted = new ArrayList<>();
  public static final List<MapManager.StorageCallback> callbacks = new ArrayList<>();
  /** The maps of the last overall progress request. */
  public static final List<String> progressMaps = new ArrayList<>();
  /** Downloaded and total bytes of all maps. */
  public static long[] progress = {0, 0};
  /** Called for every queued map, the native storage may report its status synchronously. */
  public static Consumer<String> onQueue = id -> {};

  public static void reset()
  {
    progress = new long[] {0, 0};
    onQueue = id -> {};
    sNodes.clear();
    terrain.clear();
    latest.clear();
    edited.clear();
    nearMe.clear();
    downloaded.clear();
    updated.clear();
    retried.clear();
    cancelled.clear();
    deleted.clear();
    callbacks.clear();
    progressMaps.clear();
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

  public static void setEdited(@NonNull String id, boolean hasChanges)
  {
    if (hasChanges)
      edited.add(id);
    else
      edited.remove(id);
  }

  /** Sends a status change of a map to the subscribers. */
  public static void notify(@NonNull String id, int status)
  {
    notify(id, status, 0);
  }

  public static void notify(@NonNull String id, int status, int errorCode)
  {
    final List<MapManager.StorageCallbackData> data =
        List.of(new MapManager.StorageCallbackData(id, status, errorCode, true));
    for (final MapManager.StorageCallback callback : new ArrayList<>(callbacks))
    {
      if (callback != null)
        callback.onStatusChanged(data);
    }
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

  /** Like the native storage, a group has the most important status of its maps. */
  @Implementation
  protected static int nativeGetStatus(String id)
  {
    final List<String> leaves = new ArrayList<>();
    collectLeaves(id, leaves);
    int status = CountryItem.STATUS_DOWNLOADABLE;
    boolean allDone = true;
    for (final String leaf : leaves)
    {
      final int leafStatus = sNodes.get(leaf).status;
      allDone &= leafStatus == CountryItem.STATUS_DONE;
      status = Math.min(status, leafStatus);
    }
    if (allDone)
      return CountryItem.STATUS_DONE;
    return status == CountryItem.STATUS_DONE ? CountryItem.STATUS_PARTLY : status;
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
    // Only the maps are present, not their groups.
    item.present = sNodes.containsKey(item.id) && getChildren(item.id).isEmpty() && sNodes.get(item.id).present;
    for (final String leaf : leaves)
    {
      final Node node = sNodes.get(leaf);
      if (node.present)
      {
        ++item.childCount;
        item.size += LOCAL_SIZE;
      }
      if (node.status != CountryItem.STATUS_DONE)
        item.downloadSize += MAP_SIZE + TERRAIN_SIZE * getTerrain(leaf).size();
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
      // Like the native storage, the downloading maps are listed among the downloaded ones.
      if (!myMapsMode || item.status != CountryItem.STATUS_DOWNLOADABLE)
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
    progressMaps.clear();
    progressMaps.addAll(List.of(countries));
    return progress.clone();
  }

  /** Counts the shared terrain blocks once. */
  @Implementation
  protected static long nativeGetDownloadSize(String[] countries, boolean withTerrain)
  {
    final Set<String> leaves = new LinkedHashSet<>();
    for (final String id : countries)
    {
      final List<String> subtree = new ArrayList<>();
      collectLeaves(id, subtree);
      leaves.addAll(subtree);
    }
    long size = 0;
    final Set<String> blocks = new HashSet<>();
    for (final String leaf : leaves)
    {
      if (sNodes.get(leaf).status == CountryItem.STATUS_DONE)
        continue;
      size += MAP_SIZE;
      blocks.addAll(getTerrain(leaf));
    }
    return withTerrain ? size + TERRAIN_SIZE * blocks.size() : size;
  }

  @Implementation
  protected static boolean nativeHasUnsavedEditorChanges(String id)
  {
    return edited.contains(id);
  }

  @Implementation
  protected static String nativeGetName(String id)
  {
    return id;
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
    onQueue.accept(id);
  }

  @Implementation
  protected static void nativeRetry(String id)
  {
    retried.add(id);
    onQueue.accept(id);
  }

  @Implementation
  protected static void nativeUpdate(String id)
  {
    updated.add(id);
    onQueue.accept(id);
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
  private static Set<String> getTerrain(@NonNull String id)
  {
    final Set<String> blocks = terrain.get(id);
    return blocks == null ? Set.of() : blocks;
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
