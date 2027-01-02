package app.organicmaps.car;

import androidx.annotation.NonNull;
import androidx.car.app.Session;
import androidx.car.app.SessionInfo;
import androidx.core.app.NotificationManagerCompat;
import app.organicmaps.BuildConfig;
import app.organicmaps.MwmApplication;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.CarType;
import app.organicmaps.sdk.car.CarTypeHelper;
import app.organicmaps.sdk.display.DisplayManager;
import app.organicmaps.sdk.util.Config;
import app.organicmaps.sdk.util.log.Logger;
import java.io.IOException;

public final class AndroidAutoService extends CarAppServiceBase
{
  @NonNull
  private static final String TAG = AndroidAutoService.class.getSimpleName();

  @SuppressWarnings("NotNullFieldNotInitialized")
  @NonNull
  private OrganicMaps mOrganicMapsContext;
  @SuppressWarnings("NotNullFieldNotInitialized")
  @NonNull
  private DisplayManager mDisplayManager;
  private boolean mInitFailed = false;

  public AndroidAutoService()
  {
    super(/* isDebug */ BuildConfig.DEBUG);
  }

  @NonNull
  @Override
  public Session onCreateSession(@NonNull SessionInfo sessionInfo)
  {
    return new AndroidAutoSession(mOrganicMapsContext, mDisplayManager, sessionInfo, /* isDebug */ BuildConfig.DEBUG,
                                  mInitFailed);
  }

  @Override
  public void onCreate()
  {
    super.onCreate();
    // Older versions created this channel even when there was no permission prompt.
    NotificationManagerCompat.from(this).deleteNotificationChannel("ANDROID_AUTO");
    CarTypeHelper.setCarType(CarType.AndroidAuto);

    final MwmApplication app = MwmApplication.from(getApplicationContext());
    mOrganicMapsContext = app.getOrganicMaps();
    mDisplayManager = app.getDisplayManager();

    if (!mOrganicMapsContext.arePlatformAndCoreInitialized())
    {
      try
      {
        app.initOrganicMaps();
      }
      catch (IOException e)
      {
        Logger.e(TAG, "Failed to initialize the app: " + e.getMessage());
        mInitFailed = true;
      }
    }

    // TODO: Show dialog to the user
    Config.setFirstStartDialogSeen(getApplicationContext());
  }
}
