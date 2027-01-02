package app.organicmaps.car.screens.permissions;

import android.Manifest;
import android.app.PendingIntent;
import android.content.Intent;
import android.os.Build;
import androidx.annotation.NonNull;
import androidx.annotation.RequiresPermission;
import androidx.car.app.CarContext;
import androidx.car.app.model.Action;
import androidx.car.app.model.CarIcon;
import androidx.car.app.model.Header;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Template;
import androidx.core.app.NotificationChannelCompat;
import androidx.core.app.NotificationCompat;
import androidx.core.app.NotificationManagerCompat;
import androidx.core.content.ContextCompat;
import androidx.core.graphics.drawable.IconCompat;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.R;
import app.organicmaps.car.util.UserActionRequired;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.screens.BaseScreen;
import app.organicmaps.sdk.location.LocationUtils;
import app.organicmaps.sdk.util.concurrency.UiThread;

public class RequestPermissionsScreenWithNotification extends BaseScreen implements UserActionRequired
{
  public static final int NOTIFICATION_ID = RequestPermissionsScreenWithNotification.class.getSimpleName().hashCode();

  private static final String CHANNEL_ID = "ANDROID_AUTO_PERMISSIONS";
  private static final long PERMISSION_CHECK_INTERVAL_MS = 500;
  private final Runnable mPermissionCheck = this::checkPermissions;
  @NonNull
  private final Runnable mPermissionsGrantedCallback;

  public RequestPermissionsScreenWithNotification(@NonNull CarContext carContext,
                                                  @NonNull OrganicMaps organicMapsContext,
                                                  @NonNull Runnable permissionsGrantedCallback)
  {
    super(carContext, organicMapsContext);
    mPermissionsGrantedCallback = permissionsGrantedCallback;
  }

  @NonNull
  @Override
  protected Template onGetTemplateImpl()
  {
    final MessageTemplate.Builder builder =
        new MessageTemplate.Builder(getCarContext().getString(R.string.aa_location_permissions_request));

    final Header.Builder headerBuilder = new Header.Builder();
    headerBuilder.setStartHeaderAction(Action.APP_ICON);
    headerBuilder.setTitle(getCarContext().getString(R.string.aa_grant_permissions));
    builder.setHeader(headerBuilder.build());

    builder.setIcon(
        new CarIcon.Builder(IconCompat.createWithResource(getCarContext(), R.drawable.ic_location_off)).build());
    return builder.build();
  }

  @Override
  @RequiresPermission(value = Manifest.permission.POST_NOTIFICATIONS)
  public void onStart(@NonNull LifecycleOwner owner)
  {
    super.onStart(owner);
    if (!LocationUtils.checkFineLocationPermission(getCarContext()))
      sendPermissionsRequestNotification();
    UiThread.runLater(mPermissionCheck);
  }

  @Override
  public void onStop(@NonNull LifecycleOwner owner)
  {
    super.onStop(owner);
    UiThread.cancelDelayedTasks(mPermissionCheck);
  }

  @Override
  public void onDestroy(@NonNull LifecycleOwner owner)
  {
    super.onDestroy(owner);
    NotificationManagerCompat.from(getCarContext()).cancel(NOTIFICATION_ID);
  }

  private void checkPermissions()
  {
    if (!LocationUtils.checkFineLocationPermission(getCarContext()))
    {
      UiThread.runLater(mPermissionCheck, PERMISSION_CHECK_INTERVAL_MS);
      return;
    }

    // The callback can show a route that waited for this screen, so the screen leaves the stack first.
    finish();
    mPermissionsGrantedCallback.run();
  }

  @RequiresPermission(value = Manifest.permission.POST_NOTIFICATIONS)
  private void sendPermissionsRequestNotification()
  {
    final int FLAG_IMMUTABLE = Build.VERSION.SDK_INT < Build.VERSION_CODES.M ? 0 : PendingIntent.FLAG_IMMUTABLE;
    final Intent contentIntent = new Intent(getCarContext(), RequestPermissionsActivity.class);
    final PendingIntent pendingIntent = PendingIntent.getActivity(getCarContext(), 0, contentIntent,
                                                                  PendingIntent.FLAG_CANCEL_CURRENT | FLAG_IMMUTABLE);

    final NotificationManagerCompat manager = NotificationManagerCompat.from(getCarContext());
    manager.createNotificationChannel(
        new NotificationChannelCompat.Builder(CHANNEL_ID, NotificationManagerCompat.IMPORTANCE_HIGH)
            .setName(getCarContext().getString(R.string.car_notification_channel_name))
            .build());

    final NotificationCompat.Builder builder = new NotificationCompat.Builder(getCarContext(), CHANNEL_ID);
    builder.setCategory(NotificationCompat.CATEGORY_NAVIGATION)
        .setPriority(NotificationCompat.PRIORITY_HIGH)
        .setVisibility(NotificationCompat.VISIBILITY_PUBLIC)
        .setOngoing(true)
        .setShowWhen(false)
        .setOnlyAlertOnce(true)
        .setSmallIcon(R.drawable.ic_location_crosshair)
        .setColor(ContextCompat.getColor(getCarContext(), R.color.notification))
        .setContentTitle(getCarContext().getString(R.string.aa_request_permission_notification))
        .setContentIntent(pendingIntent);
    manager.notify(NOTIFICATION_ID, builder.build());
  }
}
