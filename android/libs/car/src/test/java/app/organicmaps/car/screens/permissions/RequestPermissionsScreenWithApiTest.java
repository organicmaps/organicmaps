package app.organicmaps.car.screens.permissions;

import static android.Manifest.permission.ACCESS_FINE_LOCATION;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.mockito.Mockito.mock;
import static org.robolectric.Shadows.shadowOf;

import androidx.car.app.AppManager;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Template;
import androidx.car.app.testing.TestCarContext;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.sdk.OrganicMaps;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(shadows = RequestPermissionsScreenWithApiTest.Sdk.class)
public class RequestPermissionsScreenWithApiTest
{
  @Test
  public void grantedPermissionReportsOnceTheScreenLeftTheStack()
  {
    shadowOf(RuntimeEnvironment.getApplication()).grantPermissions(ACCESS_FINE_LOCATION);
    final TestCarContext context = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    context.overrideCarService(AppManager.class, mock(AppManager.class));
    context.getLifecycleOwner().mRegistry.setCurrentState(Lifecycle.State.RESUMED);
    final ScreenManager screens = context.getCarService(ScreenManager.class);
    screens.push(new Screen(context) {
      @Override
      public Template onGetTemplate()
      {
        return new MessageTemplate.Builder("Map").build();
      }
    });

    final int[] calls = {0};
    final Screen[] request = new Screen[1];
    // A route that waited for the request is shown from the callback, so the request must be gone by then.
    request[0] = new RequestPermissionsScreenWithApi(context, mock(OrganicMaps.class), () -> {
      ++calls[0];
      assertFalse(screens.getScreenStack().contains(request[0]));
    });
    screens.push(request[0]);
    assertEquals(1, calls[0]);
  }

  @Implements(OrganicMaps.class)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }
}
