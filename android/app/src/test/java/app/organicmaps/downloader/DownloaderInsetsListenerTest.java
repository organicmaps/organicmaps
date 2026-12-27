package app.organicmaps.downloader;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;

import android.app.Application;
import android.view.ContextThemeWrapper;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import androidx.core.graphics.Insets;
import androidx.core.view.WindowInsetsCompat;
import app.organicmaps.R;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class DownloaderInsetsListenerTest
{
  @Test
  public void unchangedMarginsDoNotRelayoutAndActionOwnsBottomInsetWhenVisible()
  {
    final var context = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
    final View root = LayoutInflater.from(context).inflate(R.layout.fragment_downloader, null);
    final View recycler = root.findViewById(R.id.recycler);
    final View action = root.findViewById(R.id.action);
    final var listener = new DownloaderInsetsListener(root);
    final var insets = new WindowInsetsCompat.Builder()
                           .setInsets(WindowInsetsCompat.Type.systemBars(), Insets.of(11, 0, 22, 33))
                           .build();
    action.setVisibility(View.GONE);
    assertSame(WindowInsetsCompat.CONSUMED, listener.onApplyWindowInsets(root, insets));
    final var params = (ViewGroup.MarginLayoutParams) recycler.getLayoutParams();
    assertEquals(11, params.leftMargin);
    assertEquals(22, params.rightMargin);
    assertEquals(33, recycler.getPaddingBottom());

    recycler.layout(0, 0, 300, 400);
    listener.onApplyWindowInsets(root, insets);
    assertFalse(recycler.isLayoutRequested());
    action.setVisibility(View.VISIBLE);
    final var changed = new WindowInsetsCompat.Builder(insets)
                            .setInsets(WindowInsetsCompat.Type.systemBars(), Insets.of(44, 0, 55, 33))
                            .build();
    listener.onApplyWindowInsets(root, changed);
    assertTrue(recycler.isLayoutRequested());
    assertEquals(44, params.leftMargin);
    assertEquals(55, params.rightMargin);
    assertEquals(0, recycler.getPaddingBottom());
    assertEquals(33, ((ViewGroup.MarginLayoutParams) action.getLayoutParams()).bottomMargin);
  }
}
