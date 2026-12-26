package app.organicmaps.sdk;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.clearInvocations;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockConstruction;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.mockito.Mockito.withSettings;

import android.content.Intent;
import android.net.Uri;
import androidx.car.app.CarContext;
import androidx.car.app.HandshakeInfo;
import androidx.car.app.Screen;
import androidx.car.app.ScreenManager;
import androidx.car.app.SessionInfo;
import androidx.car.app.model.MessageTemplate;
import androidx.car.app.model.Template;
import androidx.car.app.testing.SessionController;
import androidx.car.app.testing.TestCarContext;
import androidx.car.app.versioning.CarAppApiLevels;
import androidx.lifecycle.Lifecycle;
import app.organicmaps.car.CarAppSessionBase;
import app.organicmaps.car.screens.ErrorScreen;
import app.organicmaps.car.screens.NavigationScreen;
import app.organicmaps.car.screens.PlaceScreen;
import app.organicmaps.car.screens.download.DownloadMapsScreen;
import app.organicmaps.car.util.IntentUtils;
import app.organicmaps.car.util.ThemeUtils;
import app.organicmaps.car.util.UserActionRequired;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.car.CarSensorsManager;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.car.renderer.RendererFactory;
import app.organicmaps.sdk.display.DisplayManager;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.location.LocationState;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.StringUtils;
import app.organicmaps.sdk.util.log.Logger;
import java.util.ArrayList;
import java.util.List;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.MockedConstruction;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(shadows = {CarAppSessionReadinessTest.Sdk.class, CarAppSessionReadinessTest.Formatting.class,
                   CarAppSessionReadinessTest.Position.class, CarAppSessionReadinessTest.NativeFramework.class,
                   CarAppSessionReadinessTest.MapStorage.class})
public class CarAppSessionReadinessTest
{
  private final MapsReadiness mReadiness = new MapsReadiness();
  private final List<String> mDelivered = new ArrayList<>();
  private final RoutingController mRouting = mock(RoutingController.class);
  private final DisplayManager mDisplay = mock(DisplayManager.class);
  private MockedStatic<RoutingController> mController;
  private MockedStatic<RendererFactory> mRenderers;
  private MockedStatic<IntentUtils> mIntents;
  private MockedStatic<ThemeUtils> mTheme;
  private MockedStatic<Logger> mLogger;
  private MockedConstruction<CarSensorsManager> mSensors;
  private MockedConstruction<ScreenManager> mScreens;
  private Session mSession;
  private SessionController mLifecycle;
  private ScreenManager mManager;

  @Before
  public void createSession()
  {
    mController = mockStatic(RoutingController.class);
    mController.when(RoutingController::get).thenReturn(mRouting);
    mLogger = mockStatic(Logger.class);
    mTheme = mockStatic(ThemeUtils.class);
    mIntents = mockStatic(IntentUtils.class);
    mIntents.when(() -> IntentUtils.processIntent(any(), any(), any(), any(), any())).thenAnswer(call -> {
      final String data = ((Intent) call.getArgument(4)).getDataString();
      if (data != null)
        mDelivered.add(data);
      return null;
    });
    final TestCarContext context = TestCarContext.createCarContext(RuntimeEnvironment.getApplication());
    context.updateHandshakeInfo(new HandshakeInfo("test", CarAppApiLevels.getLatest()));
    final OrganicMaps sdk = mock(OrganicMaps.class);
    when(sdk.getLocationHelper()).thenReturn(mock(LocationHelper.class));
    when(sdk.getMapsReadiness()).thenReturn(mReadiness);
    when(mDisplay.isCarDisplayUsed()).thenReturn(true);
    final Renderer renderer = mock(Renderer.class);
    mRenderers = mockStatic(RendererFactory.class);
    mRenderers.when(() -> RendererFactory.create(any(), any(), any(), any())).thenReturn(renderer);
    mSensors = mockConstruction(CarSensorsManager.class);
    mScreens = mockConstruction(ScreenManager.class);
    mSession = new Session(sdk, mDisplay);
    mManager = mScreens.constructed().get(0);
    when(mManager.getTop()).thenReturn(mock(Screen.class));
    mLifecycle = new SessionController(mSession, context, new Intent(Intent.ACTION_MAIN));
    mLifecycle.moveToState(Lifecycle.State.CREATED);
  }

  @After
  public void closeSession()
  {
    if (mLifecycle != null)
      mLifecycle.moveToState(Lifecycle.State.DESTROYED);
    mScreens.close();
    mSensors.close();
    mRenderers.close();
    mIntents.close();
    mTheme.close();
    mLogger.close();
    mController.close();
  }

  @Test
  public void newIntentsWaitForReadinessAndKeepTheirDeliveryOrder()
  {
    mSession.onNewIntent(intent("first"));
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mSession.onNewIntent(intent("second"));
    assertEquals(List.of(), mDelivered);
    mReadiness.complete();
    assertEquals(List.of("geo:1,2?q=first", "geo:1,2?q=second"), mDelivered);
  }

  @Test
  public void stoppedSessionWaitsUntilRestartedBeforeDeliveringItsIntents()
  {
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mSession.onNewIntent(intent("first"));
    mLifecycle.moveToState(Lifecycle.State.CREATED);
    mSession.onNewIntent(intent("second"));
    mReadiness.complete();
    assertEquals(List.of(), mDelivered);
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    assertEquals(List.of("geo:1,2?q=first", "geo:1,2?q=second"), mDelivered);
  }

  @Test
  public void displayHandoffWhileMapsLoadStillDeliversQueuedIntents()
  {
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mSession.onNewIntent(intent("first"));
    // The phone takes the display while the car host keeps the Session started.
    when(mDisplay.isCarDisplayUsed()).thenReturn(false);
    mSession.onStop(mSession);
    mReadiness.complete();
    assertEquals(List.of("geo:1,2?q=first"), mDelivered);
  }

  @Test
  public void stoppedSessionRestoresTheRouteOnlyAfterRestart()
  {
    when(mRouting.hasSavedRoute()).thenReturn(true);
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mLifecycle.moveToState(Lifecycle.State.CREATED);
    // A display handoff can call onStart without starting the AndroidX Session.
    mSession.onStart(mSession);
    mReadiness.complete();
    verify(mManager, never()).push(any());

    mLifecycle.moveToState(Lifecycle.State.STARTED);
    verify(mManager).push(any(PlaceScreen.class));
  }

  @Test
  public void phoneTrackSessionDismissesOnlyRouteScreens()
  {
    when(mRouting.isFollowingTrack()).thenReturn(true);
    // Settings above the map screen have no road route to dismiss.
    final Screen map = mock(Screen.class);
    final Screen settings = mock(Screen.class);
    when(mManager.getScreenStack()).thenReturn(List.of(map, settings));
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mReadiness.complete();
    verify(map, never()).finish();
    verify(settings, never()).finish();
    verifyNoScreenChange();

    final Screen place = mock(PlaceScreen.class);
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), place));
    mLifecycle.moveToState(Lifecycle.State.CREATED);
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    verify(place).finish();
    verify(mManager, never()).popToRoot();
  }

  @Test
  public void phoneTrackNavigationIsShownOnTheCar()
  {
    when(mRouting.isFollowingTrack()).thenReturn(true);
    navigateByCar();
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class)));
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mReadiness.complete();
    verify(mManager).popTo(NavigationScreen.MARKER);
    verify(mManager).push(any(NavigationScreen.class));

    // A car navigation screen left below the phone's placeholder is reused.
    final Screen navigation = navigationScreen();
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), navigation));
    when(mManager.getTop()).thenReturn(navigation);
    mLifecycle.moveToState(Lifecycle.State.CREATED);
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    verify(mManager, times(2)).popTo(NavigationScreen.MARKER);
    verify(mManager).push(any());
    verify(mManager, never()).popToRoot();
  }

  @Test
  public void navigationWaitsForTheRequiredSetupScreen()
  {
    final RoutingController.NavigationStateListener listener = navigationStateListener();
    when(mRouting.isFollowingTrack()).thenReturn(true);
    when(mRouting.isPlanning()).thenReturn(true);
    final Screen permissions = mock(Screen.class, withSettings().extraInterfaces(UserActionRequired.class));
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), permissions));
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mReadiness.complete();
    // An Assistant command starts the track while the location permission request is shown.
    navigateByCar();
    listener.onNavigationStateChanged(true);
    verifyNoScreenChange();

    // The phone took the display before the permission was granted.
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class)));
    when(mDisplay.isCarDisplayUsed()).thenReturn(false);
    mSession.finishRequiredSetup();
    verifyNoScreenChange();

    // The display returns to the car.
    when(mDisplay.isCarDisplayUsed()).thenReturn(true);
    mSession.onStart(mSession);
    verify(mManager).push(any(NavigationScreen.class));
  }

  @Test
  public void navigationDoesNotWaitForADownloadError()
  {
    final RoutingController.NavigationStateListener listener = navigationStateListener();
    when(mRouting.isFollowingTrack()).thenReturn(true);
    when(mRouting.isPlanning()).thenReturn(true);
    // Nothing reports the error screen closing, so the route would never be shown.
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), mock(ErrorScreen.class)));
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mReadiness.complete();
    clearInvocations(mManager);

    navigateByCar();
    listener.onNavigationStateChanged(true);
    verify(mManager).push(any(NavigationScreen.class));
  }

  @Test
  public void requiredSetupFinishedBeforeMapsLoadWaitsForThem()
  {
    // Routing is initialized right before maps readiness, so only a saved route can be waiting.
    when(mRouting.hasSavedRoute()).thenReturn(true);
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mSession.finishRequiredSetup();
    verify(mRouting, never()).hasSavedRoute();
    verifyNoScreenChange();

    mReadiness.complete();
    verify(mManager).push(any(PlaceScreen.class));
  }

  @Test
  public void phoneTrackNavigationFollowsItsStartAndReturnToThePreview()
  {
    final RoutingController.NavigationStateListener listener = navigationStateListener();
    when(mRouting.isFollowingTrack()).thenReturn(true);
    when(mRouting.isPlanning()).thenReturn(true);
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class)));
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mReadiness.complete();
    verify(mManager, never()).push(any());

    // An Assistant command on the car, or the phone, starts the previewed track.
    navigateByCar();
    listener.onNavigationStateChanged(true);
    verify(mManager).push(any(NavigationScreen.class));

    // Route overview returns the track to its phone preview. Settings opened during navigation stay.
    final Screen navigation = navigationScreen();
    final Screen settings = mock(Screen.class);
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), navigation, settings));
    returnToPreview();
    listener.onNavigationStateChanged(false);
    verify(navigation).finish();
    verify(settings, never()).finish();
    verify(mManager, never()).popToRoot();

    mLifecycle.moveToState(Lifecycle.State.DESTROYED);
    mLifecycle = null;
    verify(mRouting).removeNavigationStateListener(listener);
  }

  @Test
  public void endedCarTrackNavigationIsClosedByItsScreen()
  {
    final RoutingController.NavigationStateListener listener = navigationStateListener();
    when(mRouting.isFollowingTrack()).thenReturn(true);
    navigateByCar();
    final Screen navigation = navigationScreen();
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), navigation));
    when(mManager.getTop()).thenReturn(navigation);
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mReadiness.complete();
    clearInvocations(mManager);

    // cancel() notifies while the core still follows the track. The screen shows its trip finished message.
    when(mRouting.isNavigating()).thenReturn(false);
    when(mRouting.isVehicleNavigation()).thenReturn(false);
    listener.onNavigationStateChanged(false);
    verifyNoScreenChange();
    verify(navigation, never()).finish();
  }

  @Test
  public void roadNavigationStartsAndReturnsToPlaceScreenWithoutAutoStart()
  {
    final RoutingController.NavigationStateListener listener = navigationStateListener();
    when(mRouting.isPlanning()).thenReturn(true);
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class)));
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mReadiness.complete();
    clearInvocations(mManager);

    // Starting road navigation opens NavigationScreen through the session listener.
    navigateByCar();
    listener.onNavigationStateChanged(true);
    verify(mManager).popTo(NavigationScreen.MARKER);
    verify(mManager).push(any(NavigationScreen.class));

    // route_overview / show_directions_list returns to planning: pop NavigationScreen and push PlaceScreen.
    final Screen navigation = navigationScreen();
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), navigation));
    when(mManager.getTop()).thenReturn(navigation);
    clearInvocations(mManager);
    returnToPreview();
    listener.onNavigationStateChanged(false);
    final ArgumentCaptor<Screen> pushed = ArgumentCaptor.forClass(Screen.class);
    verify(mManager).popToRoot();
    verify(mManager).push(pushed.capture());
    assertTrue(pushed.getValue() instanceof PlaceScreen);
    assertFalse(org.robolectric.util.ReflectionHelpers.getField(pushed.getValue(), "mAutoStart"));

    // Cancelling road navigation notifies with neither navigating nor planning set; the screen closes itself.
    clearInvocations(mManager);
    when(mRouting.isPlanning()).thenReturn(false);
    listener.onNavigationStateChanged(false);
    verifyNoScreenChange();
    verify(navigation, never()).finish();
  }

  @Test
  public void phoneOwnedNavigationKeepsThePlaceholderAndEndsTheHiddenCarGuidance()
  {
    final RoutingController.NavigationStateListener listener = navigationStateListener();
    when(mRouting.isFollowingTrack()).thenReturn(true);
    navigateByCar();
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class)));
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mReadiness.complete();
    verify(mManager).push(any(NavigationScreen.class));

    // Continue on phone covers the car guidance with a placeholder.
    final Screen navigation = navigationScreen();
    final Screen placeholder = mock(Screen.class);
    when(mDisplay.isCarDisplayUsed()).thenReturn(false);
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), navigation, placeholder));
    when(mManager.getTop()).thenReturn(placeholder);
    clearInvocations(mManager);

    // The phone returns the track to its preview: only the hidden car guidance is removed.
    returnToPreview();
    listener.onNavigationStateChanged(false);
    verify(navigation).finish();
    verifyNoScreenChange();

    // The phone starts the track again.
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), placeholder));
    navigateByCar();
    listener.onNavigationStateChanged(true);
    verifyNoScreenChange();
  }

  @Test
  public void hiddenCarGuidanceOfARoadRouteEndsWithThePhoneNavigation()
  {
    final RoutingController.NavigationStateListener listener = navigationStateListener();
    navigateByCar();
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mReadiness.complete();

    // Continue on phone covers the car guidance with a placeholder, and the phone ends the road trip.
    final Screen navigation = navigationScreen();
    final Screen placeholder = mock(Screen.class);
    when(mDisplay.isCarDisplayUsed()).thenReturn(false);
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), navigation, placeholder));
    when(mManager.getTop()).thenReturn(placeholder);
    clearInvocations(mManager);
    when(mRouting.isNavigating()).thenReturn(false);
    when(mRouting.isVehicleNavigation()).thenReturn(false);
    listener.onNavigationStateChanged(false);
    verify(navigation).finish();
    verifyNoScreenChange();
  }

  @Test
  public void nonCarNavigationStaysOnThePhone()
  {
    when(mRouting.isNavigating()).thenReturn(true);
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class)));
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mReadiness.complete();
    verify(mManager, never()).push(any());
    verify(mManager, never()).popToRoot();

    // A stale car navigation screen is dropped.
    final Screen navigation = navigationScreen();
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), navigation));
    mLifecycle.moveToState(Lifecycle.State.CREATED);
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    verify(navigation).finish();
    verify(mManager, never()).push(any());
  }

  @Test
  public void placeScreenWithoutARoutePlanIsDropped()
  {
    // The phone cancelled the car's route plan after Continue on phone.
    final Screen place = mock(PlaceScreen.class);
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class), place));
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mReadiness.complete();
    verify(place).finish();
    verify(mManager, never()).push(any());
  }

  @Test
  public void placeScreenIsNotPushedUntilRoutingIsReady()
  {
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mSession.onPlacePageActivated(MapObject.createMapObject(MapObject.POI, "Place", "", 1, 2));
    verify(mManager, never()).push(any());
    mReadiness.complete();
    verify(mManager).push(any(PlaceScreen.class));
  }

  @Test
  public void stoppedSessionDiscardsItsPendingPlacePage()
  {
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mSession.onPlacePageActivated(MapObject.createMapObject(MapObject.POI, "Place", "", 1, 2));
    mLifecycle.moveToState(Lifecycle.State.CREATED);
    mReadiness.complete();
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    verify(mManager, never()).push(any());
  }

  @Test
  public void placeDuringAPhoneTrackSessionIsOnlyDeselected()
  {
    when(mRouting.isFollowingTrack()).thenReturn(true);
    when(mManager.getScreenStack()).thenReturn(List.of(mock(Screen.class)));
    NativeFramework.sDeactivatedPopups = 0;
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mSession.onPlacePageActivated(MapObject.createMapObject(MapObject.POI, "Place", "", 1, 2));
    mReadiness.complete();
    verify(mManager, never()).push(any());
    assertEquals(1, NativeFramework.sDeactivatedPopups);
  }

  @Test
  public void missingRegionPromptsOnlyInAStartedSessionWithLoadedMaps()
  {
    final ScreenManager screens = mSession.getCarContext().getCarService(ScreenManager.class);
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    MapStorage.reportCountry("Region");
    assertFalse(screens.getTop() instanceof DownloadMapsScreen);

    mLifecycle.moveToState(Lifecycle.State.CREATED);
    mReadiness.complete();
    MapStorage.reportCountry("Region");
    assertFalse(screens.getTop() instanceof DownloadMapsScreen);

    mLifecycle.moveToState(Lifecycle.State.STARTED);
    MapStorage.reportCountry("Region");
    assertTrue(screens.getTop() instanceof DownloadMapsScreen);
  }

  @Test
  public void routeIsNotRestoredAfterThePhoneTookTheDisplay()
  {
    when(mRouting.hasSavedRoute()).thenReturn(true);
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    // The phone owns the display, but its posted handoff callback has not stopped the session yet.
    when(mDisplay.isCarDisplayUsed()).thenReturn(false);
    mReadiness.complete();
    verify(mManager, never()).push(any());
  }

  @Test
  public void pendingPlaceIsNotShownAfterThePhoneTookTheDisplay()
  {
    mLifecycle.moveToState(Lifecycle.State.STARTED);
    mSession.onPlacePageActivated(MapObject.createMapObject(MapObject.POI, "Place", "", 1, 2));
    // The phone owns the display, but its posted handoff callback has not stopped the session yet.
    when(mDisplay.isCarDisplayUsed()).thenReturn(false);
    mReadiness.complete();
    verify(mManager, never()).push(any());
  }

  private RoutingController.NavigationStateListener navigationStateListener()
  {
    final ArgumentCaptor<RoutingController.NavigationStateListener> listener =
        ArgumentCaptor.forClass(RoutingController.NavigationStateListener.class);
    verify(mRouting).addNavigationStateListener(listener.capture());
    return listener.getValue();
  }

  private void navigateByCar()
  {
    when(mRouting.isPlanning()).thenReturn(false);
    when(mRouting.isNavigating()).thenReturn(true);
    when(mRouting.isVehicleNavigation()).thenReturn(true);
  }

  private void returnToPreview()
  {
    when(mRouting.isNavigating()).thenReturn(false);
    when(mRouting.isVehicleNavigation()).thenReturn(false);
    when(mRouting.isPlanning()).thenReturn(true);
  }

  private void verifyNoScreenChange()
  {
    verify(mManager, never()).push(any());
    verify(mManager, never()).pop();
    verify(mManager, never()).popTo(any());
    verify(mManager, never()).popToRoot();
  }

  private static Screen navigationScreen()
  {
    final Screen screen = mock(NavigationScreen.class);
    when(screen.getMarker()).thenReturn(NavigationScreen.MARKER);
    return screen;
  }

  private static Intent intent(String name)
  {
    return new Intent(CarContext.ACTION_NAVIGATE, Uri.parse("geo:1,2?q=" + name));
  }

  private static final class Session extends CarAppSessionBase
  {
    Session(OrganicMaps sdk, DisplayManager display)
    {
      super(sdk, display, mock(SessionInfo.class), true);
    }

    void finishRequiredSetup()
    {
      onRequiredSetupFinished();
    }

    @Override
    protected Screen prepareScreens()
    {
      return new Screen(getCarContext()) {
        @Override
        public Template onGetTemplate()
        {
          return new MessageTemplate.Builder("Root").build();
        }
      };
    }
  }

  @Implements(OrganicMaps.class)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }

  @Implements(StringUtils.class)
  public static class Formatting
  {
    @Implementation
    protected static int nativeFormatSpeed(double speed)
    {
      return 0;
    }
    @Implementation
    protected static String nativeGetLocalizedSpeedUnits()
    {
      return "km/h";
    }
  }

  @Implements(LocationState.class)
  public static class Position
  {
    @Implementation
    protected static void nativeSetListener(LocationState.ModeChangeListener listener)
    {}
    @Implementation
    protected static void nativeRemoveListener()
    {}
  }

  @Implements(Framework.class)
  public static class NativeFramework
  {
    static int sDeactivatedPopups;

    @Implementation
    protected static boolean nativeDeactivatePopup()
    {
      ++sDeactivatedPopups;
      return true;
    }
    @Implementation
    protected static void nativePlacePageActivationListener(PlacePageActivationListener listener)
    {}
    @Implementation
    protected static void nativeRemovePlacePageActivationListener(PlacePageActivationListener listener)
    {}
  }

  @Implements(MapManager.class)
  public static class MapStorage
  {
    private static MapManager.CurrentCountryChangedListener sListener;

    static void reportCountry(String countryId)
    {
      if (sListener != null)
        sListener.onCurrentCountryChanged(countryId);
    }

    @Implementation
    protected static void nativeSubscribeOnCountryChanged(MapManager.CurrentCountryChangedListener listener)
    {
      sListener = listener;
    }

    @Implementation
    protected static void nativeUnsubscribeOnCountryChanged()
    {
      sListener = null;
    }

    @Implementation
    protected static void nativeGetAttributes(CountryItem country)
    {
      country.present = false;
    }

    @Implementation
    protected static String nativeGetRoot()
    {
      return "root";
    }
  }
}
