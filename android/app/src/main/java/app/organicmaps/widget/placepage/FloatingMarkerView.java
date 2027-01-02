
package app.organicmaps.widget.placepage;

import android.annotation.SuppressLint;
import android.content.Context;
import android.graphics.Canvas;
import android.util.AttributeSet;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.RelativeLayout;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import app.organicmaps.R;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.util.StringUtils;
import com.github.mikephil.charting.charts.LineChart;
import com.github.mikephil.charting.components.IMarker;
import com.github.mikephil.charting.data.Entry;
import com.github.mikephil.charting.highlight.Highlight;
import com.github.mikephil.charting.utils.MPPointF;

@SuppressLint("ViewConstructor")
public class FloatingMarkerView extends RelativeLayout implements IMarker
{
  @Nullable
  private LineChart mChart;
  private static final int TRIANGLE_ROTATION_ANGLE = 180;
  @SuppressWarnings("NullableProblems")
  @NonNull
  private View mImage;
  @SuppressWarnings("NullableProblems")
  @NonNull
  private View mInfoFloatingContainer;
  @SuppressWarnings("NullableProblems")
  @NonNull
  private TextView mAltitudeView;
  @SuppressWarnings("NullableProblems")
  @NonNull
  private TextView mDistanceValueView;
  @SuppressWarnings("NullableProblems")
  @NonNull
  private View mFloatingTriangle;
  @SuppressWarnings("NullableProblems")
  @NonNull
  private View mTextContentContainer;

  public FloatingMarkerView(@NonNull Context context)
  {
    super(context);
    LayoutInflater.from(getContext()).inflate(R.layout.floating_marker_view, this, true);
  }

  public FloatingMarkerView(Context context, AttributeSet attrs)
  {
    super(context, attrs);
    LayoutInflater.from(getContext()).inflate(R.layout.floating_marker_view, this, true);
  }

  public FloatingMarkerView(Context context, AttributeSet attrs, int defStyleAttr)
  {
    super(context, attrs, defStyleAttr);
    LayoutInflater.from(getContext()).inflate(R.layout.floating_marker_view, this, true);
  }

  public FloatingMarkerView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes)
  {
    super(context, attrs, defStyleAttr, defStyleRes);
    LayoutInflater.from(getContext()).inflate(R.layout.floating_marker_view, this, true);
  }

  public void setChartView(@NonNull LineChart chart)
  {
    mChart = chart;
  }

  @Nullable
  public LineChart getChartView()
  {
    return mChart;
  }

  @Override
  protected void onFinishInflate()
  {
    super.onFinishInflate();
    mInfoFloatingContainer = findViewById(R.id.info_floating_container);
    mTextContentContainer = findViewById(R.id.floating_text_container);
    mFloatingTriangle = findViewById(R.id.floating_triangle);
    mImage = findViewById(R.id.image);
    mAltitudeView = findViewById(R.id.altitude);
    mDistanceValueView = findViewById(R.id.distance_value);
    // The chart's pixel space is left-to-right in any locale, so the marker's own frame must not be
    // mirrored. Only the value box follows the locale, to keep its reading order natural.
    setLayoutDirection(LAYOUT_DIRECTION_LTR);
    mTextContentContainer.setLayoutDirection(LAYOUT_DIRECTION_LOCALE);
  }

  @Override
  public void refreshContent(Entry e, Highlight highlight)
  {
    // The highlight carries the interpolated distance and altitude.
    mDistanceValueView.setText(
        StringUtils.nativeFormatDistance(highlight.getX()).toString(mDistanceValueView.getContext()));
    mAltitudeView.setText(Framework.nativeFormatAltitude(highlight.getY()));

    // Leave room for the label on either side of the centered point.
    final int unconstrained = MeasureSpec.makeMeasureSpec(0, MeasureSpec.UNSPECIFIED);
    mTextContentContainer.measure(unconstrained, unconstrained);
    measure(unconstrained,
            MeasureSpec.makeMeasureSpec(2 * mTextContentContainer.getMeasuredHeight(), MeasureSpec.EXACTLY));
    layout(0, 0, getMeasuredWidth(), getMeasuredHeight());
  }

  @Override
  public MPPointF getOffset()
  {
    // The marker can lie on either side of the point.
    return new MPPointF(-(mImage.getLeft() + mImage.getWidth() / 2f), -getHeight() / 2f);
  }

  @Override
  public MPPointF getOffsetForDrawingAtPoint(float posX, float posY)
  {
    final MPPointF offset = getOffset();
    if (mChart == null)
      return offset;

    // Keep the point on the curve and move only the labels inside the chart.
    final int height = mTextContentContainer.getHeight();
    final float top = Math.max(0f, Math.min(posY - height / 2f, mChart.getHeight() - height));
    mTextContentContainer.setY(top - posY - offset.y);
    return offset;
  }

  private boolean isInvertedOrder(@NonNull Highlight highlight)
  {
    float x = highlight.getX();
    float halfImg = Math.abs(mImage.getWidth()) / 2f;
    int wholeText = Math.abs(mInfoFloatingContainer.getWidth());
    float factor = calcHorizontalFactor();
    return x + (halfImg + wholeText) * factor >= getChartView().getXChartMax();
  }

  private float calcHorizontalFactor()
  {
    float width = getChartView().getContentRect().width();
    if (width == 0)
      return 0f;
    float delta = getChartView().getXChartMax() - getChartView().getXChartMin();
    return delta / width;
  }

  public void updateHorizontalOffset(@NonNull Highlight highlight)
  {
    if (mChart == null)
      return;

    LayoutParams textParams = (LayoutParams) mInfoFloatingContainer.getLayoutParams();
    LayoutParams imgParams = (LayoutParams) mImage.getLayoutParams();

    boolean isInvertedOrder = isInvertedOrder(highlight);
    int anchorId = isInvertedOrder ? mInfoFloatingContainer.getId() : mImage.getId();
    LayoutParams toBecomeAnchor = isInvertedOrder ? textParams : imgParams;
    LayoutParams toBecomeDependent = isInvertedOrder ? imgParams : textParams;

    toBecomeAnchor.removeRule(RelativeLayout.END_OF);
    toBecomeAnchor.removeRule(RelativeLayout.RIGHT_OF);
    toBecomeDependent.addRule(RelativeLayout.END_OF, anchorId);

    mFloatingTriangle.setRotation(isInvertedOrder ? 0 : TRIANGLE_ROTATION_ANGLE);
    mInfoFloatingContainer.setLayoutParams(textParams);
    mImage.setLayoutParams(imgParams);

    LayoutParams triangleParams = (LayoutParams) mFloatingTriangle.getLayoutParams();
    LayoutParams textContentParams = (LayoutParams) mTextContentContainer.getLayoutParams();

    toBecomeAnchor = isInvertedOrder ? textContentParams : triangleParams;
    toBecomeDependent = isInvertedOrder ? triangleParams : textContentParams;
    anchorId = isInvertedOrder ? mTextContentContainer.getId() : mFloatingTriangle.getId();

    toBecomeAnchor.removeRule(RelativeLayout.END_OF);
    toBecomeAnchor.removeRule(RelativeLayout.RIGHT_OF);
    toBecomeDependent.addRule(END_OF, anchorId);

    mFloatingTriangle.setLayoutParams(triangleParams);
    mTextContentContainer.setLayoutParams(textContentParams);
  }

  @Override
  public void draw(Canvas canvas, float posX, float posY)
  {
    MPPointF offset = getOffsetForDrawingAtPoint(posX, posY);

    int saveId = canvas.save();
    // translate to the correct position and draw
    canvas.translate(posX + offset.x, posY + offset.y);
    draw(canvas);
    canvas.restoreToCount(saveId);
  }
}
