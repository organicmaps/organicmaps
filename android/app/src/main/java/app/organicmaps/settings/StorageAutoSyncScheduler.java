package app.organicmaps.settings;

import android.content.Context;
import androidx.annotation.NonNull;
import androidx.work.Constraints;
import androidx.work.Data;
import androidx.work.ExistingPeriodicWorkPolicy;
import androidx.work.ExistingWorkPolicy;
import androidx.work.NetworkType;
import androidx.work.OneTimeWorkRequest;
import androidx.work.PeriodicWorkRequest;
import androidx.work.WorkManager;
import java.util.concurrent.TimeUnit;

public final class StorageAutoSyncScheduler
{
  private static final String WORK_NAME_STARTUP = "om_storage_sync_startup";
  private static final String WORK_NAME_LOCAL = "om_storage_sync_local";
  private static final String WORK_NAME_PERIODIC = "om_storage_sync_periodic";

  private static final long STARTUP_DELAY_SECONDS = 10L;
  private static final long LOCAL_DEBOUNCE_SECONDS = 30L;
  private static final long STARTUP_COOLDOWN_MS = TimeUnit.MINUTES.toMillis(3);
  private static final long PERIODIC_INTERVAL_MINUTES = 15L;

  private static final StorageAutoSyncScheduler INSTANCE = new StorageAutoSyncScheduler();

  private Context mAppContext;
  private boolean mIsInitialized = false;
  private volatile boolean mHasPendingLocalChanges = false;
  private long mLastStartupScheduledMs = 0L;

  private StorageAutoSyncScheduler() {}

  @NonNull
  public static StorageAutoSyncScheduler getInstance()
  {
    return INSTANCE;
  }

  public synchronized void init(@NonNull Context context)
  {
    if (mIsInitialized)
      return;

    mAppContext = context.getApplicationContext();
    mIsInitialized = true;

    ensurePeriodicSyncScheduled();
  }

  public void scheduleStartupSync()
  {
    if (!mIsInitialized || mAppContext == null)
      return;

    long now = System.currentTimeMillis();
    if (now - mLastStartupScheduledMs < STARTUP_COOLDOWN_MS)
      return;
    mLastStartupScheduledMs = now;

    enqueueOneTimeWork(WORK_NAME_STARTUP, StorageSyncWorker.TRIGGER_STARTUP, STARTUP_DELAY_SECONDS,
                       ExistingWorkPolicy.KEEP);
  }

  public void scheduleLocalChangeSync()
  {
    if (!mIsInitialized || mAppContext == null)
      return;

    mHasPendingLocalChanges = true;
    enqueueOneTimeWork(WORK_NAME_LOCAL, StorageSyncWorker.TRIGGER_LOCAL_CHANGE, LOCAL_DEBOUNCE_SECONDS,
                       ExistingWorkPolicy.REPLACE);
  }

  public void clearPendingLocalChanges()
  {
    mHasPendingLocalChanges = false;
    if (mIsInitialized && mAppContext != null)
      WorkManager.getInstance(mAppContext).cancelUniqueWork(WORK_NAME_LOCAL);
  }

  public void onForeground()
  {
    scheduleStartupSync();
  }

  public void onBackground()
  {
    if (!mIsInitialized || mAppContext == null || !mHasPendingLocalChanges)
      return;

    mHasPendingLocalChanges = false;
    enqueueOneTimeWork(WORK_NAME_LOCAL, StorageSyncWorker.TRIGGER_LOCAL_CHANGE, 0L, ExistingWorkPolicy.REPLACE);
  }

  private void ensurePeriodicSyncScheduled()
  {
    Constraints constraints =
        new Constraints.Builder().setRequiredNetworkType(NetworkType.CONNECTED).setRequiresBatteryNotLow(true).build();

    Data inputData =
        new Data.Builder().putString(StorageSyncWorker.KEY_TRIGGER, StorageSyncWorker.TRIGGER_PERIODIC).build();

    PeriodicWorkRequest request =
        new PeriodicWorkRequest.Builder(StorageSyncWorker.class, PERIODIC_INTERVAL_MINUTES, TimeUnit.MINUTES)
            .setConstraints(constraints)
            .setInputData(inputData)
            .build();

    WorkManager.getInstance(mAppContext)
        .enqueueUniquePeriodicWork(WORK_NAME_PERIODIC, ExistingPeriodicWorkPolicy.UPDATE, request);
  }

  private void enqueueOneTimeWork(@NonNull String uniqueName, @NonNull String trigger, long delaySeconds,
                                  @NonNull ExistingWorkPolicy policy)
  {
    Constraints constraints = new Constraints.Builder().setRequiredNetworkType(NetworkType.CONNECTED).build();

    Data inputData = new Data.Builder().putString(StorageSyncWorker.KEY_TRIGGER, trigger).build();

    OneTimeWorkRequest.Builder builder =
        new OneTimeWorkRequest.Builder(StorageSyncWorker.class).setConstraints(constraints).setInputData(inputData);

    if (delaySeconds > 0)
      builder.setInitialDelay(delaySeconds, TimeUnit.SECONDS);

    WorkManager.getInstance(mAppContext).enqueueUniqueWork(uniqueName, policy, builder.build());
  }
}
