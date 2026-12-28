package app.organicmaps.search;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockConstruction;
import static org.mockito.Mockito.when;

import android.app.Application;
import androidx.fragment.app.FragmentManager;
import androidx.viewpager.widget.ViewPager;
import com.google.android.material.tabs.TabLayout;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class TabAdapterTest
{
  @Test
  public void inspectingAnUnattachedTabLeavesConstructionToThePager()
  {
    final FragmentManager manager = mock(FragmentManager.class);
    final ViewPager pager = mock(ViewPager.class);
    final TabLayout tabs = mock(TabLayout.class);
    try (var categories = mockConstruction(SearchCategoriesFragment.class))
    {
      final TabAdapter adapter = new TabAdapter(manager, pager, tabs, false);
      assertNull(adapter.getTabView(0));
      assertNull(adapter.getTabList(0));
      assertTrue(categories.constructed().isEmpty());
      final var fragment = adapter.getItem(0);
      assertEquals(1, categories.constructed().size());
      when(manager.getFragments()).thenReturn(List.of(fragment));
      final TabAdapter restored = new TabAdapter(manager, pager, tabs, false);
      assertSame(fragment, restored.getItem(0));
      assertEquals(1, categories.constructed().size());
    }
  }
}
