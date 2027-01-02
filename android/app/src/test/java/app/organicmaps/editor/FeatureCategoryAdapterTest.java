package app.organicmaps.editor;

import static org.junit.Assert.assertEquals;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;

import android.app.Application;
import android.view.ContextThemeWrapper;
import android.widget.FrameLayout;
import android.widget.TextView;
import app.organicmaps.R;
import app.organicmaps.sdk.editor.data.FeatureCategory;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34)
public class FeatureCategoryAdapterTest
{
  @Test
  public void filteringRemovesBothHeadersAndRebindsTheRecentRow()
  {
    final var host = mock(FeatureCategoryFragment.class);
    final var cafe = new FeatureCategory("amenity-cafe", "Cafe");
    final var park = new FeatureCategory("leisure-park", "Park");
    final var adapter =
        new FeatureCategoryAdapter(host, new FeatureCategory[] {cafe, park}, new FeatureCategory[] {park});
    final var parent = new FrameLayout(new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme));
    final var row = adapter.onCreateViewHolder(parent, adapter.getItemViewType(1));
    adapter.onBindViewHolder(row, 1);
    assertEquals("Park", ((TextView) row.itemView).getText());
    adapter.onBindViewHolder(row, 3);
    assertEquals("Cafe", ((TextView) row.itemView).getText());

    adapter.setCategories(new FeatureCategory[] {park}, new FeatureCategory[0]);
    assertEquals(2, adapter.getItemCount());
    adapter.onBindViewHolder(row, 0);
    row.itemView.performClick();
    verify(host).selectCategory(park);
  }
}
