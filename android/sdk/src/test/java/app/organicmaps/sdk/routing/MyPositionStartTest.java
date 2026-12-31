package app.organicmaps.sdk.routing;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.location.Location;
import android.os.Looper;
import app.organicmaps.sdk.Map;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.location.LocationListener;
import app.organicmaps.sdk.location.LocationState;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(manifest = Config.NONE, sdk = 28)
public class MyPositionStartTest
{
  private final LocationHelper mLocationHelper = mock(LocationHelper.class);
  private final RoutingController mRouting = mock(RoutingController.class);
  private final MapObject mMyPosition = MapObject.createMapObject(MapObject.MY_POSITION, "", "", 1, 2);
  private MockedStatic<RoutingController> mControllers;
  private MockedStatic<Map> mMap;
  private MockedStatic<LocationState> mLocationState;
  private int mMode = LocationState.PENDING_POSITION;

  @Before
  public void setUp()
  {
    mControllers = mockStatic(RoutingController.class);
    mControllers.when(RoutingController::get).thenReturn(mRouting);
    mMap = mockStatic(Map.class);
    mMap.when(Map::isEngineCreated).thenReturn(true);
    mLocationState = mockStatic(LocationState.class);
    mLocationState.when(LocationState::getMode).thenAnswer(invocation -> mMode);
    when(mRouting.isPlanning()).thenReturn(true);
    when(mLocationHelper.getMyPosition()).thenReturn(mMyPosition);
  }

  @After
  public void tearDown()
  {
    mLocationState.close();
    mMap.close();
    mControllers.close();
  }

  @Test
  public void routeWithoutAStartStartsAtThePositionOnceTheCoreKnowsIt()
  {
    new MyPositionStart(mLocationHelper).waitForStart();
    final LocationListener listener = registeredListener();

    // The core gets the position after the location listeners.
    updateLocation(listener);
    verify(mRouting, never()).setStartPoint(any());

    mMode = LocationState.FOLLOW;
    updateLocation(listener);
    verify(mRouting).setStartPoint(mMyPosition);
    verify(mLocationHelper).removeListener(listener);
  }

  @Test
  public void waitGoesOnWhileLocationIsStopped()
  {
    new MyPositionStart(mLocationHelper).waitForStart();
    final LocationListener listener = registeredListener();
    mMode = LocationState.FOLLOW;
    when(mLocationHelper.getMyPosition()).thenReturn(null);

    updateLocation(listener);
    verify(mLocationHelper, never()).removeListener(any());

    when(mLocationHelper.getMyPosition()).thenReturn(mMyPosition);
    updateLocation(listener);
    verify(mRouting).setStartPoint(mMyPosition);
  }

  @Test
  public void trackPreviewOpenedMeanwhileKeepsItsRoute()
  {
    new MyPositionStart(mLocationHelper).waitForStart();
    final LocationListener listener = registeredListener();
    when(mRouting.isFollowingTrack()).thenReturn(true);
    mMode = LocationState.FOLLOW;

    updateLocation(listener);

    verify(mRouting, never()).setStartPoint(any());
    verify(mLocationHelper).removeListener(listener);
  }

  @Test
  public void startChosenMeanwhileIsKept()
  {
    new MyPositionStart(mLocationHelper).waitForStart();
    final LocationListener listener = registeredListener();
    when(mRouting.getStartPoint()).thenReturn(MapObject.createMapObject(MapObject.API_POINT, "", "", 3, 4));
    when(mRouting.isErrorEncountered()).thenReturn(true);
    mMode = LocationState.FOLLOW;

    updateLocation(listener);

    verify(mRouting, never()).setStartPoint(any());
    verify(mRouting, never()).checkAndBuildRoute();
    verify(mLocationHelper).removeListener(listener);
  }

  @Test
  public void routeFromAPositionTheCoreDidNotKnowIsBuiltAgain()
  {
    when(mRouting.getStartPoint()).thenReturn(mMyPosition);
    assertTrue(new MyPositionStart(mLocationHelper).waitAfterBuildError());
    final LocationListener listener = registeredListener();
    when(mRouting.isErrorEncountered()).thenReturn(true);
    mMode = LocationState.FOLLOW;

    updateLocation(listener);

    verify(mRouting).checkAndBuildRoute();
    verify(mRouting, never()).setStartPoint(any());
  }

  @Test
  public void buildErrorWithAKnownPositionIsFinal()
  {
    when(mRouting.getStartPoint()).thenReturn(mMyPosition);
    mMode = LocationState.FOLLOW;

    assertFalse(new MyPositionStart(mLocationHelper).waitAfterBuildError());

    verify(mLocationHelper, never()).addListener(any());
  }

  @Test
  public void stopEndsTheWait()
  {
    final MyPositionStart start = new MyPositionStart(mLocationHelper);
    start.waitForStart();
    final LocationListener listener = registeredListener();
    mMode = LocationState.FOLLOW;
    listener.onLocationUpdated(new Location("gps"));

    start.stop();
    shadowOf(Looper.getMainLooper()).idle();

    verify(mLocationHelper).removeListener(listener);
    verify(mRouting, never()).setStartPoint(any());
  }

  private LocationListener registeredListener()
  {
    final ArgumentCaptor<LocationListener> listener = ArgumentCaptor.forClass(LocationListener.class);
    verify(mLocationHelper).addListener(listener.capture());
    return listener.getValue();
  }

  private static void updateLocation(LocationListener listener)
  {
    listener.onLocationUpdated(new Location("gps"));
    shadowOf(Looper.getMainLooper()).idle();
  }
}
