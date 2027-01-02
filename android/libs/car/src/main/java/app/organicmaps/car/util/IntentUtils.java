package app.organicmaps.car.util;

import android.app.PendingIntent;
import android.content.ComponentName;
import android.content.Intent;
import android.net.Uri;
import androidx.annotation.NonNull;
import androidx.car.app.CarContext;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.notification.CarPendingIntent;
import app.organicmaps.api.Const;
import app.organicmaps.car.CarAppServiceBase;
import app.organicmaps.car.intent.CarGeoIntentHandlers;
import app.organicmaps.car.intent.CarIntentContext;
import app.organicmaps.car.screens.NavigationScreen;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.display.DisplayManager;
import app.organicmaps.sdk.display.DisplayType;

public final class IntentUtils
{
  /// Handles an intent the car app was started or resumed with.
  /// @return {@code false} if the intent has to be processed again after the phone hands the display over to the car.
  public static boolean processIntent(@NonNull CarContext carContext, @NonNull OrganicMaps organicMapsContext,
                                      @NonNull Renderer surfaceRenderer, @NonNull DisplayManager displayManager,
                                      boolean isDebug, @NonNull Intent intent)
  {
    final CarIntentContext context =
        new CarIntentContext(carContext, organicMapsContext, surfaceRenderer, displayManager, isDebug);
    if (CarGeoIntentHandlers.createGeoIntentProcessor(context).processIntent(intent))
      return !context.isWaitingForCarDisplay();

    if (Intent.ACTION_VIEW.equals(intent.getAction()))
      processViewIntent(carContext, displayManager, intent);
    return true;
  }

  @NonNull
  public static PendingIntent createSearchIntent(@NonNull CarContext context, @NonNull String query)
  {
    final String uri = "geo:0,0?q=" + Uri.encode(query);
    final ComponentName component = new ComponentName(context, CarAppServiceBase.getCarServiceClass());
    final Intent intent = new Intent(Intent.ACTION_VIEW).setComponent(component).setData(Uri.parse(uri));
    return CarPendingIntent.getCarApp(context, 0, intent, 0);
  }

  private static void processViewIntent(@NonNull CarContext carContext, @NonNull DisplayManager displayManager,
                                        @NonNull Intent intent)
  {
    final Uri uri = intent.getData();
    if (uri != null && Const.API_SCHEME.equals(uri.getScheme())
        && CarAppServiceBase.API_CAR_HOST.equals(uri.getSchemeSpecificPart())
        && CarAppServiceBase.ACTION_SHOW_NAVIGATION_SCREEN.equals(uri.getFragment()))
    {
      final ScreenManager screenManager = carContext.getCarService(ScreenManager.class);
      final Screen top = screenManager.getTop();
      if (!displayManager.isCarDisplayUsed())
        displayManager.changeDisplay(DisplayType.Car);
      if (!(top instanceof NavigationScreen))
        screenManager.popTo(NavigationScreen.MARKER);
    }
  }

  private IntentUtils() {}
}
