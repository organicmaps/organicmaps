package app.organicmaps.car.screens.permissions;

import static android.Manifest.permission.ACCESS_COARSE_LOCATION;
import static android.Manifest.permission.ACCESS_FINE_LOCATION;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verifyNoInteractions;
import static org.robolectric.Shadows.shadowOf;

import android.app.Application;
import androidx.car.app.AppManager;
import androidx.car.app.OnDoneCallback;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Template;
import androidx.car.app.testing.TestCarContext;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.R;
import app.organicmaps.car.screens.ErrorScreen;
import app.organicmaps.sdk.OrganicMaps;
import java.util.List;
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
    final TestCarContext context = createResumedContextWithMap();
    final ScreenManager screens = context.getCarService(ScreenManager.class);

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

  @Test
  @Config(sdk = 34)
  public void denialWhileResumedImmediatelyShowsTheLocationError()
  {
    final TestCarContext context = createResumedContextWithMap();
    final Runnable granted = mock(Runnable.class);
    final ScreenManager stack = context.getCarService(ScreenManager.class);
    stack.push(new RequestPermissionsScreenWithApi(context, mock(OrganicMaps.class), granted));

    final MessageTemplate template = (MessageTemplate) stack.getTop().onGetTemplate();
    template.getActions().get(0).getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
    context.getLastPermissionRequestInfo().getListener().onRequestPermissionsResult(
        List.of(), List.of(ACCESS_COARSE_LOCATION, ACCESS_FINE_LOCATION));

    assertTrue(stack.getTop() instanceof ErrorScreen);
    assertEquals(context.getString(R.string.location_is_disabled_long_text),
                 ((MessageTemplate) stack.getTop().onGetTemplate()).getMessage().toString());
    verifyNoInteractions(granted);
  }

  @Test
  @Config(sdk = 34)
  public void approximateGrantKeepsRequiredSetupUntilTheDriverChoosesClose()
  {
    final Application app = RuntimeEnvironment.getApplication();
    shadowOf(app).grantPermissions(ACCESS_COARSE_LOCATION);
    final TestCarContext context = createResumedContextWithMap();
    final Runnable granted = mock(Runnable.class);
    final RequestPermissionsScreenWithApi screen =
        new RequestPermissionsScreenWithApi(context, mock(OrganicMaps.class), granted);
    final ScreenManager stack = context.getCarService(ScreenManager.class);
    stack.push(screen);
    final MessageTemplate template = (MessageTemplate) screen.onGetTemplate();
    template.getActions().get(0).getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
    context.getLifecycleOwner().getRegistry().setCurrentState(Lifecycle.State.CREATED);
    context.getLastPermissionRequestInfo().getListener().onRequestPermissionsResult(List.of(ACCESS_COARSE_LOCATION),
                                                                                    List.of(ACCESS_FINE_LOCATION));
    assertSame(screen, stack.getTop());
    context.getLifecycleOwner().getRegistry().setCurrentState(Lifecycle.State.RESUMED);
    assertTrue(stack.getTop() instanceof ErrorScreen);
    assertEquals(context.getString(R.string.precise_location_is_disabled_long_text),
                 ((MessageTemplate) stack.getTop().onGetTemplate()).getMessage().toString());
    context.getOnBackPressedDispatcher().onBackPressed();
    assertSame(screen, stack.getTop());
    context.getOnBackPressedDispatcher().onBackPressed();
    assertFalse(context.hasCalledFinishCarApp());
    assertSame(screen, stack.getTop());
    final MessageTemplate required = (MessageTemplate) screen.onGetTemplate();
    assertEquals(context.getString(R.string.close), required.getActions().get(1).getTitle().toString());
    required.getActions().get(1).getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
    assertTrue(context.hasCalledFinishCarApp());
    verifyNoInteractions(granted);
  }

  private static TestCarContext createResumedContextWithMap()
  {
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
    return context;
  }

  @Implements(OrganicMaps.class)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }
}
