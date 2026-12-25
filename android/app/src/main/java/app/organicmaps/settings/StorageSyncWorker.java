package app.organicmaps.settings;

import android.content.Context;
import androidx.annotation.NonNull;
import androidx.work.Worker;
import androidx.work.WorkerParameters;
import app.organicmaps.MwmApplication;
import app.organicmaps.sdk.util.concurrency.UiThread;
import java.util.concurrent.FutureTask;

public class StorageSyncWorker extends Worker
{
  public static final String KEY_TRIGGER = "sync_trigger";

  public static final String TRIGGER_STARTUP = "STARTUP";
  public static final String TRIGGER_LOCAL_CHANGE = "LOCAL_CHANGE";
  public static final String TRIGGER_PERIODIC = "PERIODIC";

  public StorageSyncWorker(@NonNull Context context, @NonNull WorkerParameters workerParams)
  {
    super(context, workerParams);
  }

  @NonNull
  @Override
  public Result doWork()
  {
    Context appContext = getApplicationContext();
    if (!isMapsReadyOnUiThread(appContext))
      return Result.success();

    String trigger = getInputData().getString(KEY_TRIGGER);
    if (trigger == null || trigger.isEmpty())
      trigger = TRIGGER_LOCAL_CHANGE;

    StorageProfilesManager.getInstance(appContext).tryAutoSyncAll(trigger);
    return Result.success();
  }

  private static boolean isMapsReadyOnUiThread(@NonNull Context appContext)
  {
    FutureTask<Boolean> task = new FutureTask<>(() -> MwmApplication.from(appContext).getMapsReadiness().isReady());
    UiThread.run(task);
    try
    {
      return task.get();
    }
    catch (Exception e)
    {
      return false;
    }
  }
}
