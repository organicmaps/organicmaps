package app.organicmaps.sdk.location;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;

import android.content.Context;
import app.organicmaps.sdk.util.log.Logger;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 28)
public class LocationProviderFactoryTest
{
  @Test
  public void sdkWithoutGmsModuleUsesNativeProvider()
  {
    try (var logger = mockStatic(Logger.class))
    {
      final Context context = RuntimeEnvironment.getApplication();
      final LocationProviderFactory factory = new LocationProviderFactory();
      assertFalse(factory.isGmsLocationProviderAvailable(context));
      assertTrue(factory.getProvider(context, mock(BaseLocationProvider.Listener.class))
                     instanceof AndroidNativeProvider);
    }
  }
}
