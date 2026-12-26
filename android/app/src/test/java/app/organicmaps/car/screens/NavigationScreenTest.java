package app.organicmaps.car.screens;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;

import android.content.Context;
import androidx.car.app.navigation.model.Destination;
import app.organicmaps.routing.R;
import app.organicmaps.routing.TrackDestination;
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
  public void trackDestinationReflectsDirectionAndGaps()
  {
    assertEquals(R.string.navigate_track_finish, TrackDestination.getLabel(track(false, false)));
    assertEquals(R.string.navigate_track_start, TrackDestination.getLabel(track(true, false)));
    assertEquals(R.string.navigate_track_section_finish, TrackDestination.getLabel(track(false, true)));
    assertEquals(R.string.navigate_track_section_start, TrackDestination.getLabel(track(true, true)));
  }

  @Test
  public void namedTrackDestinationKeepsTheEndpointLabel()
  {
    final FollowedTrackInfo track = track(true, false);
    when(track.getName()).thenReturn("My Ride");
    final Context context = mock(Context.class);
    when(context.getString(R.string.navigate_track_start)).thenReturn("Track Start");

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
