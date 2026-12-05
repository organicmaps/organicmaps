package app.organicmaps.sdk;

import android.app.Activity;
import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.TypedArray;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.util.AttributeSet;
import android.view.MotionEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.core.content.res.ConfigurationHelper;
import app.organicmaps.sdk.display.DisplayType;
import app.organicmaps.sdk.util.Utils;
import app.organicmaps.sdk.util.log.Logger;

/**
 * Surface view displaying the process-wide native map.
 * Wait for {@link OrganicMaps#init} map-loading completion before inflating this view. Bind a
 * {@link MapController} before it is attached to a window so location and rendering callbacks are installed.
 * Touch gestures are forwarded automatically. View and controller operations belong on the main thread.
 */
public class MapView extends SurfaceView
{
  private static final String TAG = MapView.class.getSimpleName();

  private class SurfaceHolderCallback implements SurfaceHolder.Callback
  {
    @Override
    public void surfaceCreated(@NonNull SurfaceHolder holder)
    {
      Logger.d(TAG);
      mMap.onSurfaceCreated(MapView.this.getContext(), holder.getSurface(), holder.getSurfaceFrame(),
                            ConfigurationHelper.getDensityDpi(MapView.this.getResources()));
    }

    @Override
    public void surfaceChanged(@NonNull SurfaceHolder holder, int format, int width, int height)
    {
      Logger.d(TAG);
      mMap.onSurfaceChanged(MapView.this.getContext(), holder.getSurface(), holder.getSurfaceFrame(),
                            holder.isCreating());
    }

    @Override
    public void surfaceDestroyed(@NonNull SurfaceHolder holder)
    {
      Logger.d(TAG);
      mMap.onSurfaceDestroyed(isHostActivityChangingConfigurations());
    }
  }

  @NonNull
  private final Map mMap;

  public MapView(@NonNull Context context)
  {
    this(context, null, 0);
  }

  public MapView(@NonNull Context context, @Nullable AttributeSet attrs)
  {
    this(context, attrs, 0);
  }

  public MapView(@NonNull Context context, @Nullable AttributeSet attrs, int defStyleAttr)
  {
    this(context, attrs, defStyleAttr, R.style.MapView);
  }

  public MapView(@NonNull Context context, @Nullable AttributeSet attrs, int defStyleAttr, int defStyleRes)
  {
    super(context, attrs, defStyleAttr, defStyleRes);

    final TypedArray data =
        context.getTheme().obtainStyledAttributes(attrs, R.styleable.MapView, defStyleAttr, defStyleRes);
    try
    {
      final int displayTypeOrdinal = data.getInt(R.styleable.MapView_display_type, DisplayType.Device.ordinal());
      final DisplayType displayType = DisplayType.values()[displayTypeOrdinal];
      mMap = new Map(displayType);
    }
    finally
    {
      data.recycle();
    }
    getHolder().addCallback(new SurfaceHolderCallback());
    // Keeps the map out of the window's transparent region hint: the hint is updated only on layout,
    // so a view moved over the map without one (a sliding bottom sheet) would stay hidden.
    setWillNotDraw(false);
  }

  /**
   * Draws an Android Studio layout preview; the native engine renders the runtime map on the surface.
   */
  public final void onDraw(@NonNull Canvas canvas)
  {
    super.onDraw(canvas);
    if (isInEditMode())
      drawMapPreview(canvas);
  }

  /**
   * Forwards the view's touch events to the native gesture handler.
   */
  @Override
  @android.annotation.SuppressLint("ClickableViewAccessibility") // Clicks belong to virtual map objects, not gestures.
  public boolean onTouchEvent(@NonNull MotionEvent event)
  {
    int action = event.getActionMasked();
    int pointerIndex = event.getActionIndex();
    switch (action)
    {
    case MotionEvent.ACTION_POINTER_UP -> action = Map.NATIVE_ACTION_UP;
    case MotionEvent.ACTION_UP ->
    {
      action = Map.NATIVE_ACTION_UP;
      pointerIndex = 0;
    }
    case MotionEvent.ACTION_POINTER_DOWN -> action = Map.NATIVE_ACTION_DOWN;
    case MotionEvent.ACTION_DOWN ->
    {
      action = Map.NATIVE_ACTION_DOWN;
      pointerIndex = 0;
    }
    case MotionEvent.ACTION_MOVE ->
    {
      action = Map.NATIVE_ACTION_MOVE;
      pointerIndex = Map.INVALID_POINTER_MASK;
    }
    case MotionEvent.ACTION_CANCEL -> action = Map.NATIVE_ACTION_CANCEL;
    }
    Map.onTouch(action, event, pointerIndex);
    return true;
  }

  @NonNull
  Map getMap()
  {
    return mMap;
  }

  ///  The function is called only in the design mode of Android Studio.
  private void drawMapPreview(@NonNull Canvas canvas)
  {
    final int w = getWidth();
    final int h = getHeight();

    // Background
    final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    paint.setStyle(Paint.Style.FILL);
    if (Utils.isDarkMode(getContext()))
      paint.setColor(Color.rgb(30, 30, 30));
    else
      paint.setColor(Color.rgb(245, 242, 230));
    canvas.drawRect(0, 0, w, h, paint);

    // Grid lines (lat/lon)
    paint.setColor(Color.LTGRAY);
    paint.setStrokeWidth(2f);
    final int step = Math.min(w, h) / 6;
    for (int i = 0; i < Math.max(w, h); i += step)
    {
      if (i < w)
        canvas.drawLine(i, 0, i, h, paint);
      if (i < h)
        canvas.drawLine(0, i, w, i, paint);
    }
  }

  private boolean isHostActivityChangingConfigurations()
  {
    Activity activity = findActivity(getContext());
    return activity != null && activity.isChangingConfigurations();
  }

  private static Activity findActivity(Context context)
  {
    while (context instanceof ContextWrapper)
    {
      if (context instanceof Activity)
      {
        return (Activity) context;
      }
      context = ((ContextWrapper) context).getBaseContext();
    }
    return null;
  }
}
