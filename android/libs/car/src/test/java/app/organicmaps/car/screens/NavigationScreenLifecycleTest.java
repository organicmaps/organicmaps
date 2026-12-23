package app.organicmaps.car.screens;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNotSame;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.Mockito.CALLS_REAL_METHODS;
import static org.mockito.Mockito.clearInvocations;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.spy;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.os.Looper;
import androidx.car.app.AppManager;
import androidx.car.app.OnDoneCallback;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.model.Action;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Template;
import androidx.car.app.navigation.model.Destination;
import androidx.car.app.navigation.model.NavigationTemplate;
import androidx.car.app.navigation.model.Trip;
import androidx.car.app.testing.TestCarContext;
import androidx.car.app.testing.navigation.TestNavigationManager;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.R;
import app.organicmaps.car.util.ThemeUtils;
import app.organicmaps.sdk.CarAppSessionReadinessTest;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.Map;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.routing.FollowedTrackInfo;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.sound.TtsPlayer;
import app.organicmaps.sdk.util.Distance;
import app.organicmaps.sdk.util.log.Logger;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

// Runs the screen in the AndroidX screen stack with its navigation manager and the routing controller;
// location, JNI and the theme are mocked.
@RunWith(RobolectricTestRunner.class)
@Config(shadows = {NavigationScreenLifecycleTest.Sdk.class, NavigationScreenLifecycleTest.NativeFramework.class,
                   NavigationScreenLifecycleTest.NativeMap.class, CarAppSessionReadinessTest.Formatting.class})
public class NavigationScreenLifecycleTest
{
  private final RoutingController mRouting = spy(new RoutingController());
  private final Renderer mRenderer = mock(Renderer.class);
  private final List<MockedStatic<?>> mStatics = new ArrayList<>();
  private MockedStatic<ThemeUtils> mTheme;
  private TestCarContext mContext;
  private ScreenManager mScreens;
  private TestNavigationManager mNavigation;
  private OrganicMaps mSdk;
  private NavigationScreen mScreen;

  @Before
  public void startCarNavigation() throws ReflectiveOperationException
  {
    final MockedStatic<RoutingController> controller = mockStatic(RoutingController.class);
    controller.when(RoutingController::get).thenReturn(mRouting);
    mStatics.add(controller);
    mTheme = mockStatic(ThemeUtils.class);
    mStatics.add(mTheme);
    final MockedStatic<TtsPlayer> tts = mockStatic(TtsPlayer.class);
    tts.when(TtsPlayer::getState).thenReturn(TtsPlayer.State.READY_ON);
    mStatics.add(tts);
    mStatics.add(mockStatic(Logger.class));
    doReturn(false).when(mRouting).isFollowingTrack();
    doReturn(Router.Vehicle).when(mRouting).getLastRouterType();
    doReturn(null).when(mRouting).getStartPoint();
    doReturn(null).when(mRouting).getEndPoint();
    setState("NAVIGATION");
    NativeFramework.sDeletedSavedRoutes = 0;
    when(mRenderer.isRenderingActive()).thenReturn(true);

    mSdk = mock(OrganicMaps.class);
    when(mSdk.getLocationHelper()).thenReturn(mock(LocationHelper.class));

    mContext = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    // The fake host requests a template on every change; building one needs resources and the map engine.
    mContext.overrideCarService(AppManager.class, mock(AppManager.class));
    mContext.getLifecycleOwner().mRegistry.setCurrentState(Lifecycle.State.RESUMED);
    mScreens = mContext.getCarService(ScreenManager.class);
    mNavigation = mContext.getCarService(TestNavigationManager.class);
    mScreens.push(screen());
  }

  @After
  public void closeMocks()
  {
    for (final MockedStatic<?> mocked : mStatics)
      mocked.close();
  }

  @Test
  public void hostStopEndsNavigationBeforeTheNextGuidanceUpdate() throws ReflectiveOperationException
  {
    showGuidance();
    // AndroidX ends its navigation at once and rejects trip updates from then on.
    mNavigation.onStopNavigation();
    publishGuidance(offTrack());
    assertTrue(mRouting.isNavigating());

    shadowOf(Looper.getMainLooper()).idle();
    verify(mRouting).cancel(false);
    assertGuidanceClosed();
    assertEquals(0, NativeFramework.sDeletedSavedRoutes);
  }

  @Test
  public void hostStopEndsNavigationCoveredByAnotherScreen()
  {
    showGuidance();
    final Screen settings = screen();
    mScreens.push(settings);
    mNavigation.onStopNavigation();
    shadowOf(Looper.getMainLooper()).idle();
    assertFalse(mRouting.isNavigating());
    assertSame(settings, mScreens.getTop());
    assertFalse(mScreens.getScreenStack().contains(mScreen));
  }

  @Test
  public void carTrackNavigationKeepsItsGuidance() throws ReflectiveOperationException
  {
    navigateTrackByCar();
    showGuidance();
    // The screen resumes again once a screen opened above it closes.
    final Screen settings = screen();
    mScreens.push(settings);
    settings.finish();
    assertSame(mScreen, mScreens.getTop());
    final int trips = mNavigation.getTripsSent().size();
    publishGuidance(offTrack());
    assertEquals(trips + 1, mNavigation.getTripsSent().size());
    final Trip active = mNavigation.getTripsSent().get(trips);
    assertFalse(active.isLoading());
    clearInvocations(mRenderer);

    publishGuidance(null);

    assertEquals(trips + 1, mNavigation.getTripsSent().size());
    assertSame(active, mNavigation.getTripsSent().get(trips));
    verify(mRenderer).setCurrentSpeed(0, "km/h");
    verify(mRenderer).setSpeedLimit(null);
    verify(mRenderer).setAlertForced(false);
  }

  @Test
  public void offTrackTripNamesTheTrackEndpointWithoutAManeuver() throws ReflectiveOperationException
  {
    navigateTrackByCar();
    showGuidance();
    publishGuidance(offTrack());
    final List<Trip> trips = mNavigation.getTripsSent();
    final Trip trip = trips.get(trips.size() - 1);
    assertFalse(trip.isLoading());
    assertTrue(trip.getSteps().isEmpty());
    final Destination destination = trip.getDestinations().get(0);
    assertEquals(mContext.getString(R.string.navigate_track_finish), destination.getName().toString());
    assertEquals("My Ride", destination.getAddress().toString());

    final NavigationTemplate template = (NavigationTemplate) mScreen.onGetTemplate();
    assertNull(template.getNavigationInfo());
    assertNotNull(template.getDestinationTravelEstimate());
  }

  @Test
  public void hostStopEndsCarTrackNavigation()
  {
    navigateTrackByCar();
    showGuidance();
    mNavigation.onStopNavigation();
    shadowOf(Looper.getMainLooper()).idle();
    verify(mRouting).cancel(false);
    assertGuidanceClosed();
  }

  @Test
  public void stopButtonEndsCarTrackNavigation()
  {
    navigateTrackByCar();
    showGuidance();
    click(stopAction());
    verify(mRouting).cancel(true);
    assertGuidanceClosed();
  }

  @Test
  public void hostStopLeavesATrackLeftToThePhoneAlone() throws ReflectiveOperationException
  {
    showGuidance();
    // The phone returned the track to its preview before the queued Stop arrived.
    doReturn(true).when(mRouting).isFollowingTrack();
    setState("PREPARE");
    mNavigation.onStopNavigation();
    shadowOf(Looper.getMainLooper()).idle();
    verify(mRouting, never()).cancel(anyBoolean());
    assertTrue(mRouting.isPlanning());
    assertNotSame(mScreen, mScreens.getTop());
  }

  @Test
  public void disconnectedCarLeavesThePhoneNavigating()
  {
    showGuidance();
    // AndroidX reports Stop to the app while it destroys the session, before the screens are destroyed.
    mNavigation.onStopNavigation();
    mContext.getLifecycleOwner().mRegistry.setCurrentState(Lifecycle.State.DESTROYED);
    shadowOf(Looper.getMainLooper()).idle();
    assertTrue(mRouting.isNavigating());
  }

  @Test
  public void stopButtonEndsTheTripAndItsSavedRoute()
  {
    showGuidance();
    click(stopAction());
    verify(mRouting).cancel(true);
    assertGuidanceClosed();
    assertEquals(1, NativeFramework.sDeletedSavedRoutes);
  }

  @Test
  public void staleStopButtonLeavesALaterTripAlone()
  {
    showGuidance();
    final Action stop = stopAction();
    // The trip that showed the button has ended; the host still delivers its click.
    mScreen.finish();
    click(stop);
    assertTrue(mRouting.isNavigating());
  }

  @Test
  public void stopButtonCoveredByAnotherScreenLeavesTheTripAlone()
  {
    showGuidance();
    final Action stop = stopAction();
    mScreens.push(screen());
    click(stop);
    assertTrue(mRouting.isNavigating());
  }

  @Test
  public void stopButtonClickedWhileTheCarDisconnectsLeavesThePhoneNavigating()
  {
    showGuidance();
    final Action stop = stopAction();
    // The session is destroyed and its screen stack cleared before the queued click runs.
    mContext.getLifecycleOwner().mRegistry.setCurrentState(Lifecycle.State.DESTROYED);
    click(stop);
    shadowOf(Looper.getMainLooper()).idle();
    assertTrue(mRouting.isNavigating());
  }

  @Test
  public void closedGuidanceRestoresTheMapStyleOfTheCar()
  {
    showGuidance();
    mScreen.finish();
    mTheme.verify(() -> ThemeUtils.update(mContext, true), times(2));
  }

  @Test
  public void guidanceHiddenByThePhoneLeavesTheMapStyleToThePhone()
  {
    // Continue on phone disabled the car renderer; the phone ends the trip and updates the style itself.
    showGuidance();
    when(mRenderer.isRenderingActive()).thenReturn(false);
    mScreen.finish();
    mTheme.verify(() -> ThemeUtils.update(any(), anyBoolean()), times(1));
  }

  private void showGuidance()
  {
    mScreen = new NavigationScreen.Builder(mContext, mSdk, mRenderer).build();
    mScreens.push(mScreen);
  }

  // The host clicks the action of the template it was sent.
  private Action stopAction()
  {
    final NavigationTemplate template = (NavigationTemplate) mScreen.onGetTemplate();
    final List<Action> actions = template.getActionStrip().getActions();
    return actions.get(actions.size() - 1);
  }

  private static void click(Action action)
  {
    action.getOnClickDelegate().sendClick(mock(OnDoneCallback.class));
  }

  private void assertGuidanceClosed()
  {
    assertFalse(mRouting.isNavigating());
    assertNotSame(mScreen, mScreens.getTop());
    assertEquals(Lifecycle.State.DESTROYED, mScreen.getLifecycle().getCurrentState());
  }

  private void navigateTrackByCar()
  {
    doReturn(true).when(mRouting).isFollowingTrack();
    final FollowedTrackInfo track = mock(FollowedTrackInfo.class);
    when(track.getName()).thenReturn("My Ride");
    doReturn(track).when(mRouting).getFollowedTrackInfo();
  }

  // Off a followed track the core keeps the destination estimate but drops the maneuver.
  private static RoutingInfo offTrack() throws ReflectiveOperationException
  {
    final RoutingInfo info = mock(RoutingInfo.class, CALLS_REAL_METHODS);
    setFinal(info, "distToTarget", new Distance(1.5, "1.5", (byte) 1));
    setFinal(info, "distToTurn", new Distance(-1.0, "", (byte) 0));
    setFinal(info, "currentStreet", "");
    return info;
  }

  private static void setFinal(RoutingInfo info, String name, Object value) throws ReflectiveOperationException
  {
    final Field field = RoutingInfo.class.getField(name);
    field.setAccessible(true);
    field.set(info, value);
  }

  private void publishGuidance(RoutingInfo info) throws ReflectiveOperationException
  {
    final Method callback = RoutingController.class.getDeclaredMethod("onRoutingInfoUpdated", RoutingInfo.class);
    callback.setAccessible(true);
    callback.invoke(mRouting, info);
  }

  private void setState(String name) throws ReflectiveOperationException
  {
    final Field state = RoutingController.class.getDeclaredField("mState");
    state.setAccessible(true);
    state.set(mRouting, Arrays.stream(state.getType().getEnumConstants())
                            .filter(value -> value.toString().equals(name))
                            .findFirst()
                            .orElseThrow());
  }

  private Screen screen()
  {
    return new Screen(mContext) {
      @Override
      public Template onGetTemplate()
      {
        return new MessageTemplate.Builder("Screen").build();
      }
    };
  }

  @Implements(OrganicMaps.class)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }

  @Implements(Map.class)
  public static class NativeMap
  {
    @Implementation
    protected static boolean nativeIsEngineCreated()
    {
      return false;
    }
  }

  @Implements(Framework.class)
  public static class NativeFramework
  {
    static int sDeletedSavedRoutes;
    @Implementation
    protected static void nativeRouteRemoveElevationActivePoint()
    {}
    @Implementation
    protected static void nativeDeleteSavedRoutePoints()
    {
      ++sDeletedSavedRoutes;
    }
    @Implementation
    protected static void nativeCloseRouting()
    {}
  }
}
