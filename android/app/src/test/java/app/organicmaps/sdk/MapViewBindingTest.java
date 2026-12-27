package app.organicmaps.sdk;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.robolectric.Shadows.shadowOf;

import android.app.Application;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.sdk.location.LocationHelper;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class MapViewBindingTest
{
  @Test
  public void surfaceCallbacksStartAtBindingAndSurviveUntilSurfaceDestruction()
  {
    final MapView view = new MapView(RuntimeEnvironment.getApplication());
    final var holder = shadowOf(view).getFakeSurfaceHolder();
    assertTrue(holder.getCallbacks().isEmpty());
    final MapController controller =
        new MapController(view, mock(LocationHelper.class), mock(MapRenderingListener.class), null, false);
    assertEquals(1, holder.getCallbacks().size());
    final var callback = holder.getCallbacks().iterator().next();
    controller.onDestroy(mock(LifecycleOwner.class));
    assertTrue(holder.getCallbacks().contains(callback));
    callback.surfaceDestroyed(holder);
  }
}
