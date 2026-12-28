package app.organicmaps.editor;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;

import android.app.Application;
import android.view.ContextThemeWrapper;
import android.widget.FrameLayout;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.editor.data.LocalizedStreet;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class EditorPickerTest
{
  private static FrameLayout parent()
  {
    return new FrameLayout(new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme));
  }

  @Test
  public void streetRadioSavesTheLatestBindingWithoutAnAdapterPosition()
  {
    final StreetFragment host = mock(StreetFragment.class);
    final LocalizedStreet[] streets = {new LocalizedStreet("First", ""), new LocalizedStreet("Second", "")};
    final StreetAdapter adapter = new StreetAdapter(host, streets, streets[0]);
    final StreetAdapter.StreetViewHolder row =
        (StreetAdapter.StreetViewHolder) adapter.onCreateViewHolder(parent(), adapter.getItemViewType(0));
    adapter.onBindViewHolder(row, 0);
    adapter.onBindViewHolder(row, 1);
    assertEquals(RecyclerView.NO_POSITION, row.getBindingAdapterPosition());

    row.selected.performClick();
    assertTrue(row.selected.isChecked());
    assertSame(streets[1], adapter.getSelectedStreet());
    verify(host).saveStreet(streets[1]);
  }

  @Test
  public void selfServiceRowAndRadioSaveTheBoundOption()
  {
    final SelfServiceFragment host = mock(SelfServiceFragment.class);
    final SelfServiceAdapter adapter = new SelfServiceAdapter(host, "no");
    final SelfServiceAdapter.ViewHolder row = adapter.onCreateViewHolder(parent(), adapter.getItemViewType(0));
    adapter.onBindViewHolder(row, 0);
    row.itemView.performClick();
    verify(host).saveSelection("yes");

    adapter.onBindViewHolder(row, 1);
    row.selected.performClick();
    assertTrue(row.selected.isChecked());
    assertEquals("only", adapter.getSelected());
    verify(host).saveSelection("only");
  }
}
