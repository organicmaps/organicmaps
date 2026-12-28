package app.organicmaps.intent;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.CALLS_REAL_METHODS;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.content.Intent;
import android.net.Uri;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.api.ApiController;
import app.organicmaps.sdk.api.RequestType;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.routing.RoutingOptions;
import app.organicmaps.sdk.search.SearchEngine;
import app.organicmaps.sdk.settings.RoadType;
import app.organicmaps.sdk.util.log.Logger;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34,
        shadows = {GoogleAssistantIntentHandlerTest.Native.class, GoogleAssistantIntentHandlerTest.NativeApi.class,
                   GoogleAssistantIntentHandlerTest.Search.class})
public class GoogleAssistantIntentHandlerTest
{
  private final GoogleAssistantIntentHandler.Target mTarget =
      mock(GoogleAssistantIntentHandler.Target.class, CALLS_REAL_METHODS);

  @Test
  public void navigationAvoidancesFollowTheRequestedMode()
  {
    for (String mode : new String[] {"b", "w", null})
    {
      Router expected = mode == null ? Router.Vehicle : mode.equals("b") ? Router.Bicycle : Router.Pedestrian;
      final String optionsText = mode == null ? "" : "&mode=" + mode;
      final Intent intent = new Intent("android.intent.action.NAVIGATE",
                                       Uri.parse("geo.offline:1,2?intent=directions&avoid=f" + optionsText));
      RoutingController controller = mock(RoutingController.class);
      try (MockedStatic<Logger> ignored = mockStatic(Logger.class);
           MockedStatic<RoutingController> routing = mockStatic(RoutingController.class);
           MockedStatic<RoutingOptions> options = mockStatic(RoutingOptions.class))
      {
        routing.when(RoutingController::get).thenReturn(controller);
        assertTrue(GoogleAssistantIntentHandler.handleIntent(intent, mTarget));
        assertEquals("geo:1,2?intent=directions&avoid=f" + optionsText, NativeApi.last);
        verify(mTarget).handleDestination(any(), eq(expected), eq(true));
        options.verify(() -> RoutingOptions.addOption(expected, RoadType.Ferry));
        if (expected != Router.Vehicle)
          options.verify(() -> RoutingOptions.addOption(Router.Vehicle, RoadType.Ferry), never());
      }
    }
  }

  @Test
  public void searchingForADestinationKeepsTheTrackPreview()
  {
    final RoutingController controller = mockPlan(Router.Pedestrian);
    when(controller.isFollowingTrack()).thenReturn(true);
    final Intent intent = new Intent("android.intent.action.NAVIGATE", Uri.parse("geo:?q=A%26B+coffee&mode=b"));
    try (MockedStatic<Logger> ignored = mockStatic(Logger.class);
         MockedStatic<RoutingController> routing = mockStatic(RoutingController.class))
    {
      routing.when(RoutingController::get).thenReturn(controller);
      assertTrue(GoogleAssistantIntentHandler.handleIntent(intent, mTarget));
    }
    verify(mTarget).handleSearch("A&B coffee");
    verify(controller, never()).setRouterType(any());
  }

  @Test
  public void aStopOnATrackStartsASeparateRoadRoute()
  {
    final RoutingController controller = mockPlan(Router.Pedestrian);
    when(controller.isFollowingTrack()).thenReturn(true);
    final Intent intent = new Intent("android.intent.action.NAVIGATE", Uri.parse("geo:1,2?intent=add_a_stop"));
    try (MockedStatic<Logger> ignored = mockStatic(Logger.class);
         MockedStatic<RoutingController> routing = mockStatic(RoutingController.class))
    {
      routing.when(RoutingController::get).thenReturn(controller);
      assertTrue(GoogleAssistantIntentHandler.handleIntent(intent, mTarget));
    }
    verify(mTarget).handleDestination(any(), eq(Router.Vehicle), eq(true));
    verify(controller, never()).addStop(any());
  }

  @Test
  public void carActionsDoNotRebuildOtherProfiles()
  {
    for (Router router : new Router[] {Router.Bicycle, Router.Pedestrian, Router.Transit, Router.Ruler})
    {
      RoutingController controller = mockPlan(router);
      try (MockedStatic<Logger> ignored = mockStatic(Logger.class);
           MockedStatic<RoutingController> routing = mockStatic(RoutingController.class);
           MockedStatic<RoutingOptions> options = mockStatic(RoutingOptions.class))
      {
        routing.when(RoutingController::get).thenReturn(controller);
        assertTrue(GoogleAssistantIntentHandler.handleIntent(carAction("avoid_ferries"), mTarget));
        options.verify(() -> RoutingOptions.addOption(Router.Vehicle, RoadType.Ferry));
        options.verify(() -> RoutingOptions.addOption(router, RoadType.Ferry), never());
        verify(controller, never()).rebuildLastRoute();
        verify(controller, never()).onRoutingOptionsChanged();
      }
    }
  }

  @Test
  public void carActionsUseTheSharedOptionsChangeHandler()
  {
    for (String action : new String[] {"avoid_tolls", "avoid_ferries", "avoid_highways", "allow_tolls", "allow_ferries",
                                       "allow_highways"})
    {
      RoutingController controller = mockPlan(Router.Vehicle);
      try (MockedStatic<Logger> ignored = mockStatic(Logger.class);
           MockedStatic<RoutingController> routing = mockStatic(RoutingController.class);
           MockedStatic<RoutingOptions> options = mockStatic(RoutingOptions.class))
      {
        routing.when(RoutingController::get).thenReturn(controller);
        assertTrue(GoogleAssistantIntentHandler.handleIntent(carAction(action), mTarget));
        verify(controller).onRoutingOptionsChanged();
        verify(controller, never()).rebuildLastRoute();
      }
    }
  }

  @Test
  public void followModeStartsOnlyATrackPreviewThroughTheController()
  {
    for (boolean followingTrack : new boolean[] {true, false})
    {
      RoutingController controller = mockPlan(followingTrack ? Router.Pedestrian : Router.Ruler);
      when(controller.isFollowingTrack()).thenReturn(followingTrack);
      try (MockedStatic<Logger> ignored = mockStatic(Logger.class);
           MockedStatic<RoutingController> routing = mockStatic(RoutingController.class))
      {
        routing.when(RoutingController::get).thenReturn(controller);
        final Intent intent = carAction("follow_mode");
        Native.followCalls = 0;
        assertTrue(GoogleAssistantIntentHandler.handleIntent(intent, mTarget));
        verify(controller, followingTrack ? times(1) : never()).start();
        assertEquals(followingTrack ? 0 : 1, Native.followCalls);
      }
    }
  }

  private static RoutingController mockPlan(Router router)
  {
    RoutingController controller = mock(RoutingController.class);
    when(controller.getLastRouterType()).thenReturn(router);
    when(controller.isPlanning()).thenReturn(true);
    return controller;
  }

  private static Intent carAction(String action)
  {
    return new Intent(Intent.ACTION_VIEW, Uri.parse("geo.action:?act=" + action));
  }

  @Test
  public void invalidSearchCenterLeavesTheViewportAndStillSearches()
  {
    Native.movedViewport = false;
    final Intent intent = new Intent(Intent.ACTION_VIEW, Uri.parse("geo:91,0?entry=assistant&q=A%26B+coffee"));
    assertTrue(GoogleAssistantIntentHandler.handleIntent(intent, mTarget));
    verify(mTarget).handleSearch("A&B coffee");
    assertFalse(Native.movedViewport);
  }

  @Implements(value = Framework.class, isInAndroidSdk = false)
  public static class Native
  {
    static boolean movedViewport;
    static int followCalls;

    @Implementation
    protected static void nativeFollowRoute()
    {
      ++followCalls;
    }

    @Implementation
    protected static void nativeSetViewportCenter(double lat, double lon, int zoom)
    {
      movedViewport = true;
    }

    @Implementation
    protected static void nativeSetSearchViewport(double lat, double lon, int zoom)
    {
      movedViewport = true;
    }
  }

  @Implements(ApiController.class)
  public static class NativeApi
  {
    static String last;

    @Implementation
    protected static int nativeParseAndSetApiUrl(String uri)
    {
      last = uri;
      if (uri.startsWith("geo:1,2?"))
        return RequestType.MAP;
      return uri.startsWith("geo:?q=") ? RequestType.SEARCH : RequestType.INCORRECT;
    }

    @Implementation
    protected static double[] nativeGetParsedCenterLatLon()
    {
      return last.startsWith("geo:1,2?") ? new double[] {1, 2} : null;
    }
  }

  @Implements(value = SearchEngine.class, isInAndroidSdk = false)
  public static class Search
  {
    @Implementation
    protected static void nativeCancelInteractiveSearch()
    {}
  }
}
