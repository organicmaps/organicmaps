package app.organicmaps.car.screens;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.content.Context;
import androidx.car.app.navigation.model.Destination;
import app.organicmaps.routing.RoutePointLabels;
import app.organicmaps.sdk.car.renderer.Renderer;
import app.organicmaps.sdk.routing.FollowedTrackInfo;
import app.organicmaps.sdk.routing.RoutingInfo;
import org.junit.Before;
import org.junit.Test;

public class NavigationScreenTest
{
  private Renderer mRenderer;
  private RoutingInfo mInfo;

  @Before
  public void setUp()
  {
    mRenderer = mock(Renderer.class);
    mInfo = mock(RoutingInfo.class);
  }

  @Test
  public void cameraAlertDoesNotRequireKnownRoadLimit()
  {
    when(mInfo.isSpeedCamLimitExceeded()).thenReturn(true);
    NavigationScreen.updateSpeedLimit(mRenderer, true, mInfo);
    verify(mRenderer).setSpeedLimit(null);
    verify(mRenderer).setAlertForced(true);
  }

  @Test
  public void clearedCameraFlagClearsForcedAlert()
  {
    NavigationScreen.updateSpeedLimit(mRenderer, true, mInfo);
    verify(mRenderer).setAlertForced(false);
  }

  @Test
  public void missingRoutingInfoClearsForcedAlert()
  {
    NavigationScreen.updateSpeedLimit(mRenderer, true, null);
    verify(mRenderer).setAlertForced(false);
  }

  @Test
  public void stoppedNavigationClearsForcedAlert()
  {
    when(mInfo.isSpeedCamLimitExceeded()).thenReturn(true);
    NavigationScreen.updateSpeedLimit(mRenderer, false, mInfo);
    verify(mRenderer).setAlertForced(false);
  }

  @Test
  public void trackEndpointLabelMatchesThePhonePlanner()
  {
    for (final boolean reversed : new boolean[] {false, true})
    {
      for (final boolean endsAtGap : new boolean[] {false, true})
      {
        final FollowedTrackInfo track = track(reversed, endsAtGap);
        assertEquals(RoutePointLabels.trackDestination(track), NavigationScreen.getTrackEndpointLabel(track));
      }
    }
  }

  @Test
  public void namedTrackDestinationKeepsTheEndpointLabel()
  {
    final FollowedTrackInfo track = track(true, false);
    when(track.getName()).thenReturn("My Ride");
    final Context context = mock(Context.class);
    when(context.getString(NavigationScreen.getTrackEndpointLabel(track))).thenReturn("Track Start");

    final Destination destination = NavigationScreen.createTrackDestination(context, track);
    assertEquals("Track Start", destination.getName().toString());
    assertEquals("My Ride", destination.getAddress().toString());
  }

  private static FollowedTrackInfo track(boolean reversed, boolean endsAtGap)
  {
    final FollowedTrackInfo track = mock(FollowedTrackInfo.class);
    when(track.isReversed()).thenReturn(reversed);
    when(track.endsAtGap()).thenReturn(endsAtGap);
    return track;
  }
}
