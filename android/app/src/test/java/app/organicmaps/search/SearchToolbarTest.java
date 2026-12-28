package app.organicmaps.search;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.app.Application;
import android.view.View;
import android.widget.EditText;
import androidx.appcompat.app.AppCompatActivity;
import app.organicmaps.R;
import app.organicmaps.widget.SearchToolbarController;
import java.util.ArrayList;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class SearchToolbarTest
{
  @Test
  public void restoreIsSilentAndTypingClearsTheCategoryFlag()
  {
    try (var host = Robolectric.buildActivity(AppCompatActivity.class))
    {
      final AppCompatActivity activity = host.get();
      activity.setTheme(R.style.MwmTheme);
      host.setup();
      final View root = activity.getLayoutInflater().inflate(R.layout.toolbar_with_search, null);
      final List<String> queries = new ArrayList<>();
      final SearchToolbarController toolbar = new SearchToolbarController(root, activity) {
        @Override
        protected void onTextChanged(String query)
        {
          queries.add(query);
        }
      };
      final EditText field = root.findViewById(R.id.query);
      toolbar.setQuerySilently("cached", false);
      assertTrue(queries.isEmpty());
      assertEquals(6, field.getSelectionStart());
      assertTrue(toolbar.getBackPressedCallback().isEnabled());

      toolbar.setQuery("park", true);
      assertTrue(toolbar.isCategory());
      field.append("s");
      assertFalse(toolbar.isCategory());
      toolbar.clear();
      assertFalse(toolbar.getBackPressedCallback().isEnabled());
      assertEquals(List.of("park", "parks", ""), queries);
    }
  }
}
