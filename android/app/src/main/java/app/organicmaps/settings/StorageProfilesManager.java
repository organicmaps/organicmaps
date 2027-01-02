package app.organicmaps.settings;

import android.content.Context;
import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import app.organicmaps.R;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import app.organicmaps.sdk.util.concurrency.UiThread;
import app.organicmaps.sdk.util.log.Logger;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CopyOnWriteArrayList;
import org.json.JSONArray;
import org.json.JSONObject;

public final class StorageProfilesManager
{
  private static final String TAG = StorageProfilesManager.class.getSimpleName();
  public interface ProfilesUpdatedListener
  {
    void onStorageProfilesUpdated();
  }

  private static final StorageProfilesManager INSTANCE = new StorageProfilesManager();
  private final List<StorageProfile> mProfiles = new ArrayList<>();
  private final CopyOnWriteArrayList<ProfilesUpdatedListener> mListeners = new CopyOnWriteArrayList<>();
  private boolean mIsLoaded = false;

  private StorageProfilesManager() {}

  @NonNull
  public static StorageProfilesManager getInstance(@NonNull Context context)
  {
    INSTANCE.ensureLoaded(context.getApplicationContext());
    return INSTANCE;
  }

  @NonNull
  public static StorageProfilesManager getInstance()
  {
    return INSTANCE;
  }

  public void addProfilesUpdatedListener(@NonNull ProfilesUpdatedListener listener)
  {
    mListeners.addIfAbsent(listener);
  }

  public void removeProfilesUpdatedListener(@NonNull ProfilesUpdatedListener listener)
  {
    mListeners.remove(listener);
  }

  private void notifyProfilesUpdatedOnUi()
  {
    UiThread.run(() -> {
      for (ProfilesUpdatedListener listener : mListeners)
        listener.onStorageProfilesUpdated();
    });
  }

  private synchronized void ensureLoaded(@NonNull Context appContext)
  {
    if (mIsLoaded)
      return;

    AndroidSecretStorage.init(appContext);
    loadFromNative();
    mIsLoaded = true;
  }

  public synchronized void reloadFromNative()
  {
    if (!mIsLoaded)
      return;

    loadFromNative();
  }

  @NonNull
  public List<StorageProfile> getProfiles()
  {
    synchronized (mProfiles)
    {
      return mProfiles;
    }
  }

  @Nullable
  public StorageProfile findById(@Nullable String id)
  {
    if (id == null)
      return null;
    synchronized (mProfiles)
    {
      for (StorageProfile profile : mProfiles)
      {
        if (profile.id.equals(id))
          return profile;
      }
    }
    return null;
  }

  public void save(@NonNull StorageProfile profile)
  {
    synchronized (mProfiles)
    {
      boolean updated = false;
      for (int i = 0; i < mProfiles.size(); i++)
      {
        if (mProfiles.get(i).id.equals(profile.id))
        {
          mProfiles.set(i, profile);
          updated = true;
          break;
        }
      }
      if (!updated)
        mProfiles.add(profile);
    }

    try
    {
      nativeSaveProfile(toJson(profile).toString());
    }
    catch (Exception e)
    {
      Logger.e(TAG, "Failed to save storage profile", e);
      ;
    }
  }

  public void delete(@NonNull StorageProfile profile)
  {
    boolean removed;
    synchronized (mProfiles)
    {
      removed = mProfiles.remove(profile);
    }
    if (removed)
      nativeDeleteProfile(profile.id);
  }

  public void persistOrderAndVisibility()
  {
    try
    {
      JSONArray array = new JSONArray();
      synchronized (mProfiles)
      {
        for (StorageProfile p : mProfiles)
          array.put(toJson(p));
      }
      nativeSaveAll(array.toString());
    }
    catch (Exception e)
    {
      Logger.e(TAG, "Failed to save storage profile", e);
      ;
    }
  }

  private void loadFromNative()
  {
    List<StorageProfile> loaded = new ArrayList<>();
    try
    {
      String json = nativeInitAndLoad();
      JSONArray array = new JSONArray(json);
      for (int i = 0; i < array.length(); i++)
      {
        JSONObject obj = array.getJSONObject(i);
        String id = obj.getString("id");
        String name = obj.getString("name");
        StorageProfile.Type type = StorageProfile.Type.valueOf(obj.optString("type", StorageProfile.Type.SFTP.name()));
        boolean autoSync = obj.optBoolean("autoSync", true);

        StorageProfile profile = new StorageProfile(id, name, type, autoSync);
        int interval = obj.optInt("autoSyncIntervalMinutes", StorageProfile.DEFAULT_AUTO_SYNC_INTERVAL_MINUTES);
        profile.autoSyncIntervalMinutes = Math.max(StorageProfile.MIN_AUTO_SYNC_INTERVAL_MINUTES,
                                                   Math.min(StorageProfile.MAX_AUTO_SYNC_INTERVAL_MINUTES, interval));
        profile.host = obj.optString("host", "");
        profile.port = obj.optInt("port", 22);
        profile.username = obj.optString("username", "");
        profile.password = obj.optString("password", "");
        profile.remotePath = obj.optString("remotePath", "/");
        profile.syncAllFolders = obj.optBoolean("syncAllFolders", true);

        profile.folderIds.clear();
        JSONArray foldersArr = obj.optJSONArray("folderIds");
        if (foldersArr != null)
        {
          for (int j = 0; j < foldersArr.length(); j++)
          {
            String fId = foldersArr.optString(j, "");
            if (!fId.isEmpty())
              profile.folderIds.add(fId);
          }
        }

        profile.lastSync = obj.optLong("lastSync", 0L);
        loaded.add(profile);
      }
    }
    catch (Exception e)
    {
      Logger.e(TAG, "Failed to load storage profile", e);
      ;
    }

    synchronized (mProfiles)
    {
      mProfiles.clear();
      mProfiles.addAll(loaded);
    }
  }

  public boolean tryAutoSyncAll(@NonNull String trigger)
  {
    try
    {
      boolean updated = nativeTryAutoSyncAll(trigger);
      StorageAutoSyncScheduler.getInstance().clearPendingLocalChanges();
      return updated;
    }
    finally
    {
      StorageSyncNotifier.dismiss(app.organicmaps.MwmApplication.sInstance);
    }
  }

  @Keep
  @SuppressWarnings("unused")
  private static void onNativeAutoSyncProfileStarted(@NonNull String profileName)
  {
    StorageSyncNotifier.showSyncing(app.organicmaps.MwmApplication.sInstance, profileName);
  }

  @Keep
  @SuppressWarnings("unused")
  private static void onNativeLocalBookmarksChanged()
  {
    StorageAutoSyncScheduler.getInstance().scheduleLocalChangeSync();
  }

  @Keep
  @SuppressWarnings("unused")
  private static void onNativeBookmarksStartupReady()
  {
    StorageAutoSyncScheduler.getInstance().scheduleStartupSync();
  }

  @Keep
  @SuppressWarnings("unused")
  private static void onNativeAutoSyncCompleted()
  {
    INSTANCE.reloadFromNative();
    INSTANCE.notifyProfilesUpdatedOnUi();
  }

  @NonNull
  private static JSONObject toJson(@NonNull StorageProfile p) throws Exception
  {
    JSONObject obj = new JSONObject();
    obj.put("id", p.id);
    obj.put("name", p.name);
    obj.put("type", p.type.name());
    obj.put("autoSync", p.autoSync);
    obj.put("autoSyncIntervalMinutes", p.autoSyncIntervalMinutes);
    obj.put("host", p.host);
    obj.put("port", p.port);
    obj.put("username", p.username);
    obj.put("password", p.password);
    obj.put("remotePath", p.remotePath);
    obj.put("syncAllFolders", p.syncAllFolders);

    JSONArray foldersArr = new JSONArray();
    for (String fId : p.folderIds)
      foldersArr.put(fId);
    obj.put("folderIds", foldersArr);

    obj.put("lastSync", p.lastSync);
    return obj;
  }

  @NonNull
  public static String formatFoldersSummary(@NonNull StorageProfile profile, @NonNull Context context)
  {
    if (profile.syncAllFolders)
      return context.getString(R.string.storage_all_folders);

    if (profile.folderIds.isEmpty())
      return "";

    List<String> resolvedNames = new ArrayList<>();
    for (BookmarkCategory category : BookmarkManager.INSTANCE.getCategories())
    {
      String catSyncId = BookmarkManager.INSTANCE.getCategorySyncId(category.getId());
      if (profile.folderIds.contains(catSyncId))
        resolvedNames.add(category.getName());
    }

    if (resolvedNames.isEmpty())
      return "";

    return android.text.TextUtils.join(", ", resolvedNames);
  }

  @NonNull
  public static String resolveFolderName(@NonNull String folderSyncId)
  {
    if (folderSyncId.isEmpty())
      return "";

    for (BookmarkCategory category : BookmarkManager.INSTANCE.getCategories())
    {
      String catSyncId = BookmarkManager.INSTANCE.getCategorySyncId(category.getId());
      if (folderSyncId.equals(catSyncId))
        return category.getName();
    }
    return "";
  }

  private static native String nativeInitAndLoad();
  private static native void nativeSaveProfile(@NonNull String profileJson);
  private static native void nativeDeleteProfile(@NonNull String profileId);
  private static native void nativeSaveAll(@NonNull String profilesJson);
  private static native boolean nativeTryAutoSyncAll(@NonNull String trigger);

  public interface TestConnectionCallback
  {
    void onResult(boolean success, boolean isReadOnly, @NonNull String errorMessage);
  }

  private final java.util.concurrent.ExecutorService mNetworkExecutor =
      java.util.concurrent.Executors.newSingleThreadExecutor();

  public void testConnection(@NonNull StorageProfile profile, @NonNull TestConnectionCallback callback)
  {
    final String profileJson;
    try
    {
      profileJson = toJson(profile).toString();
    }
    catch (Exception e)
    {
      callback.onResult(false, false, e.getMessage() != null ? e.getMessage() : "JSON serialization error");
      return;
    }

    mNetworkExecutor.execute(() -> {
      String resultJson = nativeTestConnection(profileJson);
      boolean ok = false;
      boolean readOnly = false;
      String error = "";
      try
      {
        JSONObject resObj = new JSONObject(resultJson);
        ok = resObj.optBoolean("ok", false);
        readOnly = resObj.optBoolean("readOnly", false);
        error = resObj.optString("error", "");
      }
      catch (Exception e)
      {
        error = "Invalid response from native core";
      }

      final boolean finalOk = ok;
      final boolean finalReadOnly = readOnly;
      final String finalError = error;
      UiThread.run(() -> callback.onResult(finalOk, finalReadOnly, finalError));
    });
  }

  private static native String nativeTestConnection(@NonNull String profileJson);

  public static class SyncConflictItem
  {
    @NonNull
    public final String folderName;
    public final int bookmarksCount;
    public final int tracksCount;

    public SyncConflictItem(@NonNull String folderName, int bookmarksCount, int tracksCount)
    {
      this.folderName = folderName;
      this.bookmarksCount = bookmarksCount;
      this.tracksCount = tracksCount;
    }
  }

  public interface SyncCallback
  {
    void onSuccess(boolean isReadOnly, int totalCount, int updatedCount, long newLastSyncMs);
    void onConflict(@NonNull List<SyncConflictItem> conflicts);
    void onError(@NonNull String errorMessage);
  }

  public void syncProfile(@NonNull StorageProfile profile, @NonNull String conflictResolution,
                          @NonNull SyncCallback callback)
  {
    final String profileId = profile.id;
    final String profileName = profile.name;
    mNetworkExecutor.execute(() -> {
      StorageSyncNotifier.showSyncing(app.organicmaps.MwmApplication.sInstance, profileName);
      final String resultJson;
      try
      {
        resultJson = nativeSyncProfile(profileId, conflictResolution);
      }
      finally
      {
        StorageSyncNotifier.dismiss(app.organicmaps.MwmApplication.sInstance);
      }

      try
      {
        JSONObject resObj = new JSONObject(resultJson);
        String status = resObj.optString("status", "error");

        if ("success".equals(status))
        {
          boolean isReadOnly = resObj.optBoolean("isReadOnly", false);
          int totalCount = resObj.optInt("totalCount", 0);
          int updatedCount = resObj.optInt("updatedCount", 0);
          long lastSync = resObj.optLong("lastSync", System.currentTimeMillis());

          StorageAutoSyncScheduler.getInstance().clearPendingLocalChanges();

          UiThread.run(() -> {
            profile.lastSync = lastSync;
            callback.onSuccess(isReadOnly, totalCount, updatedCount, lastSync);
          });
        }
        else if ("conflict".equals(status))
        {
          List<SyncConflictItem> conflicts = new ArrayList<>();
          JSONArray arr = resObj.optJSONArray("conflicts");
          if (arr != null)
          {
            for (int i = 0; i < arr.length(); i++)
            {
              JSONObject item = arr.getJSONObject(i);
              conflicts.add(new SyncConflictItem(item.optString("folderName", ""), item.optInt("bookmarksCount", 0),
                                                 item.optInt("tracksCount", 0)));
            }
          }
          UiThread.run(() -> callback.onConflict(conflicts));
        }
        else
        {
          String error = resObj.optString("error", "Unknown sync error");
          UiThread.run(() -> callback.onError(error));
        }
      }
      catch (Exception e)
      {
        UiThread.run(() -> callback.onError("Invalid sync response from native core"));
      }
    });
  }

  private static native String nativeSyncProfile(@NonNull String profileId, @NonNull String conflictResolution);
}
