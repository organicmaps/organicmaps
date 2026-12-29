package app.organicmaps.routing;

import static org.mockito.Mockito.doCallRealMethod;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.verify;

import android.app.Application;
import android.view.View;
import app.organicmaps.NavigationNativeShadows;
import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.widgets.speedlimit.CombinedSpeedView;
import app.organicmaps.sdk.widgets.speedlimit.CombinedSpeedViewController;
import app.organicmaps.widget.menu.NavMenu;
import java.lang.reflect.Field;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, manifest = Config.NONE, sdk = 33,
        shadows = NavigationNativeShadows.SpeedFormatting.class)
public class NavigationControllerTest
{
  @Test
  public void pedestrianTrackHidesSpeedWhenTransitRouterIsSelected() throws ReflectiveOperationException
  {
    checkSpeedVisibilityOnLocationLoss(Router.Transit, Router.Pedestrian, View.GONE);
  }

  @Test
  public void vehicleTrackShowsSpeedWhenPedestrianRouterIsSelected() throws ReflectiveOperationException
  {
    checkSpeedVisibilityOnLocationLoss(Router.Pedestrian, Router.Vehicle, View.VISIBLE);
  }

  private static void checkSpeedVisibilityOnLocationLoss(Router selected, Router rendered, int visibility)
      throws ReflectiveOperationException
  {
    final CombinedSpeedView speedView = mock(CombinedSpeedView.class);
    final CombinedSpeedViewController speedController = mock(CombinedSpeedViewController.class);
    final NavMenu navMenu = mock(NavMenu.class);
    final NavigationController controller = mock(NavigationController.class);
    setField(controller, "mSpeedView", speedView);
    setField(controller, "mSpeedController", speedController);
    setField(controller, "mNavMenu", navMenu);
    doCallRealMethod().when(controller).update(null);

    try (MockedStatic<Router> router = mockStatic(Router.class))
    {
      router.when(Router::get).thenReturn(selected);
      router.when(Router::getRender).thenReturn(rendered);
      controller.update(null);
    }

    verify(speedView).setVisibility(visibility);
    verify(speedController).setUnits("km/h");
    verify(speedController).setSpeed(0);
    verify(speedController).setSpeedLimit(null);
    verify(speedController).setAlertForced(false);
    verify(navMenu).update(null);
  }

  private static void setField(NavigationController controller, String name, Object value)
      throws ReflectiveOperationException
  {
    final Field field = NavigationController.class.getDeclaredField(name);
    field.setAccessible(true);
    field.set(controller, value);
  }
}
