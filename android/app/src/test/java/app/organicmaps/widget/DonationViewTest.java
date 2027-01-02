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

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = {23, 34})
public class DonationViewTest
{
  @Test
  public void detachCancelsPendingDonationAndAllowsAnotherClick()
  {
    try (var controller = Robolectric.buildActivity(AppCompatActivity.class))
    {
      final AppCompatActivity activity = controller.get();
      activity.setTheme(R.style.MwmTheme);
      controller.setup();
      activity.setContentView(R.layout.about);
      final DonationView donation = activity.findViewById(R.id.donate);
      final ViewGroup parent = (ViewGroup) donation.getParent();
      final View card = donation.findViewById(R.id.donationRoot);
      final View button = donation.findViewById(R.id.donation_actionButton);
      int[] calls = {0};
      donation.setOnDonateClickListener(() -> ++calls[0]);
      final var main = shadowOf(Looper.getMainLooper());
      main.idleFor(Duration.ofMillis(100));
      assertTrue(card.getClipToOutline());
      assertTrue(card.getWidth() > 0);
      button.performClick();
      assertEquals(0, calls[0]);
      parent.removeView(donation);
      main.idleFor(Duration.ofSeconds(1));
      assertEquals(0, calls[0]);
      parent.addView(donation);
      main.idleFor(Duration.ofMillis(100));
      button.performClick();
      main.idleFor(Duration.ofSeconds(1));
      assertEquals(1, calls[0]);
    }
  }
}
