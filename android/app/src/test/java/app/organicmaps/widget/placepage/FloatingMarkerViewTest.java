package app.organicmaps.widget.placepage;

import static org.junit.Assert.assertTrue;

import android.app.Application;
import android.content.res.Configuration;
import android.view.ContextThemeWrapper;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.TextView;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.util.Distance;
import app.organicmaps.sdk.util.StringUtils;
import com.github.mikephil.charting.components.YAxis;
import com.github.mikephil.charting.data.Entry;
import com.github.mikephil.charting.data.LineData;
import com.github.mikephil.charting.data.LineDataSet;
import com.github.mikephil.charting.highlight.Highlight;
import com.github.mikephil.charting.utils.MPPointD;
import com.github.mikephil.charting.utils.MPPointF;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.GraphicsMode;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34,
        shadows = {FloatingMarkerViewTest.AltitudeFormatting.class, FloatingMarkerViewTest.DistanceFormatting.class})
@GraphicsMode(GraphicsMode.Mode.NATIVE)
public class FloatingMarkerViewTest
{
  @Test
  public void distanceAndAltitudeStayInsideTheChartAtLargeFontSizes()
  {
    final Application app = RuntimeEnvironment.getApplication();
    for (float scale : new float[] {1f, 1.3f, 2f})
    {
      final Configuration config = new Configuration(app.getResources().getConfiguration());
      config.fontScale = scale;
      final var context = new ContextThemeWrapper(app.createConfigurationContext(config), R.style.MwmTheme);
      final View profile = LayoutInflater.from(context).inflate(R.layout.elevation_profile, null);
      final ElevationProfileChart chart = profile.findViewById(R.id.elevation_profile_chart);
      ElevationChartUtils.setupTrackChart(chart, context);
      final Entry peak = new Entry(500, 45);
      final var bounds = ElevationChartUtils.computeYAxisBounds(0, peak.getY(), 50);
      chart.getAxisLeft().setAxisMinimum(bounds.lower());
      chart.getAxisLeft().setAxisMaximum(bounds.upper());
      chart.setData(new LineData(new LineDataSet(List.of(new Entry(0, 0), peak, new Entry(1000, 0)), "profile")));
      final int width = Math.round(320 * context.getResources().getDisplayMetrics().density);
      final int height = context.getResources().getDimensionPixelSize(R.dimen.elevation_profile_content_height);
      profile.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                      View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
      profile.layout(0, 0, width, height);

      final FloatingMarkerView marker = profile.findViewById(R.id.floating_marker);
      marker.setChartView(chart);
      marker.refreshContent(peak, new Highlight(peak.getX(), peak.getY(), 0));

      final TextView distance = marker.findViewById(R.id.distance_value);
      final TextView altitude = marker.findViewById(R.id.altitude);
      for (TextView text : new TextView[] {distance, altitude})
        assertTrue("Font scale " + scale + ", " + text.getText() + ", height " + text.getHeight() + ", required "
                       + text.getLayout().getHeight(),
                   text.getHeight() >= text.getLayout().getHeight());

      final MPPointD point =
          chart.getTransformer(YAxis.AxisDependency.LEFT).getPixelForValues(peak.getX(), peak.getY());
      final float peakY = (float) point.y;
      MPPointD.recycleInstance(point);
      final View labels = marker.findViewById(R.id.floating_text_container);
      for (float y : new float[] {peakY, chart.getHeight() - peakY, chart.getHeight() / 2f})
      {
        final MPPointF offset = marker.getOffsetForDrawingAtPoint(width / 2f, y);
        final float top = y + offset.y + labels.getY();
        assertTrue("Font scale " + scale + ", label top " + top, top >= 0);
        assertTrue("Font scale " + scale + ", label bottom " + (top + labels.getHeight()),
                   top + labels.getHeight() <= chart.getHeight());
      }
    }
  }

  @Implements(Framework.class)
  public static class AltitudeFormatting
  {
    @Implementation
    protected static String nativeFormatAltitude(double altitude)
    {
      return (int) altitude + " m";
    }
  }

  @Implements(StringUtils.class)
  public static class DistanceFormatting
  {
    @Implementation
    protected static Distance nativeFormatDistance(double distance)
    {
      return new Distance(distance, Integer.toString((int) distance), (byte) 0);
    }
  }
}
