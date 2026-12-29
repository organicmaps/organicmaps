package app.organicmaps.car.screens;

import static org.junit.Assert.assertEquals;
import static org.mockito.ArgumentMatchers.argThat;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.content.Context;
import androidx.car.app.CarContext;
import androidx.car.app.navigation.NavigationManager;
import androidx.car.app.navigation.model.Destination;
import androidx.car.app.navigation.model.Trip;
import androidx.lifecycle.LifecycleOwner;
import app.organicmaps.NavigationNativeShadows;
import app.organicmaps.StartupReadinessTest;
import app.organicmaps.car.util.Colors;
import app.organicmaps.car.util.ThemeUtils;
import app.organicmaps.routing.RoutePointLabels;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.car.RoutingUtils;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.location.LocationUtils;
import app.organicmaps.sdk.routing.CarDirection;
import app.organicmaps.sdk.routing.FollowedTrackInfo;
import app.organicmaps.sdk.routing.PedestrianDirection;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.routing.RoutingInfoListener;
import app.organicmaps.sdk.sound.TtsPlayer;
import app.organicmaps.sdk.util.log.Logger;
import java.lang.reflect.Constructor;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, manifest = Config.NONE, sdk = 33,
        shadows = {NavigationNativeShadows.SpeedFormatting.class, StartupReadinessTest.Sdk.class})
public class NavigationScreenTest
{
  private Renderer mRenderer;
  private RoutingInfo mInfo;

  @Before
  public void setUp()
  {
    mRenderer = mock(Renderer.class);
    mInfo = mock(RoutingInfo.class);
  }

  @Test
  public void cameraAlertDoesNotRequireKnownRoadLimit()
  {
    when(mInfo.isSpeedCamLimitExceeded()).thenReturn(true);
    NavigationScreen.updateSpeedLimit(mRenderer, true, mInfo);
    verify(mRenderer).setSpeedLimit(null);
    verify(mRenderer).setAlertForced(true);
  }

  @Test
  public void clearedCameraFlagClearsForcedAlert()
  {
    NavigationScreen.updateSpeedLimit(mRenderer, true, mInfo);
    verify(mRenderer).setAlertForced(false);
  }

  @Test
  public void missingRoutingInfoClearsForcedAlert()
  {
    NavigationScreen.updateSpeedLimit(mRenderer, true, null);
    verify(mRenderer).setAlertForced(false);
  }

  @Test
  public void stoppedNavigationClearsForcedAlert()
  {
    when(mInfo.isSpeedCamLimitExceeded()).thenReturn(true);
    NavigationScreen.updateSpeedLimit(mRenderer, false, mInfo);
    verify(mRenderer).setAlertForced(false);
  }

  @Test
  public void trackEndpointLabelMatchesThePhonePlanner()
  {
    for (final boolean reversed : new boolean[] {false, true})
    {
      for (final boolean endsAtGap : new boolean[] {false, true})
      {
        final FollowedTrackInfo track = track(reversed, endsAtGap);
        assertEquals(RoutePointLabels.trackDestination(track), NavigationScreen.getTrackEndpointLabel(track));
      }
    }
  }

  @Test
  public void namedTrackDestinationKeepsTheEndpointLabel()
  {
    final FollowedTrackInfo track = track(true, false);
    when(track.getName()).thenReturn("My Ride");
    final Context context = mock(Context.class);
    when(context.getString(NavigationScreen.getTrackEndpointLabel(track))).thenReturn("Track Start");

    final Destination destination = NavigationScreen.createTrackDestination(context, track);
    assertEquals("Track Start", destination.getName().toString());
    assertEquals("My Ride", destination.getAddress().toString());
  }

  private static FollowedTrackInfo track(boolean reversed, boolean endsAtGap)
  {
    final FollowedTrackInfo track = mock(FollowedTrackInfo.class);
    when(track.isReversed()).thenReturn(reversed);
    when(track.endsAtGap()).thenReturn(endsAtGap);
    return track;
  }

  @Test
  public void currentSpeedAndLimitUseTheSameProcessedSnapshot() throws ReflectiveOperationException
  {
    final Constructor<?> constructor = RoutingInfo.class.getDeclaredConstructors()[0];
    constructor.setAccessible(true);
    final RoutingInfo info = (RoutingInfo) constructor.newInstance(
        null, null, "", "", null, "", null, 0.0, CarDirection.NoTurn, CarDirection.NoTurn, PedestrianDirection.NoTurn,
        0, 0, null, 0.0, 0.0, 12.0, 8.0, true, false);
    NavigationScreen.updateSpeedLimit(mRenderer, true, info);
    verify(mRenderer).setCurrentSpeed(43, "km/h");
    verify(mRenderer).setSpeedLimit(29);
    verify(mRenderer).setAlertForced(true);
  }
  @Test
  public void locationLossClearsSpeedButKeepsThePublishedTrip() throws ReflectiveOperationException
  {
    final CarContext context = mock(CarContext.class);
    final OrganicMaps sdk = mock(OrganicMaps.class);
    final NavigationManager manager = mock(NavigationManager.class);
    final RoutingController controller = mock(RoutingController.class);
    final Trip active = mock(Trip.class);
    final Constructor<?> constructor = RoutingInfo.class.getDeclaredConstructors()[0];
    constructor.setAccessible(true);
    final RoutingInfo measured = (RoutingInfo) constructor.newInstance(
        null, null, "", "", null, "", null, 0.0, CarDirection.NoTurn, CarDirection.NoTurn, PedestrianDirection.NoTurn,
        0, 0, null, 0.0, 0.0, 12.0, 8.0, true, false);
    when(context.getCarService(NavigationManager.class)).thenReturn(manager);
    when(sdk.getLocationHelper()).thenReturn(mock(LocationHelper.class));
    when(controller.isNavigating()).thenReturn(true);
    when(controller.getCachedRoutingInfo()).thenReturn(measured);

    try (MockedStatic<RoutingController> routing = mockStatic(RoutingController.class);
         MockedStatic<RoutingUtils> trips = mockStatic(RoutingUtils.class);
         MockedStatic<ThemeUtils> theme = mockStatic(ThemeUtils.class);
         MockedStatic<LocationUtils> location = mockStatic(LocationUtils.class);
         MockedStatic<TtsPlayer> tts = mockStatic(TtsPlayer.class); MockedStatic<Logger> log = mockStatic(Logger.class))
    {
      routing.when(RoutingController::get).thenReturn(controller);
      trips.when(() -> RoutingUtils.createTrip(context, measured, null, null, Colors.DISTANCE)).thenReturn(active);
      trips.when(() -> RoutingUtils.createTrip(context, null, null, null, Colors.DISTANCE)).thenCallRealMethod();

      final NavigationScreen screen = new NavigationScreen.Builder(context, sdk, mRenderer).build();
      screen.onCreate(mock(LifecycleOwner.class));
      final ArgumentCaptor<RoutingInfoListener> listener = ArgumentCaptor.forClass(RoutingInfoListener.class);
      verify(controller).addRoutingInfoListener(listener.capture());
      verify(manager).updateTrip(active);

      listener.getValue().onRoutingInfoUpdated(null);

      verify(manager, never()).updateTrip(argThat(trip -> trip != null && trip.isLoading()));
      verify(mRenderer).setCurrentSpeed(0, "km/h");
      verify(mRenderer).setSpeedLimit(null);
      verify(mRenderer).setAlertForced(false);
    }
  }
}
