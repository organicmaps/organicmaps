package app.organicmaps;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.doCallRealMethod;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.app.Application;
import android.content.Intent;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.Map;
import app.organicmaps.sdk.routing.RoutingController;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.MockedStatic;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, shadows = MwmActivityAreaRequestTest.ShadowFramework.class)
public class MwmActivityAreaRequestTest
{
  @Implements(value = Framework.class, isInAndroidSdk = false)
  public static class ShadowFramework
  {
    private static long sShownArea;

    @Implementation
    protected static void nativeShowAreaRect(long areaId)
    {
      sShownArea = areaId;
    }
  }

  @Test
  public void openingAnAreaReconcilesTheRouteBeforeDisplayingIt()
  {
    ShadowFramework.sShownArea = -1;
    final MwmActivity activity = mock(MwmActivity.class);
    final RoutingController routing = mock(RoutingController.class);
    when(activity.getIntent()).thenReturn(new Intent().putExtra(MwmActivity.EXTRA_AREA_ID, 41L));
    doCallRealMethod().when(activity).processIntent();
    doAnswer(call -> {
      assertEquals(-1L, ShadowFramework.sShownArea);
      return false;
    })
        .when(routing)
        .onExplicitMapRequest(false);

    try (MockedStatic<Map> map = mockStatic(Map.class);
         MockedStatic<RoutingController> singleton = mockStatic(RoutingController.class))
    {
      map.when(Map::isEngineCreated).thenReturn(true);
      singleton.when(RoutingController::get).thenReturn(routing);
      activity.processIntent();
    }

    verify(routing).onExplicitMapRequest(false);
    assertEquals(41L, ShadowFramework.sShownArea);
  }
}
