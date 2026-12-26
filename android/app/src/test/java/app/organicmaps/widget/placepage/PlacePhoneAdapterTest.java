package app.organicmaps.widget.placepage;

import static org.junit.Assert.assertEquals;

import android.app.Application;
import android.view.ContextThemeWrapper;
import android.widget.FrameLayout;
import android.widget.TextView;
import app.organicmaps.R;
import app.organicmaps.widget.placepage.sections.PlacePhoneAdapter;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class PlacePhoneAdapterTest
{
  @Test
  public void switchingPlacesClearsPreviousNumbers()
  {
    final PlacePhoneAdapter adapter = new PlacePhoneAdapter();
    adapter.refreshPhones("123; ; 456");
    assertEquals(2, adapter.getItemCount());
    adapter.refreshPhones("");
    assertEquals(0, adapter.getItemCount());
    adapter.refreshPhones("789");
    assertEquals(1, adapter.getItemCount());
    final var parent = new FrameLayout(new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme));
    final var row = adapter.onCreateViewHolder(parent, 0);
    adapter.onBindViewHolder(row, 0);
    final TextView label = row.itemView.findViewById(R.id.tv__place_phone);
    assertEquals("789", label.getText().toString());
  }
}
