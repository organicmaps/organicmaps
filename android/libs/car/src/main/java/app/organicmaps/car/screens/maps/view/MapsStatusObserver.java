package app.organicmaps.car.screens.maps.view;

import androidx.annotation.NonNull;
import androidx.car.app.Screen;
import androidx.lifecycle.DefaultLifecycleObserver;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.sdk.downloader.MapManager;
import java.util.List;

/** Updates a maps screen on the status changes of the maps while it is shown. */
final class MapsStatusObserver implements DefaultLifecycleObserver, MapManager.StorageCallback
{
  @NonNull
  private final Screen mScreen;
  private int mSubscriptionSlot = 0;

  static void observe(@NonNull Screen screen)
  {
    screen.getLifecycle().addObserver(new MapsStatusObserver(screen));
  }

  private MapsStatusObserver(@NonNull Screen screen)
  {
    mScreen = screen;
  }

  @Override
  public void onResume(@NonNull LifecycleOwner owner)
  {
    if (mSubscriptionSlot == 0)
      mSubscriptionSlot = MapManager.nativeSubscribe(this);
  }

  @Override
  public void onPause(@NonNull LifecycleOwner owner)
  {
    if (mSubscriptionSlot != 0)
    {
      MapManager.nativeUnsubscribe(mSubscriptionSlot);
      mSubscriptionSlot = 0;
    }
  }

  @Override
  public void onStatusChanged(@NonNull List<MapManager.StorageCallbackData> data)
  {
    mScreen.invalidate();
  }

  @Override
  public void onProgress(String countryId, MapManager.Progress progress)
  {}
}
