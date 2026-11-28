package app.organicmaps.util;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;

import android.app.Application;
import android.content.ActivityNotFoundException;
import android.content.ContextWrapper;
import android.content.Intent;
import android.provider.Settings;
import java.util.ArrayList;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 28)
public class BatterySettingsFallbackTest
{
  @Test
  public void availableAppInfoIsOpenedDirectly()
  {
    final FailingContext context = new FailingContext(0, new ActivityNotFoundException());
    TrackRecordingBatteryWarning.openSettings(context, false);
    assertEquals(List.of(Settings.ACTION_APPLICATION_DETAILS_SETTINGS), context.actions);
    assertEquals("package:" + context.getPackageName(), context.lastIntent.getDataString());
  }

  @Test
  public void missingDestinationFallsBackToSystemSettings()
  {
    final FailingContext context = new FailingContext(1, new ActivityNotFoundException());
    TrackRecordingBatteryWarning.openSettings(context, false);
    assertEquals(List.of(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Settings.ACTION_SETTINGS), context.actions);
  }

  @Test
  public void protectedDestinationFallsBackToSystemSettings()
  {
    final FailingContext context = new FailingContext(1, new SecurityException());
    TrackRecordingBatteryWarning.openSettings(context, false);
    assertEquals(List.of(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Settings.ACTION_SETTINGS), context.actions);
  }

  @Test
  public void unavailableSettingsDoNotInterruptTheAdvisory()
  {
    final FailingContext context = new FailingContext(2, new ActivityNotFoundException());
    TrackRecordingBatteryWarning.openSettings(context, false);
    assertEquals(List.of(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Settings.ACTION_SETTINGS), context.actions);
  }

  @Test
  public void unavailableSamsungSettingsFallBackToAppInfo()
  {
    for (RuntimeException failure : new RuntimeException[] {new ActivityNotFoundException(), new SecurityException()})
    {
      final FailingContext context = new FailingContext(1, failure);
      TrackRecordingBatteryWarning.openSettings(context, true);
      assertEquals(List.of("com.samsung.android.sm.ACTION_OPEN_CHECKABLE_LISTACTIVITY",
                           Settings.ACTION_APPLICATION_DETAILS_SETTINGS),
                   context.actions);
    }
  }

  @Test(expected = IllegalStateException.class)
  public void unexpectedFailureIsNotSuppressed()
  {
    TrackRecordingBatteryWarning.openSettings(new FailingContext(1, new IllegalStateException()), false);
  }

  private static class FailingContext extends ContextWrapper
  {
    private int mFailuresRemaining;
    private final RuntimeException mFailure;
    final List<String> actions = new ArrayList<>();
    Intent lastIntent;

    FailingContext(int failures, RuntimeException failure)
    {
      super(RuntimeEnvironment.getApplication());
      mFailuresRemaining = failures;
      mFailure = failure;
    }

    @Override
    public void startActivity(Intent intent)
    {
      assertNotEquals(0, intent.getFlags() & Intent.FLAG_ACTIVITY_NEW_TASK);
      actions.add(intent.getAction());
      lastIntent = intent;
      if (mFailuresRemaining-- > 0)
        throw mFailure;
    }
  }
}
