package app.organicmaps.maplayer;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertNotNull;

import android.app.Application;
import android.content.Context;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.view.ContextThemeWrapper;
import android.view.LayoutInflater;
import androidx.annotation.DrawableRes;
import androidx.annotation.Nullable;
import androidx.core.content.ContextCompat;
import androidx.core.view.ViewCompat;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.maplayer.traffic.TrafficManager;
import java.lang.reflect.Field;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class,
        shadows = {LayersButtonTest.ShadowFramework.class, LayersButtonTest.ShadowTrafficManager.class})
public class LayersButtonTest
{
  private Context mContext;
  private LayersButton mButton;
  private MapButtonsController mController;
  private int mActiveTint;
  private int mInactiveTint;

  @Before
  public void setUp() throws ReflectiveOperationException
  {
    ShadowFramework.reset();
    ShadowTrafficManager.sEnabled = false;
    mContext = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
    mButton = (LayersButton) LayoutInflater.from(mContext).inflate(R.layout.map_buttons_layers, null);
    mController = new MapButtonsController();
    final Field buttonField = MapButtonsController.class.getDeclaredField("mToggleMapLayerButton");
    buttonField.setAccessible(true);
    buttonField.set(mController, mButton);
    mActiveTint = ContextCompat.getColor(mContext, R.color.base_accent);
    mInactiveTint = ContextCompat.getColor(mContext, R.color.icon_tint);
    assertNotEquals(mActiveTint, mInactiveTint);
  }

  @Test
  public void updatesGlyphTintAndAccessibleStateForActiveLayers()
  {
    ShadowFramework.sIsolinesEnabled = true;
    mController.updateLayerButton();
    assertButtonState(R.drawable.ic_layers_isolines_active, mActiveTint,
                      mContext.getString(R.string.button_layer_terrain));

    ShadowFramework.sSubwayEnabled = true;
    mController.updateLayerButton();
    assertButtonState(R.drawable.ic_layers_subway_active, mActiveTint,
                      mContext.getString(R.string.button_layer_subway));

    ShadowFramework.sSubwayEnabled = false;
    mController.updateLayerButton();
    assertButtonState(R.drawable.ic_layers_isolines_active, mActiveTint,
                      mContext.getString(R.string.button_layer_terrain));

    ShadowFramework.sIsolinesEnabled = false;
    mController.updateLayerButton();
    assertButtonState(R.drawable.ic_layers, mInactiveTint, null);
  }

  private void assertButtonState(@DrawableRes int expectedIconRes, int expectedTint,
                                 @Nullable CharSequence expectedStateDescription)
  {
    assertNotNull(mButton.getDrawable());
    assertEquals(expectedIconRes, Shadows.shadowOf(mButton.getDrawable()).getCreatedFromResId());
    final ColorStateList tintList = mButton.getImageTintList();
    assertNotNull(tintList);
    assertEquals(expectedTint, tintList.getColorForState(mButton.getDrawableState(), Color.TRANSPARENT));
    assertEquals(expectedStateDescription, ViewCompat.getStateDescription(mButton));
  }

  @Implements(Framework.class)
  public static class ShadowFramework
  {
    static boolean sSubwayEnabled;
    static boolean sIsolinesEnabled;
    static boolean sOutdoorsEnabled;
    static boolean sHikingEnabled;
    static boolean sCyclingEnabled;
    static boolean sBackgroundTilesEnabled;

    static void reset()
    {
      sSubwayEnabled = false;
      sIsolinesEnabled = false;
      sOutdoorsEnabled = false;
      sHikingEnabled = false;
      sCyclingEnabled = false;
      sBackgroundTilesEnabled = false;
    }

    @Implementation
    protected static boolean nativeIsTransitSchemeEnabled()
    {
      return sSubwayEnabled;
    }

    @Implementation
    protected static boolean nativeIsIsolinesLayerEnabled()
    {
      return sIsolinesEnabled;
    }

    @Implementation
    protected static boolean nativeIsOutdoorsLayerEnabled()
    {
      return sOutdoorsEnabled;
    }

    @Implementation
    protected static boolean nativeIsHikingLayerEnabled()
    {
      return sHikingEnabled;
    }

    @Implementation
    protected static boolean nativeIsCyclingLayerEnabled()
    {
      return sCyclingEnabled;
    }

    @Implementation
    protected static boolean nativeIsBackgroundTilesEnabled()
    {
      return sBackgroundTilesEnabled;
    }
  }

  @Implements(TrafficManager.class)
  public static class ShadowTrafficManager
  {
    static boolean sEnabled;

    @Implementation
    protected boolean isEnabled()
    {
      return sEnabled;
    }
  }
}
