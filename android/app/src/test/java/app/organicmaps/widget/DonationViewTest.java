package app.organicmaps.widget;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;
import static org.robolectric.Shadows.shadowOf;

import android.app.Application;
import android.os.Looper;
import android.view.View;
import android.view.ViewGroup;
import androidx.appcompat.app.AppCompatActivity;
import app.organicmaps.R;
import java.time.Duration;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.shadows.ShadowChoreographer;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34)
public class DonationViewTest
{
  private static final Duration FRAME_INTERVAL = Duration.ofMillis(16);

  @Test
  public void detachCancelsTheDonationDuringEitherAnimation()
  {
    try (var controller = Robolectric.buildActivity(AppCompatActivity.class))
    {
      final AppCompatActivity activity = controller.get();
      activity.setTheme(R.style.MwmTheme);
      controller.setup();
      final int[] calls = {0};
      final Runnable donate = () -> ++calls[0];
      final int framesDuringPulse = 4;
      final int framesDuringPress = 12;
      final boolean wasFrameClockPaused = ShadowChoreographer.isPaused();
      final Duration oldFrameDelay = ShadowChoreographer.getFrameDelay();
      // With the default frame clock, Robolectric can finish every animation in one idle.
      ShadowChoreographer.setPaused(true);
      ShadowChoreographer.setFrameDelay(FRAME_INTERVAL);
      try
      {
        for (final int framesBeforeDetach : new int[] {framesDuringPulse, framesDuringPress})
        {
          final DonationView donation = showDonation(activity, donate);
          final View card = donation.findViewById(R.id.donationRoot);
          final View highlight = donation.findViewById(R.id.donation_highlightOverlay);
          donation.findViewById(R.id.donation_actionButton).performClick();
          advanceFrames(framesBeforeDetach);
          if (framesBeforeDetach == framesDuringPulse)
          {
            assertTrue(card.getScaleX() > 1f);
            assertEquals(0f, highlight.getAlpha(), 0f);
          }
          else
          {
            assertTrue(highlight.getAlpha() > 0f);
          }
          assertEquals(0, calls[0]);
          ((ViewGroup) donation.getParent()).removeView(donation);
          advanceFrames(32);
          assertEquals(0, calls[0]);
        }

        final DonationView donation = showDonation(activity, donate);
        donation.findViewById(R.id.donation_actionButton).performClick();
        advanceFrames(32);
        assertEquals(1, calls[0]);
      }
      finally
      {
        ShadowChoreographer.setFrameDelay(oldFrameDelay);
        ShadowChoreographer.setPaused(wasFrameClockPaused);
      }
    }
  }

  private static void advanceFrames(int frames)
  {
    final var main = shadowOf(Looper.getMainLooper());
    for (int frame = 0; frame < frames; ++frame)
      main.idleFor(FRAME_INTERVAL);
  }

  private static DonationView showDonation(AppCompatActivity activity, Runnable donate)
  {
    activity.setContentView(R.layout.about);
    final DonationView donation = activity.findViewById(R.id.donate);
    donation.setOnDonateClickListener(donate);
    advanceFrames(6);
    return donation;
  }
}
