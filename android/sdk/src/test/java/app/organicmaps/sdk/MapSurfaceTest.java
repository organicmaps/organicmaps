package app.organicmaps.sdk;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.content.Context;
import android.graphics.Rect;
import android.os.Looper;
import android.view.Surface;
import app.organicmaps.sdk.display.DisplayType;
import app.organicmaps.sdk.location.LocationHelper;
import app.organicmaps.sdk.util.Utils;
import app.organicmaps.sdk.util.log.Logger;
import java.time.Duration;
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
import org.robolectric.annotation.LooperMode;

@RunWith(RobolectricTestRunner.class)
@Config(shadows = MapSurfaceTest.ShadowMap.class)
@LooperMode(LooperMode.Mode.PAUSED)
public class MapSurfaceTest
{
  @Implements(value = Map.class, isInAndroidSdk = false)
  public static class ShadowMap
  {
    static boolean engineCreated;
    static int attachAttempts;
    static int attachFailures;
    static int attempts;
    static int failures;
    static int lastWidth;

    @Implementation
    protected static boolean nativeIsEngineCreated()
    {
      return engineCreated;
    }

    @Implementation
    protected static boolean nativeCreateEngine(Surface surface, int dpi, boolean firstLaunch, boolean deepLink,
                                                int version, boolean customRom)
    {
      return false;
    }

    @Implementation
    protected static boolean nativeAttachSurface(Surface surface)
    {
      return ++attachAttempts > attachFailures;
    }

    @Implementation
    protected static boolean nativeSurfaceChanged(Surface surface, int width, int height)
    {
      lastWidth = width;
      return ++attempts > failures;
    }
  }

  private final Context mContext = RuntimeEnvironment.getApplication();
  private final Surface mSurface = mock(Surface.class);
  private final Map.CallbackUnsupported mUnsupported = mock(Map.CallbackUnsupported.class);
  private final MapRenderingListener mListener = mock(MapRenderingListener.class);
  private final Rect mFrame = new Rect(0, 0, 800, 600);
  private MockedStatic<Logger> mLogger;
  private MockedStatic<Utils> mUtils;

  @Before
  public void setUp()
  {
    mLogger = mockStatic(Logger.class);
    mUtils = mockStatic(Utils.class);
    when(mSurface.isValid()).thenReturn(true);
    ShadowMap.engineCreated = true;
    ShadowMap.attachAttempts = 0;
    ShadowMap.attachFailures = 0;
    ShadowMap.attempts = 0;
    ShadowMap.failures = 1;
  }

  @After
  public void tearDown()
  {
    mUtils.close();
    mLogger.close();
  }

  private Map attach(DisplayType display)
  {
    Map map = new Map(display);
    map.setLocationHelper(mock(LocationHelper.class));
    map.setMapRenderingListener(mListener);
    if (display == DisplayType.Device)
      map.setCallbackUnsupported(mUnsupported);
    map.onSurfaceCreated(mContext, mSurface, mFrame, 160);
    return map;
  }

  private static void drain()
  {
    shadowOf(Looper.getMainLooper()).idleFor(Duration.ofSeconds(1));
  }

  @Test
  public void initialEngineFailureStillReportsUnsupportedDevice()
  {
    ShadowMap.engineCreated = false;
    attach(DisplayType.Device);
    drain();
    verify(mUnsupported).report();
    assertEquals(0, ShadowMap.attachAttempts);
  }

  @Test
  public void carRetriesWithoutResumeAndUsesOriginalDimensions()
  {
    Map map = attach(DisplayType.Car);
    map.onSurfaceChanged(mContext, mSurface, mFrame, false);
    mFrame.right = 900;
    shadowOf(Looper.getMainLooper()).idle();
    assertEquals(1, ShadowMap.attempts);
    verify(mListener, never()).onRenderingRestored();
    drain();
    assertEquals(2, ShadowMap.attempts);
    assertEquals(800, ShadowMap.lastWidth);
    verify(mListener).onRenderingRestored();
  }

  @Test
  public void repeatedResizeFailureWaitsForANewEvent()
  {
    Map map = attach(DisplayType.Device);
    ShadowMap.failures = 2;
    map.onSurfaceChanged(mContext, mSurface, mFrame, false);
    drain();
    assertEquals(2, ShadowMap.attempts);
    verify(mUnsupported, never()).report();
    verify(mListener, never()).onRenderingRestored();
    map.onSurfaceChanged(mContext, mSurface, mFrame, false);
    verify(mListener).onRenderingRestored();
  }

  @Test
  public void reattachRetriesWithoutAResumeOrResize()
  {
    ShadowMap.attachFailures = 1;
    ShadowMap.failures = 0;
    attach(DisplayType.Device);
    drain();
    assertEquals(2, ShadowMap.attachAttempts);
    verify(mUnsupported, never()).report();
    verify(mListener).onRenderingRestored();
  }

  @Test
  public void failedReattachRecoversOnTheNextResize()
  {
    ShadowMap.attachFailures = 2;
    ShadowMap.failures = 0;
    Map map = attach(DisplayType.Device);
    drain();
    assertEquals(2, ShadowMap.attachAttempts);
    verify(mUnsupported, never()).report();
    map.onSurfaceChanged(mContext, mSurface, mFrame, true);
    verify(mListener).onRenderingRestored();
  }

  @Test
  public void detachCancelsFailedCarAttachment()
  {
    ShadowMap.attachFailures = 1;
    Map map = attach(DisplayType.Car);
    map.onSurfaceDestroyed(false);
    drain();
    assertEquals(1, ShadowMap.attachAttempts);
  }

  @Test
  public void pauseDefersRetryUntilResume()
  {
    Map map = attach(DisplayType.Device);
    map.onSurfaceChanged(mContext, mSurface, mFrame, false);
    map.onPause();
    drain();
    assertEquals(1, ShadowMap.attempts);
    map.onResume();
    drain();
    assertEquals(2, ShadowMap.attempts);
    verify(mListener).onRenderingRestored();
  }

  @Test
  public void detachCancelsPendingRetry()
  {
    Map map = attach(DisplayType.Device);
    map.onSurfaceChanged(mContext, mSurface, mFrame, false);
    map.onSurfaceDestroyed(false);
    drain();
    assertEquals(1, ShadowMap.attempts);
  }

  @Test
  public void nextResizeReplacesPendingRetry()
  {
    Map map = attach(DisplayType.Device);
    map.onSurfaceChanged(mContext, mSurface, mFrame, false);
    map.onSurfaceChanged(mContext, mSurface, new Rect(0, 0, 900, 600), false);
    drain();
    assertEquals(2, ShadowMap.attempts);
    assertEquals(900, ShadowMap.lastWidth);
    verify(mListener).onRenderingRestored();
  }
}
