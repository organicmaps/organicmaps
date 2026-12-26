package app.organicmaps.settings;

import androidx.annotation.NonNull;
import androidx.annotation.StringRes;
import app.organicmaps.R;
import java.util.ArrayList;
import java.util.List;
import java.util.UUID;

public class StorageProfile
{
  public static final int MIN_AUTO_SYNC_INTERVAL_MINUTES = 15;
  public static final int MAX_AUTO_SYNC_INTERVAL_MINUTES = 600;
  public static final int DEFAULT_AUTO_SYNC_INTERVAL_MINUTES = 60;

  public enum Type
  {
    SFTP(R.string.storage_type_sftp),
    WEBDAV(R.string.storage_type_webdav);

    @StringRes
    public final int titleRes;

    Type(@StringRes int titleRes)
    {
      this.titleRes = titleRes;
    }
  }

  @NonNull
  public final String id;
  @NonNull
  public String name;
  @NonNull
  public Type type;
  public boolean autoSync;
  public int autoSyncIntervalMinutes = DEFAULT_AUTO_SYNC_INTERVAL_MINUTES;

  @NonNull
  public String host = "";
  public int port = 22;
  @NonNull
  public String username = "";
  @NonNull
  public String password = "";
  @NonNull
  public String remotePath = "/";
  public boolean syncAllFolders = true;
  @NonNull
  public List<String> folderIds = new ArrayList<>();
  public long lastSync = 0L;

  public StorageProfile(@NonNull String name, @NonNull Type type, boolean autoSync)
  {
    this(UUID.randomUUID().toString().replace("-", ""), name, type, autoSync);
  }

  public StorageProfile(@NonNull String id, @NonNull String name, @NonNull Type type, boolean autoSync)
  {
    this.id = id;
    this.name = name;
    this.type = type;
    this.autoSync = autoSync;
  }
}
