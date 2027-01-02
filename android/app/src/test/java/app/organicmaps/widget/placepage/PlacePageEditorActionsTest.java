package app.organicmaps.widget.placepage;

import static org.junit.Assert.assertEquals;

import android.app.Application;
import android.view.ContextThemeWrapper;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.TextView;
import app.organicmaps.R;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = {23, 34})
public class PlacePageEditorActionsTest
{
  @Test
  public void actionLabelsFollowEditingAvailability()
  {
    final var context = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
    final View details =
        LayoutInflater.from(context).inflate(R.layout.place_page_details, new FrameLayout(context), false);
    for (int id : new int[] {R.id.tv__place_editor, R.id.tv__add_organisation, R.id.tv__place_add})
    {
      final TextView action = details.findViewById(id);
      action.setEnabled(false);
      assertEquals(context.getColor(R.color.button_accent_text_disabled), action.getCurrentTextColor());
      action.setEnabled(true);
      assertEquals(context.getColor(R.color.base_accent), action.getCurrentTextColor());
    }
  }
}
