package app.organicmaps.widget.colorpicker;

import static org.junit.Assert.assertEquals;

import android.app.Application;
import android.graphics.Color;
import android.view.ContextThemeWrapper;
import android.view.View;
import android.widget.EditText;
import app.organicmaps.R;
import java.util.ArrayList;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34, qualifiers = "ar-rEG")
public class ColorSlidersViewTest
{
  @Test
  public void localizedChannelsKeepAnEditableAsciiHexCode()
  {
    final var context = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
    final var sliders = new ColorSlidersView(context);
    final var labels = new ArrayList<View>();
    sliders.setColor(Color.RED);
    sliders.findViewsWithText(labels, "FF0000", View.FIND_VIEWS_WITH_TEXT);
    assertEquals(1, labels.size());
    final EditText hex = (EditText) labels.get(0);

    sliders.setColor(Color.rgb(5, 16, 255));
    labels.clear();
    sliders.findViewsWithText(labels, "١٦", View.FIND_VIEWS_WITH_TEXT);
    assertEquals(1, labels.size());
    assertEquals("0510FF", hex.getText().toString());
    hex.setText("12AB");
    sliders.setColor(sliders.getColor());
    assertEquals("12AB", hex.getText().toString());
    hex.setText("FF0000");
    assertEquals(Color.RED, sliders.getColor());
  }
}
