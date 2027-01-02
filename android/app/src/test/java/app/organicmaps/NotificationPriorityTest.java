package app.organicmaps;

import static org.junit.Assert.assertEquals;

import android.app.Application;
import androidx.core.app.NotificationCompat;
import app.organicmaps.location.TrackRecordingService;
import app.organicmaps.routing.NavigationService;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 23)
public class NotificationPriorityTest
{
  @Test
  public void recordingUsesLowPriority()
  {
    final TrackRecordingService service = Robolectric.buildService(TrackRecordingService.class).get();
    assertEquals(NotificationCompat.PRIORITY_LOW, service.getNotificationBuilder(service).build().priority);
  }

  @Test
  public void navigationUsesLowPriority()
  {
    final Application context = RuntimeEnvironment.getApplication();
    assertEquals(NotificationCompat.PRIORITY_LOW, NavigationService.getNotificationBuilder(context).build().priority);
  }
}
