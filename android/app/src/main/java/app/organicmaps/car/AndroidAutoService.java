package app.organicmaps.car;

import android.content.Intent;
import androidx.annotation.NonNull;
import androidx.car.app.Screen;
import androidx.car.app.Session;
import androidx.car.app.SessionInfo;
import androidx.core.app.NotificationChannelCompat;
import androidx.core.app.NotificationManagerCompat;
import app.organicmaps.BuildConfig;
import app.organicmaps.MwmApplication;
import app.organicmaps.R;
import app.organicmaps.car.screens.ErrorScreen;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.CarType;
import app.organicmaps.sdk.car.CarTypeHelper;
import app.organicmaps.sdk.util.Config;
import app.organicmaps.sdk.util.log.Logger;
import java.io.IOException;

public final class AndroidAutoService extends CarAppServiceBase
{
  @NonNull
  private static final String TAG = AndroidAutoService.class.getSimpleName();

  @NonNull
  public static final String ANDROID_AUTO_NOTIFICATION_CHANNEL_ID = "ANDROID_AUTO";

  public AndroidAutoService()
  {
    super(/* isDebug */ BuildConfig.DEBUG);
  }

  @NonNull
  @Override
  public Session onCreateSession(@NonNull SessionInfo sessionInfo)
  {
    final MwmApplication app = MwmApplication.from(this);
    final OrganicMaps sdk = app.getOrganicMaps();
    try
    {
      app.initOrganicMaps();
    }
    catch (IOException e)
    {
      Logger.e(TAG, "Failed to initialize the app", e);
      return storageErrorSession(sdk);
    }

    Config.setFirstStartDialogSeen(this);
    return new AndroidAutoSession(sdk, app.getDisplayManager(), sessionInfo, /* isDebug */ BuildConfig.DEBUG);
  }

  @NonNull
  private static Session storageErrorSession(@NonNull OrganicMaps sdk)
  {
    return new Session() {
      @NonNull
      @Override
      public Screen onCreateScreen(@NonNull Intent intent)
      {
        return new ErrorScreen.Builder(getCarContext(), sdk)
            .setTitle(R.string.dialog_error_storage_title)
            .setErrorMessage(R.string.dialog_error_storage_message)
            .setNegativeButton(R.string.close, getCarContext()::finishCarApp)
            .build();
      }
    };
  }

  @Override
  public void onCreate()
  {
    super.onCreate();
    createNotificationChannel();
    CarTypeHelper.setCarType(CarType.AndroidAuto);
  }

  private void createNotificationChannel()
  {
    final NotificationManagerCompat notificationManager = NotificationManagerCompat.from(this);
    final NotificationChannelCompat notificationChannel =
        new NotificationChannelCompat
            .Builder(ANDROID_AUTO_NOTIFICATION_CHANNEL_ID, NotificationManagerCompat.IMPORTANCE_MIN)
            .setName(getString(R.string.car_notification_channel_name))
            .setLightsEnabled(false) // less annoying
            .setVibrationEnabled(false) // less annoying
            .build();
    notificationManager.createNotificationChannel(notificationChannel);
  }
}
