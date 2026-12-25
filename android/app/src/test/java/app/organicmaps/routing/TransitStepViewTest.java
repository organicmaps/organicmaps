package app.organicmaps.routing;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertNotEquals;
import static org.junit.Assert.assertTrue;

import android.app.Application;
import android.content.Context;
import android.graphics.Color;
import android.view.ContextThemeWrapper;
import android.view.LayoutInflater;
import android.view.View;
import android.view.View.MeasureSpec;
import android.view.ViewGroup;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.routing.TransitStepInfo;
import app.organicmaps.sdk.routing.TransitStepType;
import app.organicmaps.widget.recycler.MultilineLayoutManager;
import java.lang.reflect.Constructor;
import java.util.List;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.util.ReflectionHelpers;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class)
public class TransitStepViewTest
{
  private Context mContext;

  @Before
  public void setUp()
  {
    mContext = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
  }

  @Test
  public void squeezeToWithNullTextDoesNotCrash() throws ReflectiveOperationException
  {
    final TransitStepView view =
        (TransitStepView) LayoutInflater.from(mContext).inflate(R.layout.routing_transit_step_view, null);
    view.setTransitStepInfo(step(TransitStepType.PEDESTRIAN, null));
    view.measure(MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED),
                 MeasureSpec.makeMeasureSpec(48, MeasureSpec.EXACTLY));

    view.squeezeTo(100);
    view.forceLayout();
    view.measure(MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED),
                 MeasureSpec.makeMeasureSpec(48, MeasureSpec.EXACTLY));
  }

  @Test
  public void squeezeToPreservesOriginalTextWhenMeasuredWider() throws ReflectiveOperationException
  {
    final String routeNumber = "SuperLongExpressLine12345";
    final TransitStepView view =
        (TransitStepView) LayoutInflater.from(mContext).inflate(R.layout.routing_transit_step_view, null);
    view.setTransitStepInfo(step(TransitStepType.SUBWAY, routeNumber));
    measureUnbounded(view);
    final int fullWidth = view.getMeasuredWidth();
    assertEquals(routeNumber, ReflectionHelpers.getField(view, "mDrawnText"));

    final int squeezedWidth = fullWidth / 2;
    view.squeezeTo(squeezedWidth);
    view.forceLayout();
    measureUnbounded(view);
    assertEquals(routeNumber, ReflectionHelpers.getField(view, "mText"));
    assertNotEquals(routeNumber, ReflectionHelpers.getField(view, "mDrawnText"));
    assertTrue(view.getMeasuredWidth() <= squeezedWidth);

    view.squeezeTo(fullWidth + 100);
    view.forceLayout();
    measureUnbounded(view);
    assertEquals(routeNumber, ReflectionHelpers.getField(view, "mDrawnText"));
    assertEquals(fullWidth, view.getMeasuredWidth());
  }

  @Test
  public void multilineLayoutManagerSqueezesUsingRemainingWidthNotDecoratedRight()
  {
    final int containerWidth = 400;
    final int minAcceptable = 80;
    final RecyclerView recycler = new RecyclerView(mContext);
    recycler.setLayoutManager(new MultilineLayoutManager(View.LAYOUT_DIRECTION_LTR));
    final RecordingSqueezableView first = new RecordingSqueezableView(mContext, 200, minAcceptable);
    final RecordingSqueezableView second = new RecordingSqueezableView(mContext, 300, minAcceptable);
    // Simulate a recycled view whose previous layout left a large right coordinate.
    second.layout(100, 0, 350, 48);
    final List<View> views = List.of(first, second);
    recycler.setAdapter(new RecyclerView.Adapter<RecyclerView.ViewHolder>() {
      @NonNull
      @Override
      public RecyclerView.ViewHolder onCreateViewHolder(@NonNull ViewGroup parent, int viewType)
      {
        return new RecyclerView.ViewHolder(views.get(viewType)) {};
      }

      @Override
      public int getItemViewType(int position)
      {
        return position;
      }

      @Override
      public void onBindViewHolder(@NonNull RecyclerView.ViewHolder holder, int position)
      {}

      @Override
      public int getItemCount()
      {
        return views.size();
      }
    });

    recycler.measure(MeasureSpec.makeMeasureSpec(containerWidth, MeasureSpec.EXACTLY),
                     MeasureSpec.makeMeasureSpec(200, MeasureSpec.AT_MOST));
    recycler.layout(0, 0, containerWidth, 200);

    // Remaining width after the first 200px child is 200px regardless of stale decoratedRight=350.
    assertEquals(200, second.mLastSqueezedWidth);
  }

  private static void measureUnbounded(@NonNull View view)
  {
    view.measure(MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED),
                 MeasureSpec.makeMeasureSpec(48, MeasureSpec.EXACTLY));
  }

  private static TransitStepInfo step(@NonNull TransitStepType type, @Nullable String number)
      throws ReflectiveOperationException
  {
    final Constructor<TransitStepInfo> ctor = TransitStepInfo.class.getDeclaredConstructor(
        int.class, String.class, String.class, int.class, String.class, int.class, int.class, String.class,
        String.class, int.class, String[].class, String.class);
    ctor.setAccessible(true);
    return ctor.newInstance(type.ordinal(), null, null, Color.BLUE, number, 0, 0, null, null, 0, null, number);
  }

  private static class RecordingSqueezableView extends View implements MultilineLayoutManager.SqueezingInterface
  {
    private int mDesiredWidth;
    private final int mMinAcceptable;
    int mLastSqueezedWidth = -1;

    RecordingSqueezableView(Context context, int desiredWidth, int minAcceptable)
    {
      super(context);
      mDesiredWidth = desiredWidth;
      mMinAcceptable = minAcceptable;
    }

    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec)
    {
      setMeasuredDimension(mDesiredWidth, 48);
    }

    @Override
    public void squeezeTo(int width)
    {
      mLastSqueezedWidth = width;
      mDesiredWidth = Math.min(mDesiredWidth, width);
    }

    @Override
    public int getMinimumAcceptableSize()
    {
      return mMinAcceptable;
    }
  }
}
