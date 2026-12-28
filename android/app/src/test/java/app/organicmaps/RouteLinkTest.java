package app.organicmaps;

import static org.junit.Assert.assertArrayEquals;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.CALLS_REAL_METHODS;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.verifyNoInteractions;
import static org.mockito.Mockito.when;

import android.app.Activity;
import android.app.Application;
import android.net.Uri;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.MapsReadiness;
import app.organicmaps.sdk.OrganicMaps;
import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.routing.ResultCodes;
import app.organicmaps.sdk.routing.RouteMarkData;
import app.organicmaps.sdk.routing.RouteMarkType;
import app.organicmaps.sdk.routing.RoutePointCallbackListener;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.routing.RoutingListener;
import app.organicmaps.sdk.routing.RoutingOptions;
import app.organicmaps.sdk.util.log.Logger;
import app.organicmaps.util.Utils;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, shadows = {RouteLinkTest.Sdk.class, RouteLinkTest.Core.class})
public class RouteLinkTest
{
  @Implements(value = OrganicMaps.class, isInAndroidSdk = false)
  public static class Sdk
  {
    @Implementation
    protected static void __staticInitializer__()
    {}
  }

  @Implements(value = Framework.class, isInAndroidSdk = false)
  public static class Core
  {
    private static RoutingListener sResult;
    private static RoutePointCallbackListener sStop;
    private static String sOriginTitle;
    private static long sRevision;
    private static boolean sFinished;
    private static boolean sFollowing;
    private static boolean sFollowAccepted;

    @Implementation
    protected static void nativeFollowRoute()
    {
      sFollowing = sFollowAccepted;
    }

    @Implementation
    protected static boolean nativeIsRouteFinished()
    {
      return sFinished;
    }

    @Implementation
    protected static boolean nativeIsRoutingFollowing()
    {
      return sFollowing;
    }

    private static int[] sOrder;
    private static RouteMarkData[] sPoints = new RouteMarkData[0];

    @Implementation
    protected static RouteMarkData[] nativeGetRoutePoints()
    {
      return sPoints;
    }

    @Implementation
    protected static long nativeGetRouteRevision()
    {
      return sRevision;
    }

    @Implementation
    protected static void nativeBuildRoute()
    {
      ++sRevision;
    }

    @Implementation
    protected static boolean nativeReverseRoutePoints()
    {
      ++sRevision;
      return true;
    }

    @Implementation
    protected static boolean nativeReorderRoutePoints(long revision, int[] order)
    {
      sOrder = order;
      return revision == sRevision;
    }

    @Implementation
    protected static boolean nativeAddRoutePoint(String title, String subtitle, RouteMarkType type, boolean live,
                                                 double lat, double lon, boolean optimize)
    {
      if (type == RouteMarkType.Start)
        sOriginTitle = title;
      return true;
    }

    @Implementation
    protected static void nativeSetRoutingListener(RoutingListener listener)
    {
      sResult = listener;
    }

    @Implementation
    protected static void nativeSetRoutePointCallbackListener(RoutePointCallbackListener listener)
    {
      sStop = listener;
    }

    @Implementation
    protected static boolean nativeIsRouteStartMyPosition()
    {
      return true;
    }
  }

  private final RoutingController mRouting = new RoutingController();
  private final RoutingController.Container mHost = mock(RoutingController.Container.class);
  private MockedStatic<Logger> mLogger;
  private MockedStatic<Router> mRouter;

  @Before
  public void setUp()
  {
    Core.sPoints = new RouteMarkData[0];
    Core.sRevision = 0;
    Core.sFinished = false;
    Core.sFollowing = false;
    Core.sFollowAccepted = true;
    Core.sOrder = null;
    mLogger = mockStatic(Logger.class);
    mRouter = mockStatic(Router.class);
    mRouting.initialize(mock(LocationHelper.class));
    mRouting.attach(mHost);
  }

  @After
  public void tearDown()
  {
    mRouter.close();
    mLogger.close();
  }

  @Test
  public void roadStartRequiresAnUnfinishedPreviewAndNativeFollowing()
  {
    mRouting.prepareApiRoute(Router.Vehicle, false, false);
    Core.sResult.onRoutingEvent(ResultCodes.NO_ERROR, null);
    Core.sFinished = true;
    assertFalse(mRouting.canStartNavigation());
    mRouting.start();
    assertTrue(mRouting.isPlanning());

    Core.sFinished = false;
    Core.sFollowAccepted = false;
    mRouting.start();
    assertTrue(mRouting.isPlanning());
    verify(mHost, never()).onNavigationStarted();
  }

  @Test
  public void optionalMapsDoNotInterruptAutoStartedGuidance()
  {
    doAnswer(call -> {
      mRouting.start();
      return null;
    })
        .when(mHost)
        .onRouteReadyToAutoStart();
    mRouting.prepareApiRoute(Router.Vehicle, true, false);
    Core.sResult.onRoutingEvent(ResultCodes.NO_ERROR, null);
    assertTrue(mRouting.isNavigating());
    final String[] missing = {"Poland_Lodz Voivodeship"};
    Core.sResult.onRoutingEvent(ResultCodes.NEED_MORE_MAPS, missing);
    verify(mHost, never()).onCommonBuildError(ResultCodes.NEED_MORE_MAPS, missing);
  }

  @Test
  public void optionalMapsDoNotInterruptGuidanceStartedOnResume()
  {
    mRouting.prepareApiRoute(Router.Vehicle, true, false);
    mRouting.onSaveState(mHost);
    Core.sResult.onRoutingEvent(ResultCodes.NO_ERROR, null);
    final String[] missing = {"Poland_Lodz Voivodeship"};
    Core.sResult.onRoutingEvent(ResultCodes.NEED_MORE_MAPS, missing);
    mRouting.detach(mHost);
    final RoutingController.Container next = mock(RoutingController.Container.class);
    doAnswer(call -> {
      mRouting.start();
      return null;
    })
        .when(next)
        .onRouteReadyToAutoStart();
    mRouting.attach(next);
    mRouting.restore();
    assertTrue(mRouting.isNavigating());
    verify(next, never()).onCommonBuildError(ResultCodes.NEED_MORE_MAPS, missing);
  }

  @Test
  public void reversalMakesTheNewRevisionAvailableForTheNextDrag()
  {
    mRouting.prepareApiRoute(Router.Vehicle, false, false);
    final long[] displayedRevision = {-1};
    doAnswer(call -> {
      displayedRevision[0] = mRouting.getRouteRevision();
      return null;
    })
        .when(mHost)
        .updateMenu();
    mRouting.reverseRoute();
    assertTrue(mRouting.isBuilding());
    assertEquals(mRouting.getRouteRevision(), displayedRevision[0]);
    assertTrue(mRouting.reorderRoutePoints(displayedRevision[0], new int[] {1, 0}));
  }

  @Test
  public void endpointSwapKeepsIntermediateStopsInOrder()
  {
    mRouting.prepareApiRoute(Router.Vehicle, false, false);
    for (int count : new int[] {2, 4})
    {
      Core.sPoints = new RouteMarkData[count];
      final int[] expected = new int[count];
      for (int index = 0; index < count; ++index)
      {
        RouteMarkType type = index == 0         ? RouteMarkType.Start
                           : index == count - 1 ? RouteMarkType.Finish
                                                : RouteMarkType.Intermediate;
        Core.sPoints[index] =
            new RouteMarkData(-1, "Point " + index, "", type, type == RouteMarkType.Intermediate ? index - 1 : 0, true,
                              false, false, index, index);
        expected[index] = index;
      }
      expected[0] = count - 1;
      expected[count - 1] = 0;
      Core.sOrder = null;
      mRouting.swapPoints();
      assertArrayEquals(expected, Core.sOrder);
    }
  }

  @Test
  public void mapsAdvisoryKeepsDeferredStartForTheResumedHost()
  {
    mRouting.prepareApiRoute(Router.Vehicle, true, false);
    mRouting.onSaveState(mHost);
    Core.sResult.onRoutingEvent(ResultCodes.NO_ERROR, null);
    final String[] missing = {"Poland_Lodz Voivodeship"};
    Core.sResult.onRoutingEvent(ResultCodes.NEED_MORE_MAPS, missing);
    verify(mHost, never()).onRouteReadyToAutoStart();

    mRouting.detach(mHost);
    final RoutingController.Container next = mock(RoutingController.Container.class);
    mRouting.attach(next);
    mRouting.restore();
    mRouting.restore();
    assertTrue(mRouting.canStartNavigation());
    verify(next).onRouteReadyToAutoStart();
    verify(next).onCommonBuildError(ResultCodes.NEED_MORE_MAPS, missing);
  }

  @Test
  public void cancelledPreviewCannotAutoStartWhenTheHostResumes()
  {
    mRouting.prepareApiRoute(Router.Vehicle, true, false);
    mRouting.onSaveState(mHost);
    Core.sResult.onRoutingEvent(ResultCodes.NO_ERROR, null);
    assertTrue(mRouting.canStartNavigation());
    Core.sResult.onRoutingEvent(ResultCodes.CANCELLED, null);
    assertFalse(mRouting.canStartNavigation());
    mRouting.restore();
    verify(mHost, never()).onRouteReadyToAutoStart();
  }

  @Test
  public void replacementPreviewCancelsADeferredStart()
  {
    mRouting.prepareApiRoute(Router.Vehicle, true, false);
    mRouting.onSaveState(mHost);
    Core.sResult.onRoutingEvent(ResultCodes.NO_ERROR, null);
    mRouting.prepareApiRoute(Router.Transit, false, false);
    Core.sResult.onRoutingEvent(ResultCodes.NO_ERROR, null);
    mRouting.restore();
    assertFalse(mRouting.canStartNavigation());
    verify(mHost, never()).onRouteReadyToAutoStart();
  }

  @Test
  public void startDoesNotForwardWarningsToAReplacementHost()
  {
    final RoutingController.Container next = mock(RoutingController.Container.class);
    doAnswer(call -> {
      mRouting.attach(next);
      return null;
    })
        .when(mHost)
        .onRouteReadyToAutoStart();
    mRouting.prepareApiRoute(Router.Vehicle, true, false);
    Core.sResult.onRoutingEvent(ResultCodes.HAS_WARNINGS, null);
    verify(mHost).onRouteReadyToAutoStart();
    verifyNoInteractions(next);
  }

  @Test
  public void missingPositionTakesPrecedenceOverAvoidances()
  {
    try (MockedStatic<RoutingOptions> options = mockStatic(RoutingOptions.class))
    {
      options.when(() -> RoutingOptions.hasAnyOptions(Router.Vehicle)).thenReturn(true);
      mRouting.prepareApiRoute(Router.Vehicle, true, false);
      Core.sResult.onRoutingEvent(ResultCodes.NO_POSITION, new String[0]);
      verify(mHost).onCommonBuildError(ResultCodes.NO_POSITION, new String[0]);
      verify(mHost, never()).onDrivingOptionsBuildError();
      verify(mHost, never()).onRouteReadyToAutoStart();
    }
  }

  @Test
  public void unnamedLiveOriginKeepsTheLocalizedTitleFallback()
  {
    mRouting.prepare(MapObject.createMapObject(MapObject.MY_POSITION, "", "", 1, 2), null, Router.Vehicle);
    assertEquals("", Core.sOriginTitle);
  }

  @Test
  public void fileCallbacksNeverReachAndroid()
  {
    final Activity activity = mock(Activity.class);
    assertFalse(Utils.openUri(activity, Uri.parse("file:///local"), null));
    assertFalse(Utils.openUri(activity, Uri.parse("FiLe:///local"), null));
    verifyNoInteractions(activity);
  }

  @Test
  public void stopDeliveryWaitsForTheIncomingIntent()
  {
    final MwmApplication app = mock(MwmApplication.class, CALLS_REAL_METHODS);
    final MapsReadiness readiness = mock(MapsReadiness.class);
    when(readiness.isReady()).thenReturn(true);
    doReturn(readiness).when(app).getMapsReadiness();
    final MwmActivity map = mock(MwmActivity.class);
    when(map.hasPendingIntent()).thenReturn(true);
    for (Activity activity : new Activity[] {mock(SplashActivity.class), mock(MapPlaceholderActivity.class),
                                             mock(DownloadResourcesLegacyActivity.class), map})
    {
      doReturn(activity).when(app).getTopActivity();
      app.updateRoutePointCallbackListener();
      assertNull(Core.sStop);
    }
    when(map.hasPendingIntent()).thenReturn(false);
    app.updateRoutePointCallbackListener();
    assertNotNull(Core.sStop);
    doReturn(null).when(app).getTopActivity();
    app.updateRoutePointCallbackListener();
    assertNull(Core.sStop);
  }
}
