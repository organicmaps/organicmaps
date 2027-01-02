package app.organicmaps.sdk.util;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.when;

import android.content.res.Resources;
import app.organicmaps.sdk.R;
import java.util.Locale;
import org.junit.Test;

public class StringUtilsTest
{
  @Test
  public void openingHoursIntervalsUseLocalizedDigitsAndOmitEmptyUnits()
  {
    final Resources resources = mock(Resources.class);
    when(resources.getString(R.string.hour)).thenReturn("س");
    when(resources.getString(R.string.minute)).thenReturn("د");
    final Locale previous = Locale.getDefault();
    try
    {
      Locale.setDefault(Locale.forLanguageTag("ar-EG"));
      assertEquals("٠ د", StringUtils.formatOpeningHoursInterval(resources, 0));
      assertEquals("٥٩ د", StringUtils.formatOpeningHoursInterval(resources, 59));
      assertEquals("١ س", StringUtils.formatOpeningHoursInterval(resources, 60));
      assertEquals("١ س ٥ د", StringUtils.formatOpeningHoursInterval(resources, 65));
      assertEquals("٢ س ٥٩ د", StringUtils.formatOpeningHoursInterval(resources, 179));
    }
    finally
    {
      Locale.setDefault(previous);
    }
  }
}
