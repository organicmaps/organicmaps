package app.organicmaps.sdk.location;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;

import android.app.Application;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class GmsLocationProviderTest
{
  @Test
  public void mergedManifestRegistersTheLocationBackend()
  {
    final Application app = RuntimeEnvironment.getApplication();
    // Robolectric initializes providers on first use.
    try (var client =
             app.getContentResolver().acquireContentProviderClient(app.getPackageName() + ".location-provider-init"))
    {
      assertNotNull(client);
      assertFalse(GmsLocationProviderRegistry.factory() instanceof GmsLocationProviderFactoryStub);
    }
  }
}
