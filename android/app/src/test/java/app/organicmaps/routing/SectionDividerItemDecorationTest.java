package app.organicmaps.routing;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;

import android.app.Application;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.view.ContextThemeWrapper;
import android.view.View;
import android.view.ViewGroup;
import androidx.annotation.NonNull;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.GraphicsMode;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
public class SectionDividerItemDecorationTest
{
  @Test
  public void dividerLeavesTheStartOfEachRowClear()
  {
    final var context = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
    final var list = new RecyclerView(context);
    list.setLayoutManager(new LinearLayoutManager(context));
    list.setPadding(10, 0, 20, 0);
    final var rows = new RecyclerView.Adapter<RecyclerView.ViewHolder>() {
      @Override
      public int getItemCount()
      {
        return 2;
      }
      @Override
      @NonNull
      public RecyclerView.ViewHolder onCreateViewHolder(@NonNull ViewGroup parent, int type)
      {
        View v = new View(context);
        v.setLayoutParams(new RecyclerView.LayoutParams(ViewGroup.LayoutParams.MATCH_PARENT, 48));
        return new RecyclerView.ViewHolder(v) {};
      }
      @Override
      public void onBindViewHolder(@NonNull RecyclerView.ViewHolder holder, int position)
      {}
    };
    list.setAdapter(rows);
    final var divider = new SectionDividerItemDecoration(context, rows);
    for (int direction : new int[] {View.LAYOUT_DIRECTION_LTR, View.LAYOUT_DIRECTION_RTL})
    {
      list.setLayoutDirection(direction);
      list.measure(View.MeasureSpec.makeMeasureSpec(400, View.MeasureSpec.EXACTLY),
                   View.MeasureSpec.makeMeasureSpec(120, View.MeasureSpec.EXACTLY));
      list.layout(0, 0, 400, 120);
      final Bitmap bitmap = Bitmap.createBitmap(400, 120, Bitmap.Config.ARGB_8888);
      divider.onDraw(new Canvas(bitmap), list, new RecyclerView.State());
      final int left = bitmap.getPixel(11, 48);
      final int right = bitmap.getPixel(378, 48);
      assertNotEquals(0, bitmap.getPixel(200, 48));
      assertEquals(direction == View.LAYOUT_DIRECTION_LTR, left == 0);
      assertEquals(direction == View.LAYOUT_DIRECTION_RTL, right == 0);
      assertEquals(0, bitmap.getPixel(200, 96));
    }
  }
}
