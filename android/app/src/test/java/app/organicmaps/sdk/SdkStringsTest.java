package app.organicmaps.sdk;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verifyNoInteractions;

import android.app.Application;
import android.content.Context;
import app.organicmaps.sdk.util.Utils;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, qualifiers = "fr")
public class SdkStringsTest
{
  @Test
  public void sdkAndHostKeysUseTheCurrentResources()
  {
    final Context withoutLookup = mock(Context.class);
    assertEquals(R.string.toll_road, Utils.getStringIdByKey(withoutLookup, "toll_road"));
    verifyNoInteractions(withoutLookup);

    final Context context = RuntimeEnvironment.getApplication();
    assertEquals(context.getString(R.string.toll_road), Utils.getStringValueByKey(context, "toll_road"));
    assertEquals(app.organicmaps.R.string.download_maps, Utils.getStringIdByKey(context, "download_maps"));
    assertEquals("missing_extension", Utils.getStringValueByKey(context, "missing_extension"));
  }
}
