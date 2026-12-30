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
    static int attempts;
    static int failures;
    static int lastWidth;

    @Implementation
    protected static boolean nativeIsEngineCreated()
    {
      return true;
    }

    @Implementation
    protected static boolean nativeAttachSurface(Surface surface)
    {
      return true;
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
    map.onSurfaceCreated(mContext, mSurface, mFrame, 160);
    return map;
  }

  private static void drain()
  {
    shadowOf(Looper.getMainLooper()).idle();
  }

  @Test
  public void carRetriesWithoutResumeAndUsesOriginalDimensions()
  {
    Map map = attach(DisplayType.Car);
    map.onSurfaceChanged(mContext, mSurface, mFrame, false);
    mFrame.right = 900;
    verify(mListener, never()).onRenderingRestored();
    drain();
    assertEquals(2, ShadowMap.attempts);
    assertEquals(800, ShadowMap.lastWidth);
    verify(mListener).onRenderingRestored();
  }

  @Test
  public void repeatedFailureReportsOnce()
  {
    Map map = attach(DisplayType.Device);
    Map.CallbackUnsupported unsupported = mock(Map.CallbackUnsupported.class);
    map.setCallbackUnsupported(unsupported);
    ShadowMap.failures = 3;
    map.onSurfaceChanged(mContext, mSurface, mFrame, false);
    drain();
    assertEquals(2, ShadowMap.attempts);
    verify(unsupported).report();
    verify(mListener, never()).onRenderingRestored();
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
