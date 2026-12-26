package app.organicmaps.settings;

import android.Manifest;
import android.content.Context;
import android.content.pm.PackageManager;
import android.os.Build;
import androidx.annotation.NonNull;
import androidx.core.app.NotificationChannelCompat;
import androidx.core.app.NotificationCompat;
import androidx.core.app.NotificationManagerCompat;
import androidx.core.content.ContextCompat;
import app.organicmaps.R;

public final class StorageSyncNotifier
{
  private static final String CHANNEL_ID = "storage_sync";
  private static final int NOTIFICATION_ID = 0x53594E43; // "SYNC"

  private StorageSyncNotifier() {}

  private static void ensureChannel(@NonNull Context context)
  {
    NotificationChannelCompat channel =
        new NotificationChannelCompat.Builder(CHANNEL_ID, NotificationManagerCompat.IMPORTANCE_LOW)
            .setName(context.getString(R.string.prefs_storage_profiles))
            .setShowBadge(false)
            .build();
    NotificationManagerCompat.from(context).createNotificationChannel(channel);
  }

  public static void showSyncing(@NonNull Context context, @NonNull String profileName)
  {
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU
        && ContextCompat.checkSelfPermission(context, Manifest.permission.POST_NOTIFICATIONS)
               != PackageManager.PERMISSION_GRANTED)
    {
      return;
    }

    ensureChannel(context);

    NotificationCompat.Builder builder = new NotificationCompat.Builder(context, CHANNEL_ID)
                                             .setSmallIcon(R.drawable.ic_share)
                                             .setContentTitle(context.getString(R.string.storage_syncing))
                                             .setContentText(profileName)
                                             .setOngoing(true)
                                             .setOnlyAlertOnce(true)
                                             .setProgress(0, 0, true)
                                             .setCategory(NotificationCompat.CATEGORY_PROGRESS)
                                             .setPriority(NotificationCompat.PRIORITY_LOW);

    NotificationManagerCompat.from(context).notify(NOTIFICATION_ID, builder.build());
  }

  public static void dismiss(@NonNull Context context)
  {
    NotificationManagerCompat.from(context).cancel(NOTIFICATION_ID);
  }
}
