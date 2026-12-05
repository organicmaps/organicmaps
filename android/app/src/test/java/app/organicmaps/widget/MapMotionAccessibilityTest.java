package app.organicmaps.widget;

import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.CALLS_REAL_METHODS;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.Window;
import app.organicmaps.MwmActivity;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.util.ReflectionHelpers;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = {23, 35})
public class MapMotionAccessibilityTest
{
  @Test
  public void touchExplorationReachesTheWindowHierarchy()
  {
    MwmActivity activity = mock(MwmActivity.class, CALLS_REAL_METHODS);
    Window window = mock(Window.class);
    ReflectionHelpers.setField(activity, "mWindow", window);
    doReturn(window).when(activity).getWindow();
    MotionEvent event = MotionEvent.obtain(0, 0, MotionEvent.ACTION_HOVER_ENTER, 100, 100, 0);
    event.setSource(InputDevice.SOURCE_TOUCHSCREEN);
    try
    {
      when(window.superDispatchGenericMotionEvent(event)).thenReturn(true);
      assertTrue(activity.dispatchGenericMotionEvent(event));
      verify(window).superDispatchGenericMotionEvent(event);
    }
    finally
    {
      event.recycle();
    }
  }
}
