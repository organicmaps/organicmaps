package app.organicmaps.editor;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.mock;

import android.app.Application;
import android.view.ContextThemeWrapper;
import android.view.LayoutInflater;
import android.widget.EditText;
import android.widget.TextView;
import app.organicmaps.R;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34)
public class FeatureCategoryFooterTest
{
  @Test
  public void sendButtonUsesDayColors()
  {
    checkSendButtonColors();
  }

  @Test
  @Config(qualifiers = "night")
  public void sendButtonUsesNightColors()
  {
    checkSendButtonColors();
  }

  private void checkSendButtonColors()
  {
    final var context = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
    final var footer = LayoutInflater.from(context).inflate(R.layout.item_feature_category_footer, null);
    final var holder =
        new FeatureCategoryAdapter.FooterViewHolder(footer, mock(FeatureCategoryAdapter.FooterListener.class));
    final TextView send = footer.findViewById(R.id.send_note_button);
    final EditText note = footer.findViewById(R.id.note_edit_text);

    holder.bind("A missing bench");
    assertEquals(context.getColor(R.color.button_accent_text), send.getCurrentTextColor());
    note.setText("");
    assertEquals(context.getColor(R.color.button_accent_text_disabled), send.getCurrentTextColor());
  }
}
