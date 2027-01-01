package app.organicmaps.car.screens;

import static org.junit.Assert.assertEquals;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.Mockito.doCallRealMethod;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.mockito.Mockito.withSettings;
import static org.robolectric.Shadows.shadowOf;

import android.os.Looper;
import androidx.car.app.CarContext;
import androidx.car.app.CarToast;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.R;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.routing.RoutingController;
import java.lang.reflect.Field;
import java.util.ArrayList;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.Answers;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;

/** The "You have arrived!" toast belongs to arrival only, not to any other way navigation ends. */
@RunWith(RobolectricTestRunner.class)
public class NavigationScreenArrivalTest
{
  @Test
  public void arrivalNotifiesFinishedBeforeCancelling()
  {
    final List<String> events = new ArrayList<>();
    final RoutingController controller = new RoutingController() {
      @Override
      public boolean isNavigating()
      {
        return true;
      }

      @Override
      public boolean cancel()
      {
        events.add("cancel");
        return true;
      }
    };
    controller.attach(new RoutingController.Container() {
      @Override
      public void onNavigationFinished()
      {
        events.add("finished");
      }
    });
    controller.finishNavigation();
    assertEquals(List.of("finished", "cancel"), events);
  }

  @Test
  public void arrivalShowsToast() throws ReflectiveOperationException
  {
    checkToasts(NavigationScreen::onNavigationFinished, 1);
  }

  @Test
  public void carStopDoesNotShowToast() throws ReflectiveOperationException
  {
    // The controller reports the cancellation back to the attached screen.
    checkToasts(screen -> {
      screen.onStopNavigation();
      shadowOf(Looper.getMainLooper()).idle();
      screen.onNavigationCancelled();
    }, 0);
  }

  @Test
  public void assistantExitNavigationDoesNotShowToast() throws ReflectiveOperationException
  {
    // GoogleAssistantIntentHandler "exit_navigation" calls RoutingController.get().cancel(),
    // which only fires onNavigationCancelled().
    checkToasts(NavigationScreen::onNavigationCancelled, 0);
  }

  @Test
  public void notificationStopDoesNotShowToast() throws ReflectiveOperationException
  {
    // NavigationService STOP_NAVIGATION calls RoutingController.get().cancel(), same callback.
    checkToasts(NavigationScreen::onNavigationCancelled, 0);
  }

  private static void checkToasts(java.util.function.Consumer<NavigationScreen> end, int expected)
      throws ReflectiveOperationException
  {
    final CarContext context = mock(CarContext.class);
    when(context.getString(R.string.trip_finished)).thenReturn("arrived");
    final Lifecycle lifecycle = mock(Lifecycle.class);
    when(lifecycle.getCurrentState()).thenReturn(Lifecycle.State.STARTED);
    final LocationHelper location = mock(LocationHelper.class);
    final Renderer renderer = mock(Renderer.class);
    final NavigationScreen screen = mock(NavigationScreen.class, withSettings().defaultAnswer(invocation -> {
      return switch (invocation.getMethod().getName())
      {
        case "getCarContext" -> context;
        case "getLifecycle" -> lifecycle;
        case "getLocationHelper" -> location;
        case "getSurfaceRenderer" -> renderer;
        default -> Answers.RETURNS_DEFAULTS.answer(invocation);
      };
    }));
    final Field field = NavigationScreen.class.getDeclaredField("mRoutingController");
    field.setAccessible(true);
    field.set(screen, mock(RoutingController.class));
    doCallRealMethod().when(screen).onNavigationFinished();
    doCallRealMethod().when(screen).onNavigationCancelled();
    doCallRealMethod().when(screen).onStopNavigation();

    final CarToast toast = mock(CarToast.class);
    try (MockedStatic<CarToast> carToast = mockStatic(CarToast.class))
    {
      carToast.when(() -> CarToast.makeText(any(), any(CharSequence.class), anyInt())).thenReturn(toast);
      end.accept(screen);
      verify(toast, times(expected)).show();
    }
  }
}
