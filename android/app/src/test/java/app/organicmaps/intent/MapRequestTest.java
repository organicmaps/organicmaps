package app.organicmaps.intent;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.app.Application;
import android.content.Intent;
import android.net.Uri;
import app.organicmaps.api.MapRequest;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class MapRequestTest
{
  @Test
  public void navigationCommandsAddressTheExistingPlan()
  {
    final Intent stop = new Intent("android.intent.action.NAVIGATE", Uri.parse("geo:1,2?intent=add_a_stop"));
    assertTrue(MapRequest.addressesCurrentRoute(stop));
    final Intent overview = new Intent(Intent.ACTION_VIEW, Uri.parse("geo.action:?act=route_overview"));
    assertTrue(MapRequest.addressesCurrentRoute(overview));
    final Intent search = new Intent("androidx.car.app.action.NAVIGATE", Uri.parse("geo:0,0?q=coffee"));
    assertFalse(MapRequest.addressesCurrentRoute(search));
  }

  @Test
  public void voiceControlsDoNotReplaceTheRoutePreview()
  {
    assertTrue(MapRequest.addressesCurrentRoute(new Intent(Intent.ACTION_VIEW, Uri.parse("geo.action:?act=mute"))));
    assertTrue(
        MapRequest.addressesCurrentRoute(new Intent(Intent.ACTION_VIEW, Uri.parse("geo.action.offline:?act=unmute"))));
  }

  @Test
  public void sharedFileSupersedesRecoveryButAnEmptyLaunchDoesNot()
  {
    assertFalse(MapRequest.isExplicit(new Intent(Intent.ACTION_MAIN)));
    final Intent share =
        new Intent(Intent.ACTION_SEND).putExtra(Intent.EXTRA_STREAM, Uri.parse("content://maps/trip.gpx"));
    assertTrue(MapRequest.isExplicit(share));
    assertFalse(MapRequest.addressesCurrentRoute(share));
  }
}
