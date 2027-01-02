package app.organicmaps.editor;

import static org.junit.Assert.assertEquals;

import android.app.Application;
import android.os.Parcelable;
import android.util.SparseArray;
import android.view.ContextThemeWrapper;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.EditText;
import android.widget.FrameLayout;
import app.organicmaps.R;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34)
public class EditorFormStateTest
{
  @Test
  public void noteAndSelectionSurviveViewRecreation()
  {
    final var context = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
    final var inflater = LayoutInflater.from(context);
    final var parent = new FrameLayout(context);
    final View form = inflater.inflate(R.layout.fragment_editor, parent, false);
    final EditText note = form.findViewById(R.id.editor_note);
    note.setText("Check the opening hours");
    note.setSelection(10, 17);
    // The last field with the shared input ID must not populate the house number.
    final EditText levels = form.findViewById(R.id.block_levels).findViewById(R.id.input);
    levels.setText("5");
    final var state = new SparseArray<Parcelable>();
    form.saveHierarchyState(state);

    final View restored = inflater.inflate(R.layout.fragment_editor, parent, false);
    restored.restoreHierarchyState(state);
    final EditText restoredNote = restored.findViewById(R.id.editor_note);
    assertEquals("Check the opening hours", restoredNote.getText().toString());
    assertEquals(10, restoredNote.getSelectionStart());
    assertEquals(17, restoredNote.getSelectionEnd());
    final EditText number = restored.findViewById(R.id.block_building).findViewById(R.id.input);
    assertEquals("", number.getText().toString());
  }
}
