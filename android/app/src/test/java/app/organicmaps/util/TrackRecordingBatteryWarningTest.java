package app.organicmaps.util;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import app.organicmaps.R;
import org.junit.Test;

public class TrackRecordingBatteryWarningTest
{
  @Test
  public void samsungInstructionsFollowTheSleepListVersion()
  {
    assertEquals(R.string.background_recording_samsung_warning_message_legacy,
                 TrackRecordingBatteryWarning.warningMessage(28, true));
    assertEquals(R.string.background_recording_samsung_warning_message_legacy,
                 TrackRecordingBatteryWarning.warningMessage(29, true));
    assertEquals(R.string.background_recording_samsung_warning_message,
                 TrackRecordingBatteryWarning.warningMessage(30, true));
    assertEquals(R.string.background_recording_samsung_warning_message,
                 TrackRecordingBatteryWarning.warningMessage(37, true));
  }

  @Test
  public void otherDevicesUseTheAvailableBackgroundRestrictionControls()
  {
    assertEquals(R.string.background_recording_warning_message_legacy,
                 TrackRecordingBatteryWarning.warningMessage(28, false));
    assertEquals(R.string.background_recording_warning_message_legacy,
                 TrackRecordingBatteryWarning.warningMessage(30, false));
    assertEquals(R.string.background_recording_warning_message, TrackRecordingBatteryWarning.warningMessage(31, false));
    assertEquals(R.string.background_recording_warning_message, TrackRecordingBatteryWarning.warningMessage(37, false));
  }

  @Test
  public void onlyManufacturersWithKnownRestrictionsNeedAReminder()
  {
    for (String vendor : new String[] {"Samsung", "Xiaomi", "POCO", "Huawei", "OnePlus", "HMD Global", "RugOne"})
      assertTrue(vendor, TrackRecordingBatteryWarning.needsManufacturerReminder(vendor));
    assertFalse(TrackRecordingBatteryWarning.needsManufacturerReminder("Google"));
    assertFalse(TrackRecordingBatteryWarning.needsManufacturerReminder("unknown"));
  }

  @Test
  public void manufacturerGuidesHandleAliasesAndUnknownDevices()
  {
    assertEquals("https://dontkillmyapp.com/samsung?0&app=Organic%20Maps",
                 TrackRecordingBatteryWarning.instructionsUrl("SaMsUnG"));
    assertEquals("https://dontkillmyapp.com/xiaomi?0&app=Organic%20Maps",
                 TrackRecordingBatteryWarning.instructionsUrl("POCO"));
    assertEquals("https://dontkillmyapp.com/nokia?0&app=Organic%20Maps",
                 TrackRecordingBatteryWarning.instructionsUrl("HMD Global"));
    assertEquals("https://dontkillmyapp.com/oneplus?0&app=Organic%20Maps",
                 TrackRecordingBatteryWarning.instructionsUrl("OnePlus"));
    assertEquals("https://dontkillmyapp.com/stock_android?0&app=Organic%20Maps",
                 TrackRecordingBatteryWarning.instructionsUrl("Google"));
    assertEquals("https://dontkillmyapp.com/?0&app=Organic%20Maps",
                 TrackRecordingBatteryWarning.instructionsUrl("unknown"));
  }
}
