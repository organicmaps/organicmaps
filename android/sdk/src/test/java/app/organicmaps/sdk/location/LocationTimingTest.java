package app.organicmaps.sdk.location;

import static android.Manifest.permission.ACCESS_COARSE_LOCATION;
import static android.Manifest.permission.ACCESS_FINE_LOCATION;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.content.Context;
import android.location.Location;
import android.os.SystemClock;
import androidx.annotation.NonNull;
import androidx.core.location.LocationCompat;
import androidx.core.location.LocationManagerCompat;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.Map;
import app.organicmaps.sdk.routing.JunctionInfo;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.NetworkPolicy;
import app.organicmaps.sdk.util.log.Logger;
import java.time.Duration;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.atomic.AtomicBoolean;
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
import org.robolectric.shadows.ShadowSystemClock;

@RunWith(RobolectricTestRunner.class)
@Config(manifest = Config.NONE, sdk = 28,
        shadows = {LocationTimingTest.LocationStateShadow.class, LocationTimingTest.FrameworkShadow.class,
                   LocationHelperTest.TrackRecorderShadow.class})
public class LocationTimingTest
{
  private record Update(long utc, long elapsed, long liveUntil, boolean reset)
  {
  }

  @Implements(value = LocationState.class, isInAndroidSdk = false)
  public static class LocationStateShadow
  {
    static final List<Update> sUpdates = new ArrayList<>();
    static int sResets;
    static Runnable sOnUpdate;

    @Implementation
    protected static void nativeLocationUpdated(long utc, double latitude, double longitude, float accuracy,
                                                double altitude, float altitudeAccuracy, float speed, float bearing,
                                                long elapsed, long liveUntil, boolean reset)
    {
      sUpdates.add(new Update(utc, elapsed, liveUntil, reset));
      if (sOnUpdate != null)
        sOnUpdate.run();
    }

    @Implementation
    protected static void nativeResetLocationPrediction()
    {
      ++sResets;
    }
  }

  @Implements(value = Framework.class, isInAndroidSdk = false)
  public static class FrameworkShadow
  {
    @Implementation
    protected static void nativeRunFirstLaunchAnimation()
    {}
  }

  private static final class Provider extends BaseLocationProvider
  {
    Provider(@NonNull Listener listener)
    {
      super(listener);
    }
    @Override
    protected void start(long interval)
    {}
    @Override
    protected void stop()
    {}

    void emit(Location location, boolean sourceChanged)
    {
      mListener.onLocationChanged(location, sourceChanged);
    }
  }

  private final SensorHelper mSensors = mock(SensorHelper.class);
  private final RoutingController mRoutingController = mock(RoutingController.class);
  private LocationHelper mHelper;
  private Provider mProvider;
  private MockedStatic<Logger> mLogger;
  private MockedStatic<LocationManagerCompat> mGnss;
  private MockedStatic<RoutingController> mRouting;
  private MockedStatic<NetworkPolicy> mNetwork;
  private MockedStatic<Map> mMap;

  @Before
  public void setUp()
  {
    ShadowSystemClock.advanceBy(Duration.ofMinutes(1));
    LocationStateShadow.sUpdates.clear();
    LocationStateShadow.sResets = 0;
    LocationStateShadow.sOnUpdate = null;
    mLogger = mockStatic(Logger.class);
    mGnss = mockStatic(LocationManagerCompat.class);
    mRouting = mockStatic(RoutingController.class);
    mRouting.when(RoutingController::get).thenReturn(mRoutingController);
    when(mRoutingController.isNavigating()).thenReturn(true);
    mNetwork = mockStatic(NetworkPolicy.class);
    mMap = mockStatic(Map.class);
    final Context context = RuntimeEnvironment.getApplication();
    shadowOf(RuntimeEnvironment.getApplication()).grantPermissions(ACCESS_FINE_LOCATION, ACCESS_COARSE_LOCATION);
    final LocationProviderFactory factory = mock(LocationProviderFactory.class);
    when(factory.getProvider(any(Context.class), any(BaseLocationProvider.Listener.class))).thenAnswer(invocation -> {
      mProvider = new Provider(invocation.getArgument(1));
      return mProvider;
    });
    mHelper = new LocationHelper(context, mSensors, factory);
    mHelper.start();
  }

  @After
  public void tearDown()
  {
    mHelper.stop();
    mMap.close();
    mGnss.close();
    mNetwork.close();
    mRouting.close();
    mLogger.close();
  }

  private static Location fix(String provider, long utc, long ageMillis, float accuracy)
  {
    final Location location = new Location(provider);
    location.setLatitude(49);
    location.setLongitude(8);
    location.setAccuracy(accuracy);
    location.setTime(utc);
    location.setElapsedRealtimeNanos(SystemClock.elapsedRealtimeNanos() - ageMillis * 1_000_000);
    return location;
  }

  private static Update lastUpdate()
  {
    final List<Update> updates = LocationStateShadow.sUpdates;
    return updates.get(updates.size() - 1);
  }

  @Test
  public void forwardsUtcAndMonotonicTimeSeparately()
  {
    final Location first = fix("gps", 1000, 0, 5);
    mHelper.onLocationChanged(first);
    assertEquals(1000, lastUpdate().utc());
    assertEquals(first.getElapsedRealtimeNanos(), lastUpdate().elapsed());
    assertTrue(lastUpdate().reset());
    assertEquals(5_000_000_000L, lastUpdate().liveUntil() - lastUpdate().elapsed());

    ShadowSystemClock.advanceBy(Duration.ofSeconds(1));
    final Location rollback = fix("gps", -1000, 0, 5);
    mHelper.onLocationChanged(rollback);
    assertEquals(-1000, lastUpdate().utc());
    assertEquals(rollback.getElapsedRealtimeNanos(), lastUpdate().elapsed());
    assertFalse(lastUpdate().reset());
  }

  @Test
  public void authorizedHandoffDoesNotUsePreviousSourcesAccuracyBaseline()
  {
    mHelper.onLocationChanged(fix("gps", 1000, 0, 1));
    ShadowSystemClock.advanceBy(Duration.ofSeconds(1));
    final Location coarse = fix("fused", 2000, 0, 1000);
    mHelper.onLocationChanged(coarse);
    assertEquals(1000, mHelper.getSavedLocation().getTime());
    mProvider.emit(coarse, true);
    assertSame(coarse, mHelper.getSavedLocation());
    assertTrue(lastUpdate().reset());
    assertEquals(2000, lastUpdate().utc());
  }

  @Test
  public void samePayloadNameHandoffStillResetsPredictionAtomically()
  {
    mHelper.onLocationChanged(fix("gps", 1000, 0, 1));
    ShadowSystemClock.advanceBy(Duration.ofSeconds(1));
    final Location otherRegisteredSource = fix("gps", 2000, 0, 5);
    mProvider.emit(otherRegisteredSource, true);
    assertTrue(lastUpdate().reset());
    ShadowSystemClock.advanceBy(Duration.ofSeconds(1));
    mProvider.emit(fix("gps", 3000, 0, 5), false);
    assertFalse(lastUpdate().reset());
  }

  @Test
  public void staleCallbackCannotForwardAnAuthorizedHandoffAfterReplacement()
  {
    final Provider previous = mProvider;
    previous.emit(fix("gps", 1000, 0, 5), false);
    mHelper.reloadProvider();
    ShadowSystemClock.advanceBy(Duration.ofSeconds(1));
    previous.emit(fix("network", 2000, 0, 500), true);
    assertEquals(1, LocationStateShadow.sUpdates.size());
    assertEquals(1000, mHelper.getSavedLocation().getTime());

    final Location replacement = fix("fused", 2001, 0, 500);
    mProvider.emit(replacement, true);
    assertSame(replacement, mHelper.getSavedLocation());
    assertTrue(lastUpdate().reset());
  }

  @Test
  public void advancingElapsedTimeWithEqualUtcIsForwarded()
  {
    mHelper.onLocationChanged(fix("gps", 1000, 0, 5));
    final long first = lastUpdate().elapsed();
    ShadowSystemClock.advanceBy(Duration.ofSeconds(1));
    mHelper.onLocationChanged(fix("gps", 1000, 0, 5));
    assertEquals(2, LocationStateShadow.sUpdates.size());
    assertTrue(lastUpdate().elapsed() > first);
    assertEquals(1000, lastUpdate().utc());
  }

  @Test
  public void slowerAcquisitionKeepsAnIntervalAwareLiveBudget()
  {
    when(mRoutingController.isNavigating()).thenReturn(false);
    mHelper.restartWithNewMode();
    mHelper.onLocationChanged(fix("gps", 1000, 0, 5));
    assertEquals(9_000_000_000L, lastUpdate().liveUntil() - lastUpdate().elapsed());
    ShadowSystemClock.advanceBy(Duration.ofSeconds(3));
    mHelper.onLocationChanged(fix("gps", 1003, 0, 5));
    assertFalse(lastUpdate().reset());
    assertEquals(9_000_000_000L, lastUpdate().liveUntil() - lastUpdate().elapsed());
  }

  @Test
  public void sourceHandoffResetsButDoesNotAuthorizeWorseAccuracy()
  {
    mHelper.onLocationChanged(fix("fused", 1000, 10, 100));
    final Location precise = fix("gps", 1000, 20, 4);
    mHelper.onLocationChanged(precise);
    assertSame(precise, mHelper.getSavedLocation());
    assertTrue(lastUpdate().reset());
    final int count = LocationStateShadow.sUpdates.size();
    mHelper.onLocationChanged(fix("network", 1000, 0, 2000));
    assertEquals(count, LocationStateShadow.sUpdates.size());
    assertSame(precise, mHelper.getSavedLocation());

    // A provider name supplies its own measurement ordering even when another provider wins in between.
    final Location fused = fix("fused", 2000, 0, 2);
    mHelper.onLocationChanged(fused);
    assertSame(fused, mHelper.getSavedLocation());
    assertTrue(lastUpdate().reset());
    mHelper.onLocationChanged(fix("gps", 2001, 30, 1));
    assertEquals(count + 1, LocationStateShadow.sUpdates.size());
    assertSame(fused, mHelper.getSavedLocation());
  }

  @Test
  public void simulationTransitionsResetHistoryEvenWithTheSameSourceName()
  {
    mHelper.onLocationChanged(fix("fused", 1000, 10, 10));
    mHelper.startNavigationSimulation(new JunctionInfo[0]);
    final Location simulated = fix("fused", 1001, 20, 1000);
    mHelper.onLocationChanged(simulated);
    assertSame(simulated, mHelper.getSavedLocation());
    assertEquals(2, LocationStateShadow.sUpdates.size());
    assertTrue(lastUpdate().reset());
    assertEquals(1, LocationStateShadow.sResets);

    mHelper.stopNavigationSimulation();
    final Location resumed = fix("fused", 1002, 30, 2000);
    mHelper.onLocationChanged(resumed);
    assertSame(resumed, mHelper.getSavedLocation());
    assertEquals(3, LocationStateShadow.sUpdates.size());
    assertTrue(lastUpdate().reset());
    assertEquals(2, LocationStateShadow.sResets);

    mHelper.onLocationChanged(fix("fused", 1003, 40, 1));
    assertSame(resumed, mHelper.getSavedLocation());
    assertEquals(3, LocationStateShadow.sUpdates.size());
  }

  @Test
  public void mockStateIsPartOfTheOrderedSourceIdentity()
  {
    mHelper.onLocationChanged(fix("fused", 1000, 10, 10));
    final Location mockFix = fix("fused", 1001, 20, 5);
    LocationCompat.setMock(mockFix, true);
    mHelper.onLocationChanged(mockFix);
    assertSame(mockFix, mHelper.getSavedLocation());
    assertEquals(2, LocationStateShadow.sUpdates.size());
    assertTrue(lastUpdate().reset());

    mHelper.onLocationChanged(fix("fused", 1002, 0, 1000));
    assertEquals(2, LocationStateShadow.sUpdates.size());
  }

  @Test
  public void restartedAcquisitionIsANewOrderedSessionForTheSameBackend()
  {
    mHelper.onLocationChanged(fix("fused", 1000, 10, 10));
    mHelper.stop();
    mHelper.start();
    final Location better = fix("fused", 1001, 20, 5);
    mHelper.onLocationChanged(better);
    assertSame(better, mHelper.getSavedLocation());
    assertEquals(2, LocationStateShadow.sUpdates.size());
    assertTrue(lastUpdate().reset());

    mHelper.onLocationChanged(fix("fused", 1002, 30, 1));
    assertSame(better, mHelper.getSavedLocation());
    assertEquals(2, LocationStateShadow.sUpdates.size());
  }

  @Test
  public void futureMeasurementDoesNotConsumeTheSourceReset()
  {
    final Location oldSource = fix("fused", 1000, 0, 10);
    mHelper.onLocationChanged(oldSource);
    mHelper.onLocationChanged(fix("gps", 1001, -1000, 1));
    assertEquals(1, LocationStateShadow.sUpdates.size());
    assertSame(oldSource, mHelper.getSavedLocation());

    final Location current = fix("gps", 999, 0, 5);
    mHelper.onLocationChanged(current);
    assertEquals(2, LocationStateShadow.sUpdates.size());
    assertSame(current, mHelper.getSavedLocation());
    assertTrue(lastUpdate().reset());
  }

  @Test
  public void historicalCacheIsDisplayedWithoutLiveConsumerDelivery()
  {
    final LocationListener listener = mock(LocationListener.class);
    mHelper.addListener(listener);
    final Location historical = fix("gps", 1000, 40_000, 1);
    mHelper.onLocationChanged(historical);
    assertSame(historical, mHelper.getSavedLocation());
    assertEquals(1, LocationStateShadow.sUpdates.size());
    assertTrue(lastUpdate().liveUntil() < SystemClock.elapsedRealtimeNanos());
    verify(listener, never()).onLocationUpdated(historical);
    mHelper.addListener(listener);
    verify(listener, never()).onLocationUpdated(historical);

    final Location current = fix("gps", 1001, 0, 1000);
    mHelper.onLocationChanged(current);
    verify(listener).onLocationUpdated(current);
    assertSame(current, mHelper.getSavedLocation());
  }

  @Test
  public void betterHistoricalSourceRetainsItsOlderObservationDeadline()
  {
    mHelper.onLocationChanged(fix("gps", 1000, 6000, 10));
    final Location historical = fix("fused", 1001, 26_000, 5);
    mHelper.onLocationChanged(historical);
    assertSame(historical, mHelper.getSavedLocation());
    assertEquals(2, LocationStateShadow.sUpdates.size());
    assertEquals(historical.getElapsedRealtimeNanos(), lastUpdate().elapsed());
    assertEquals(historical.getElapsedRealtimeNanos() + 5_000_000_000L, lastUpdate().liveUntil());
    assertTrue(lastUpdate().reset());
  }

  @Test
  public void historicalAccuracyCannotReplaceAFreshPosition()
  {
    final Location current = fix("gps", 1000, 0, 10);
    mHelper.onLocationChanged(current);
    mHelper.onLocationChanged(fix("fused", 999, 40_000, 1));
    assertSame(current, mHelper.getSavedLocation());
    assertEquals(1, LocationStateShadow.sUpdates.size());
  }

  @Test
  public void firstRunDoesNotFeedTheCoreAndExitPreservesObservationAge()
  {
    final LocationListener listener = mock(LocationListener.class);
    mHelper.addListener(listener);
    mHelper.onEnteredIntoFirstRun();
    final Location current = fix("gps", 1000, 0, 5);
    mHelper.onLocationChanged(current);
    verify(listener).onLocationUpdated(current);
    assertTrue(LocationStateShadow.sUpdates.isEmpty());
    ShadowSystemClock.advanceBy(Duration.ofSeconds(40));
    mHelper.onExitFromFirstRun();
    assertEquals(current.getElapsedRealtimeNanos(), lastUpdate().elapsed());
    assertTrue(lastUpdate().liveUntil() < SystemClock.elapsedRealtimeNanos());
  }

  @Test
  public void stoppingInvalidatesPredictionBeforeAnotherAcquisition()
  {
    mHelper.onLocationChanged(fix("gps", 1000, 0, 5));
    mHelper.stop();
    assertEquals(1, LocationStateShadow.sResets);
    mHelper.start();
    ShadowSystemClock.advanceBy(Duration.ofSeconds(1));
    mHelper.onLocationChanged(fix("gps", 1001, 0, 5));
    assertTrue(lastUpdate().reset());
  }

  @Test
  public void reentrantNewerFixCannotBeFollowedByTheOlderNativeDelivery()
  {
    final LocationListener listener = mock(LocationListener.class);
    final AtomicBoolean first = new AtomicBoolean(true);
    doAnswer(invocation -> {
      if (first.getAndSet(false))
      {
        ShadowSystemClock.advanceBy(Duration.ofSeconds(1));
        mHelper.onLocationChanged(fix("gps", 2000, 0, 5));
      }
      return null;
    })
        .when(listener)
        .onLocationUpdated(any(Location.class));
    mHelper.addListener(listener);
    mHelper.onLocationChanged(fix("gps", 1000, 0, 5));

    assertEquals(1, LocationStateShadow.sUpdates.size());
    assertEquals(2000, lastUpdate().utc());
    assertEquals(2000, mHelper.getSavedLocation().getTime());
  }

  @Test
  public void stopDuringNativeDeliveryDoesNotRestoreTheStoppedSource()
  {
    LocationStateShadow.sOnUpdate = mHelper::stop;
    mHelper.onLocationChanged(fix("gps", 1000, 0, 5));
    assertFalse(mHelper.isActive());
    assertEquals(1, LocationStateShadow.sResets);
    LocationStateShadow.sOnUpdate = null;
    mHelper.start();
    ShadowSystemClock.advanceBy(Duration.ofSeconds(1));
    mHelper.onLocationChanged(fix("gps", 1001, 0, 5));
    assertTrue(lastUpdate().reset());
  }

  @Test
  public void reentrantStopAndRestartOfSameProviderCannotDeliverOldInput()
  {
    mHelper.onLocationChanged(fix("gps", 500, 0, 5));
    final LocationListener listener = mock(LocationListener.class);
    final AtomicBoolean restart = new AtomicBoolean(false);
    doAnswer(invocation -> {
      if (restart.getAndSet(false))
      {
        mHelper.stop();
        mHelper.start();
      }
      return null;
    })
        .when(listener)
        .onLocationUpdated(any(Location.class));
    mHelper.addListener(listener);
    restart.set(true);
    ShadowSystemClock.advanceBy(Duration.ofSeconds(1));
    mHelper.onLocationChanged(fix("gps", 1000, 0, 5));

    assertTrue(mHelper.isActive());
    assertEquals(1, LocationStateShadow.sResets);
    assertEquals(1, LocationStateShadow.sUpdates.size());
    assertEquals(500, lastUpdate().utc());

    ShadowSystemClock.advanceBy(Duration.ofSeconds(1));
    mHelper.onLocationChanged(fix("gps", 2000, 0, 5));
    assertEquals(2, LocationStateShadow.sUpdates.size());
    assertEquals(2000, lastUpdate().utc());
    assertTrue(lastUpdate().reset());
  }
}
