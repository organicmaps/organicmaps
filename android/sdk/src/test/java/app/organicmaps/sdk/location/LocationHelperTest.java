package app.organicmaps.sdk.location;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.CALLS_REAL_METHODS;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.inOrder;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.content.Context;
import android.location.Location;
import android.os.Looper;
import android.os.SystemClock;
import androidx.annotation.NonNull;
import androidx.core.location.LocationManagerCompat;
import app.organicmaps.sdk.Map;
import app.organicmaps.sdk.routing.JunctionInfo;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.util.NetworkPolicy;
import app.organicmaps.sdk.util.log.Logger;
import java.time.Duration;
import java.util.ArrayList;
import java.util.List;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.InOrder;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;
import org.robolectric.shadows.ShadowSystemClock;

@RunWith(RobolectricTestRunner.class)
@Config(manifest = Config.NONE, sdk = 28,
        shadows = {LocationHelperTest.LocationStateShadow.class, LocationHelperTest.TrackRecorderShadow.class})
public class LocationHelperTest
{
  @Implements(value = LocationState.class, isInAndroidSdk = false)
  public static class LocationStateShadow
  {
    static final List<Integer> sErrors = new ArrayList<>();
    static final List<Long> sUpdateTimes = new ArrayList<>();
    static int sUpdates;

    @Implementation
    protected static void nativeOnLocationError(int error)
    {
      sErrors.add(error);
    }

    @Implementation
    protected static void nativeLocationUpdated(long time, double latitude, double longitude, float accuracy,
                                                double altitude, float altitudeAccuracy, float speed, float bearing)
    {
      ++sUpdates;
      sUpdateTimes.add(time);
    }
  }

  @Implements(value = TrackRecorder.class, isInAndroidSdk = false)
  public static class TrackRecorderShadow
  {
    @Implementation
    protected static boolean nativeIsTrackRecordingEnabled()
    {
      return false;
    }
  }

  private static final class Provider extends BaseLocationProvider
  {
    private boolean mStarted;
    private long mInterval;

    Provider(@NonNull Listener listener)
    {
      super(listener);
    }

    @Override
    protected void start(long interval)
    {
      mStarted = true;
      mInterval = interval;
    }

    @Override
    protected void stop()
    {
      mStarted = false;
    }

    void emit(Location location)
    {
      mListener.onLocationChanged(location);
    }

    void progress(StartupPhase phase)
    {
      mListener.onFusedLocationProgress(phase);
    }
  }

  private final List<Provider> mProviders = new ArrayList<>();
  private final List<Provider> mNativeProviders = new ArrayList<>();
  private final SensorHelper mSensors = mock(SensorHelper.class);
  private final LocationProviderFactory mFactory = mock(LocationProviderFactory.class);
  private final RoutingController mRouting = mock(RoutingController.class);
  private Context mContext;
  private LocationHelper mHelper;
  private MockedStatic<Logger> mLogger;
  private MockedStatic<NetworkPolicy> mNetwork;
  private MockedStatic<RoutingController> mRoutingClass;
  private MockedStatic<Map> mMap;
  private MockedStatic<LocationUtils> mUtils;
  private MockedStatic<LocationManagerCompat> mGnss;

  @Before
  public void setUp()
  {
    LocationStateShadow.sErrors.clear();
    LocationStateShadow.sUpdateTimes.clear();
    LocationStateShadow.sUpdates = 0;
    mContext = RuntimeEnvironment.getApplication();
    mLogger = mockStatic(Logger.class);
    mNetwork = mockStatic(NetworkPolicy.class);
    mRoutingClass = mockStatic(RoutingController.class);
    mRoutingClass.when(RoutingController::get).thenReturn(mRouting);
    when(mRouting.isNavigating()).thenReturn(true);
    mMap = mockStatic(Map.class);
    mUtils = mockStatic(LocationUtils.class, CALLS_REAL_METHODS);
    mUtils.when(() -> LocationUtils.checkLocationPermission(mContext)).thenReturn(true);
    mUtils.when(() -> LocationUtils.checkFineLocationPermission(mContext)).thenReturn(true);
    mUtils.when(() -> LocationUtils.areLocationServicesTurnedOn(mContext)).thenReturn(true);
    mGnss = mockStatic(LocationManagerCompat.class);
    when(mFactory.getProvider(any(Context.class), any(BaseLocationProvider.Listener.class))).thenAnswer(invocation -> {
      final Provider provider = new Provider(invocation.getArgument(1));
      mProviders.add(provider);
      return provider;
    });
    when(mFactory.getNativeProvider(any(Context.class), any(BaseLocationProvider.Listener.class)))
        .thenAnswer(invocation -> {
          final Provider provider = new Provider(invocation.getArgument(1));
          mNativeProviders.add(provider);
          return provider;
        });
    mHelper = new LocationHelper(mContext, mSensors, mFactory);
  }

  @After
  public void tearDown()
  {
    mHelper.stop();
    mGnss.close();
    mUtils.close();
    mMap.close();
    mRoutingClass.close();
    mNetwork.close();
    mLogger.close();
  }

  private static Location location(long elapsedMillis, float accuracy)
  {
    final Location location = new Location(LocationUtils.FUSED_PROVIDER);
    location.setLatitude(49);
    location.setLongitude(8);
    location.setElapsedRealtimeNanos(elapsedMillis * 1_000_000);
    location.setTime(elapsedMillis);
    location.setAccuracy(accuracy);
    return location;
  }

  private static void advance(long milliseconds)
  {
    Shadows.shadowOf(Looper.getMainLooper()).idleFor(Duration.ofMillis(milliseconds));
  }

  private Provider startFused(BaseLocationProvider.StartupPhase phase)
  {
    mHelper.start();
    final Provider provider = mProviders.get(mProviders.size() - 1);
    provider.progress(phase);
    return provider;
  }

  private static Location freshLocation(float accuracy)
  {
    return location(SystemClock.elapsedRealtime(), accuracy);
  }

  @Test
  public void settingsSilenceFallsBackWithoutChangingPreference()
  {
    try (MockedStatic<app.organicmaps.sdk.util.Config> config = mockStatic(app.organicmaps.sdk.util.Config.class))
    {
      final Provider old = startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
      advance(LocationHelper.FUSED_TASK_TIMEOUT_MS + 1);
      assertFalse(old.mStarted);
      assertEquals(1, mNativeProviders.size());
      assertTrue(mNativeProviders.get(0).mStarted);
      assertTrue(mHelper.isActive());
      config.verifyNoInteractions();
    }
  }

  @Test
  public void registrationAndFirstFixHaveSeparateDeadlines()
  {
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    advance(4000);
    provider.progress(BaseLocationProvider.StartupPhase.REGISTERING_UPDATES);
    advance(4000);
    assertTrue(mNativeProviders.isEmpty());
    provider.progress(BaseLocationProvider.StartupPhase.REGISTERED);
    advance(LocationHelper.FUSED_FIRST_FIX_TIMEOUT_MS - 1);
    assertTrue(mNativeProviders.isEmpty());
    advance(2);
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void pendingRegistrationCannotWaitForever()
  {
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    advance(4000);
    provider.progress(BaseLocationProvider.StartupPhase.REGISTERING_UPDATES);
    advance(LocationHelper.FUSED_TASK_TIMEOUT_MS + 1);
    assertEquals(1, mNativeProviders.size());
    provider.progress(BaseLocationProvider.StartupPhase.REGISTERED);
    provider.emit(freshLocation(1));
    assertNull(mHelper.getSavedLocation());
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void freshFixBeforeRegistrationCompletionOverridesStartupDeadline()
  {
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.REGISTERING_UPDATES);
    advance(4000);
    provider.emit(freshLocation(10));
    advance(4000);
    assertTrue(mNativeProviders.isEmpty());
    provider.progress(BaseLocationProvider.StartupPhase.REGISTERED);
    advance(LocationHelper.LOCATION_UPDATE_TIMEOUT_MS - 4000 + 2);
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void worseFreshFixesKeepTheBackendHealthy()
  {
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.REGISTERED);
    final Location first = freshLocation(1000);
    provider.emit(first);
    final long cadenceMillis = 4000;
    for (long elapsed = 0; elapsed <= LocationHelper.LOCATION_UPDATE_TIMEOUT_MS; elapsed += cadenceMillis)
    {
      advance(cadenceMillis);
      provider.emit(freshLocation(2000));
    }
    assertTrue(mNativeProviders.isEmpty());
    assertTrue(provider.mStarted);
    assertSame(first, mHelper.getSavedLocation());
  }

  @Test
  public void coarseTenSecondCadenceKeepsGoogle()
  {
    mUtils.when(() -> LocationUtils.checkFineLocationPermission(mContext)).thenReturn(false);
    final LocationListener listener = mock(LocationListener.class);
    mHelper.addListener(listener);
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.REGISTERED);
    provider.emit(freshLocation(1000));
    for (int i = 0; i < 3; ++i)
    {
      advance(10_000);
      final Location next = freshLocation(1000);
      provider.emit(next);
      assertTrue(mHelper.isActive());
      assertSame(next, mHelper.getSavedLocation());
    }
    verify(mFactory, never()).getNativeProvider(any(Context.class), any(BaseLocationProvider.Listener.class));
    assertTrue(provider.mStarted);
    assertTrue(LocationStateShadow.sErrors.isEmpty());
    advance(LocationHelper.LOCATION_UPDATE_TIMEOUT_MS + 1);
    verify(listener).onLocationUpdateTimeout();
    assertTrue(mHelper.isActive());
    assertTrue(LocationStateShadow.sErrors.isEmpty());
  }

  @Test
  public void coarseInitialAcquisitionStillHasBoundedWaits()
  {
    mUtils.when(() -> LocationUtils.checkFineLocationPermission(mContext)).thenReturn(false);
    for (BaseLocationProvider.StartupPhase phase : BaseLocationProvider.StartupPhase.values())
    {
      final int nativeCount = mNativeProviders.size();
      final Provider provider = startFused(phase);
      final long timeout = phase == BaseLocationProvider.StartupPhase.REGISTERED
                             ? LocationHelper.FUSED_FIRST_FIX_TIMEOUT_MS
                             : LocationHelper.FUSED_TASK_TIMEOUT_MS;
      advance(timeout + 1);
      assertEquals(nativeCount + 1, mNativeProviders.size());
      assertFalse(provider.mStarted);
      assertNull(mHelper.getSavedLocation());
      mHelper.stop();
    }
  }

  @Test
  public void cachedCoarseFixKeepsTheBackendDuringThrottling()
  {
    final long ageMillis = Duration.ofMinutes(3).toMillis();
    advance(ageMillis);
    mUtils.when(() -> LocationUtils.checkFineLocationPermission(mContext)).thenReturn(false);
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    provider.progress(BaseLocationProvider.StartupPhase.REGISTERING_UPDATES);
    provider.progress(BaseLocationProvider.StartupPhase.REGISTERED);
    final Location cached = location(SystemClock.elapsedRealtime() - ageMillis, 1000);
    provider.emit(cached);

    advance(LocationHelper.LOCATION_UPDATE_TIMEOUT_MS + 1);
    assertTrue(mNativeProviders.isEmpty());
    assertTrue(provider.mStarted);
    assertSame(cached, mHelper.getSavedLocation());
  }

  @Test
  public void restartedPreciseRequestGetsAFullTrackingGracePeriod()
  {
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    provider.progress(BaseLocationProvider.StartupPhase.REGISTERING_UPDATES);
    provider.progress(BaseLocationProvider.StartupPhase.REGISTERED);
    provider.emit(freshLocation(10));
    advance(LocationHelper.LOCATION_UPDATE_TIMEOUT_MS - 1000);

    when(mRouting.isNavigating()).thenReturn(false);
    mHelper.restartWithNewMode();
    provider.progress(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    provider.progress(BaseLocationProvider.StartupPhase.REGISTERING_UPDATES);
    provider.progress(BaseLocationProvider.StartupPhase.REGISTERED);

    advance(LocationHelper.LOCATION_UPDATE_TIMEOUT_MS - 1);
    assertTrue(mNativeProviders.isEmpty());
    advance(2);
    assertEquals(1, mNativeProviders.size());
    assertFalse(provider.mStarted);
    assertTrue(mNativeProviders.get(0).mStarted);
  }

  @Test
  public void preciseTrackingLossStillStartsNative()
  {
    startFused(BaseLocationProvider.StartupPhase.REGISTERED).emit(freshLocation(10));
    advance(LocationHelper.LOCATION_UPDATE_TIMEOUT_MS - 1);
    assertTrue(mNativeProviders.isEmpty());
    advance(2);
    assertEquals(1, mNativeProviders.size());
    assertTrue(mNativeProviders.get(0).mStarted);
  }

  @Test
  public void coarseToFineUpgradeChecksTheLatestFixDeadline()
  {
    mUtils.when(() -> LocationUtils.checkFineLocationPermission(mContext)).thenReturn(false);
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.REGISTERED);
    provider.emit(freshLocation(1000));
    advance(10_000);
    provider.emit(freshLocation(1000));
    advance(1000);
    mUtils.when(() -> LocationUtils.checkFineLocationPermission(mContext)).thenReturn(true);
    advance(LocationHelper.LOCATION_UPDATE_TIMEOUT_MS - 1001);
    assertTrue(mNativeProviders.isEmpty());
    advance(2);
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void preciseUpgradeAfterCoarseDeadlineCancellationRestoresRecovery()
  {
    mUtils.when(() -> LocationUtils.checkFineLocationPermission(mContext)).thenReturn(false);
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.REGISTERED);
    provider.emit(freshLocation(1000));
    advance(LocationHelper.LOCATION_UPDATE_TIMEOUT_MS + 1);
    assertTrue(mNativeProviders.isEmpty());
    assertTrue(provider.mStarted);

    mUtils.when(() -> LocationUtils.checkFineLocationPermission(mContext)).thenReturn(true);
    mHelper.resumeLocationInForeground();

    assertFalse(provider.mStarted);
    assertEquals(1, mNativeProviders.size());
    assertTrue(mNativeProviders.get(0).mStarted);
    advance(LocationHelper.LOCATION_UPDATE_TIMEOUT_MS + 1);
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void oldHistoricalAndRepeatedFixesDoNotRefreshHealth()
  {
    advance(3_600_000);
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.REGISTERED);
    provider.emit(location(1000, 1));
    advance(14_000);
    provider.emit(location(1000, 1));
    advance(1002);
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void replayingAnInitiallyFreshFixCannotExtendTracking()
  {
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.REGISTERED);
    final Location fix = freshLocation(10);
    provider.emit(fix);
    advance(4000);
    provider.emit(fix);
    advance(LocationHelper.LOCATION_UPDATE_TIMEOUT_MS - 4000 + 2);
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void futureFixesDoNotEstablishHealth()
  {
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.REGISTERED);
    provider.emit(location(SystemClock.elapsedRealtime() + 60_000, 1));
    advance(LocationHelper.FUSED_FIRST_FIX_TIMEOUT_MS + 1);
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void intervalChangesCannotExtendStartupIndefinitely()
  {
    final Provider provider = startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    for (int i = 0; i < 6; ++i)
    {
      advance(4000);
      when(mRouting.isNavigating()).thenReturn(i % 2 != 0);
      mHelper.restartWithNewMode();
      provider.progress(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    }
    assertTrue(mNativeProviders.isEmpty());
    advance(1002);
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void intervalChangesKeepRuntimeFallbackUntilANewAcquisition()
  {
    final Provider old = startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    advance(LocationHelper.FUSED_TASK_TIMEOUT_MS + 1);
    final Provider fallback = mNativeProviders.get(0);
    when(mRouting.isNavigating()).thenReturn(false);
    mHelper.restartWithNewMode();
    assertTrue(fallback.mStarted);
    assertEquals(3000, fallback.mInterval);
    old.progress(BaseLocationProvider.StartupPhase.REGISTERED);
    assertEquals(1, mProviders.size());
    assertEquals(1, mNativeProviders.size());
    mHelper.stop();
    mHelper.start();
    assertEquals(2, mProviders.size());
    assertTrue(mProviders.get(1).mStarted);
  }

  @Test
  public void resumeChecksExpiredElapsedDeadlineAfterSuspend()
  {
    startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    ShadowSystemClock.simulateDeepSleep(Duration.ofSeconds(6));
    assertTrue(mNativeProviders.isEmpty());
    mHelper.resumeLocationInForeground();
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void repeatedResumeBeforeDeadlineDoesNotExtendOrDuplicateIt()
  {
    startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    ShadowSystemClock.simulateDeepSleep(Duration.ofSeconds(2));
    mHelper.resumeLocationInForeground();
    mHelper.resumeLocationInForeground();
    advance(2999);
    assertTrue(mNativeProviders.isEmpty());
    advance(2);
    assertEquals(1, mNativeProviders.size());
    advance(6000);
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void stopReloadAndSimulationCancelOldDeadlines()
  {
    startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    advance(4000);
    mHelper.stop();
    advance(2000);
    assertTrue(mNativeProviders.isEmpty());
    mHelper.start();
    mProviders.get(0).progress(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    mHelper.reloadProvider();
    advance(6000);
    assertTrue(mNativeProviders.isEmpty());
    mProviders.get(1).progress(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    mHelper.startNavigationSimulation(new JunctionInfo[0]);
    advance(6000);
    assertTrue(mNativeProviders.isEmpty());
    mHelper.stopNavigationSimulation();
  }

  @Test
  public void permissionLossAtExpiryDoesNotStartNative()
  {
    startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    mUtils.when(() -> LocationUtils.checkLocationPermission(mContext)).thenReturn(false);
    advance(LocationHelper.FUSED_TASK_TIMEOUT_MS + 1);
    assertTrue(mNativeProviders.isEmpty());
    assertFalse(mHelper.isActive());
    assertEquals(List.of(LocationState.ERROR_DENIED), LocationStateShadow.sErrors);
  }

  @Test
  public void disabledSystemAtExpiryDoesNotStartNative()
  {
    startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    mUtils.when(() -> LocationUtils.areLocationServicesTurnedOn(mContext)).thenReturn(false);
    advance(LocationHelper.FUSED_TASK_TIMEOUT_MS + 1);
    assertTrue(mNativeProviders.isEmpty());
    assertFalse(mHelper.isActive());
    assertEquals(List.of(LocationState.ERROR_GPS_OFF), LocationStateShadow.sErrors);
  }

  @Test
  public void noNativeProviderWithLocationEnabledIsNotGpsOff()
  {
    final LocationListener listener = mock(LocationListener.class);
    mHelper.addListener(listener);
    startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    advance(LocationHelper.FUSED_TASK_TIMEOUT_MS + 1);
    mNativeProviders.get(0).mListener.onLocationDisabled();
    assertFalse(mHelper.isActive());
    assertEquals(List.of(LocationState.ERROR_NOT_SUPPORTED), LocationStateShadow.sErrors);
    verify(listener).onLocationUnavailable();
    verify(listener, never()).onLocationUpdateTimeout();
    verify(listener, never()).onLocationDisabled();
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void unavailableNotificationCanRestartAcquisition()
  {
    mHelper.addListener(new LocationListener() {
      @Override
      public void onLocationUpdated(@NonNull Location location)
      {}

      @Override
      public void onLocationUpdateTimeout()
      {
        mHelper.start();
      }
    });
    startFused(BaseLocationProvider.StartupPhase.CHECKING_SETTINGS);
    advance(LocationHelper.FUSED_TASK_TIMEOUT_MS + 1);
    mNativeProviders.get(0).mListener.onLocationDisabled();
    assertTrue(mHelper.isActive());
    assertEquals(2, mProviders.size());
    assertTrue(mProviders.get(1).mStarted);
  }

  @Test
  public void activeReloadReplacesTheBackendWithoutRestartingSensors()
  {
    mHelper.start();
    final Provider old = mProviders.get(0);
    mHelper.reloadProvider();
    assertFalse(old.mStarted);
    assertTrue(mProviders.get(1).mStarted);
    assertTrue(mHelper.isActive());
    mHelper.reloadProvider();
    assertFalse(mProviders.get(1).mStarted);
    assertTrue(mProviders.get(2).mStarted);
    verify(mSensors).start();
    verify(mSensors, never()).stop();
  }

  @Test
  public void inactiveReloadDoesNotRequirePermissionOrStartAcquisition()
  {
    mUtils.when(() -> LocationUtils.checkLocationPermission(mContext)).thenReturn(false);
    mHelper.reloadProvider();

    assertEquals(2, mProviders.size());
    assertFalse(mHelper.isActive());
    assertFalse(mProviders.get(1).mStarted);
    verify(mSensors, never()).start();
    assertTrue(LocationStateShadow.sErrors.isEmpty());
  }

  @Test
  public void replacementRetainsHistoryAndOnlyResetsTheAccuracyBaseline()
  {
    final long now = SystemClock.elapsedRealtime();
    mHelper.start();
    final Location old = location(now - 2, 1);
    mProviders.get(0).emit(old);
    mHelper.reloadProvider();
    assertSame(old, mHelper.getSavedLocation());

    final Location cached = location(now - 3, 0.5f);
    cached.setLatitude(48);
    mProviders.get(1).emit(cached);
    assertSame(old, mHelper.getSavedLocation());
    assertEquals(List.of(now - 2), LocationStateShadow.sUpdateTimes);

    final Location coarse = location(now - 1, 1000);
    mProviders.get(1).emit(coarse);
    assertSame(coarse, mHelper.getSavedLocation());
    final Location worse = location(now - 1, 2000);
    mProviders.get(1).emit(worse);
    assertSame(coarse, mHelper.getSavedLocation());
  }

  @Test
  public void replacementRecoversFromAFutureDatedOldBackend()
  {
    mHelper.start();
    mProviders.get(0).emit(location(SystemClock.elapsedRealtime() + 60_000, 1));
    mHelper.reloadProvider();

    final Location current = location(SystemClock.elapsedRealtime(), 1000);
    mProviders.get(1).emit(current);
    assertSame(current, mHelper.getSavedLocation());
  }

  @Test
  public void replacedBackendCannotDeliverFixesErrorsOrFallback()
  {
    mHelper.start();
    final Provider old = mProviders.get(0);
    mHelper.reloadProvider();
    final Location current = location(1000, 10);
    mProviders.get(1).emit(current);
    old.emit(location(2000, 1));
    old.mListener.onLocationDisabled();
    old.mListener.onFusedLocationFailure();

    assertSame(current, mHelper.getSavedLocation());
    assertTrue(mHelper.isActive());
    assertTrue(LocationStateShadow.sErrors.isEmpty());
    assertTrue(mNativeProviders.isEmpty());
  }

  @Test
  public void explicitFailureReplacesOnlyTheCurrentBackendWithNative()
  {
    mHelper.start();
    final Provider old = mProviders.get(0);
    final Location first = location(1000, 1);
    old.emit(first);
    old.mListener.onFusedLocationFailure();

    assertFalse(old.mStarted);
    assertEquals(1, mNativeProviders.size());
    assertTrue(mNativeProviders.get(0).mStarted);
    final Location coarse = location(1001, 1000);
    mNativeProviders.get(0).emit(coarse);
    assertSame(coarse, mHelper.getSavedLocation());
    old.mListener.onFusedLocationFailure();
    assertEquals(1, mNativeProviders.size());
  }

  @Test
  public void permissionLossStopsAcquisitionWithoutNativeFallback()
  {
    mHelper.start();
    mUtils.when(() -> LocationUtils.checkLocationPermission(mContext)).thenReturn(false);
    mProviders.get(0).mListener.onFusedLocationFailure();

    assertFalse(mHelper.isActive());
    assertFalse(mProviders.get(0).mStarted);
    assertEquals(List.of(LocationState.ERROR_DENIED), LocationStateShadow.sErrors);
    assertTrue(mNativeProviders.isEmpty());
  }

  @Test
  public void disabledSystemLocationStopsAcquisitionWithoutNativeFallback()
  {
    final LocationListener listener = mock(LocationListener.class);
    mHelper.addListener(listener);
    mHelper.start();
    mUtils.when(() -> LocationUtils.areLocationServicesTurnedOn(mContext)).thenReturn(false);
    mProviders.get(0).mListener.onFusedLocationFailure();

    assertFalse(mHelper.isActive());
    assertFalse(mProviders.get(0).mStarted);
    assertEquals(List.of(LocationState.ERROR_GPS_OFF), LocationStateShadow.sErrors);
    assertTrue(mNativeProviders.isEmpty());
    verify(listener).onLocationDisabled();
  }

  @Test
  public void simulationDefersReloadAndIgnoresTheLiveBackend()
  {
    mHelper.start();
    final Provider old = mProviders.get(0);
    mHelper.startNavigationSimulation(new JunctionInfo[0]);
    mHelper.reloadProvider();
    old.emit(location(1000, 1));
    assertEquals(1, mProviders.size());
    assertNull(mHelper.getSavedLocation());
    mHelper.stopNavigationSimulation();

    assertEquals(2, mProviders.size());
    assertTrue(mProviders.get(1).mStarted);
    assertTrue(mHelper.isActive());
  }

  @Test
  public void stoppedSimulationDoesNotRestartLiveAcquisition()
  {
    mHelper.start();
    mHelper.startNavigationSimulation(new JunctionInfo[0]);
    mHelper.stop();
    mHelper.reloadProvider();
    mHelper.stopNavigationSimulation();

    assertFalse(mHelper.isActive());
    assertFalse(mProviders.get(1).mStarted);
  }

  @Test
  public void intervalChangesReuseTheCurrentBackend()
  {
    mHelper.start();
    assertEquals(100, mProviders.get(0).mInterval);
    when(mRouting.isNavigating()).thenReturn(false);
    mHelper.restartWithNewMode();

    assertEquals(1, mProviders.size());
    assertEquals(3000, mProviders.get(0).mInterval);
    assertTrue(mProviders.get(0).mStarted);
  }

  @Test
  public void rejectedFixesDoNotUpdateTheCompass()
  {
    final Provider provider = mProviders.get(0);
    final long elapsedMillis = SystemClock.elapsedRealtime();
    final Location accepted = location(elapsedMillis, 10);
    provider.emit(accepted);
    verify(mSensors, never()).updateLocation(any());

    mHelper.start();
    final Location invalid = location(elapsedMillis, 0);
    final Location older = location(elapsedMillis - 1, 1);
    final Location worse = location(elapsedMillis + 1, 100);
    provider.emit(invalid);
    provider.emit(accepted);
    provider.emit(older);
    provider.emit(worse);

    assertSame(accepted, mHelper.getSavedLocation());
    verify(mSensors).updateLocation(accepted);
    verify(mSensors).updateLocation(any());
  }

  @Test
  public void acceptedFixUpdatesCompassBeforeNotifyingLocationObservers()
  {
    final LocationListener listener = mock(LocationListener.class);
    mHelper.addListener(listener);
    final Location accepted = freshLocation(10);
    doAnswer(call -> {
      assertSame(accepted, mHelper.getSavedLocation());
      return null;
    })
        .when(mSensors)
        .updateLocation(accepted);

    mHelper.start();
    mProviders.get(0).emit(accepted);

    final InOrder order = inOrder(mSensors, listener);
    order.verify(mSensors).updateLocation(accepted);
    order.verify(listener).onLocationUpdated(accepted);
  }

  @Test
  public void compassCallbackCanStopBeforeLocationDelivery()
  {
    final LocationListener listener = mock(LocationListener.class);
    mHelper.addListener(listener);
    final Location accepted = freshLocation(10);
    doAnswer(call -> {
      mHelper.stop();
      return null;
    })
        .when(mSensors)
        .updateLocation(accepted);

    mHelper.start();
    mProviders.get(0).emit(accepted);

    assertFalse(mHelper.isActive());
    verify(listener, never()).onLocationUpdated(any());
    assertTrue(LocationStateShadow.sUpdateTimes.isEmpty());
  }

  @Test
  public void listenerCanStopAcquisitionBeforeTheFixReachesTheCore()
  {
    mHelper.addListener(location -> mHelper.stop());
    mHelper.start();
    mProviders.get(0).emit(location(1000, 10));

    assertFalse(mHelper.isActive());
    assertTrue(LocationStateShadow.sUpdateTimes.isEmpty());
  }

  @Test
  public void listenerCanReplaceTheBackendBeforeTheFixReachesTheCore()
  {
    mHelper.addListener(location -> mHelper.reloadProvider());
    mHelper.start();
    mProviders.get(0).emit(location(1000, 10));

    assertTrue(mProviders.get(1).mStarted);
    assertTrue(LocationStateShadow.sUpdateTimes.isEmpty());
  }

  @Test
  public void nestedFixIsDeliveredOnceWithoutReplayingTheSupersededFix()
  {
    final Location first = location(1000, 10);
    final Location next = location(2000, 10);
    mHelper.addListener(location -> {
      if (location == first)
        mProviders.get(0).emit(next);
    });
    final List<Location> delivered = new ArrayList<>();
    mHelper.addListener(delivered::add);
    mHelper.start();
    mProviders.get(0).emit(first);

    assertEquals(List.of(next), delivered);
    assertEquals(List.of(2000L), LocationStateShadow.sUpdateTimes);
  }

  @Test
  public void listenerCanStopAndRestartBeforeTheFixReachesTheCore()
  {
    mHelper.addListener(location -> {
      mHelper.stop();
      mHelper.start();
    });
    mHelper.start();
    mProviders.get(0).emit(location(1000, 10));

    assertTrue(mHelper.isActive());
    assertTrue(LocationStateShadow.sUpdateTimes.isEmpty());
  }

  @Test
  public void firstRunStillDeliversToJavaWithoutFeedingTheCore()
  {
    final LocationListener listener = mock(LocationListener.class);
    mHelper.addListener(listener);
    mHelper.onEnteredIntoFirstRun();
    mHelper.start();
    final Location location = location(1000, 10);
    mProviders.get(0).emit(location);

    verify(listener).onLocationUpdated(location);
    assertEquals(0, LocationStateShadow.sUpdates);
    assertSame(location, mHelper.getSavedLocation());
  }
}
