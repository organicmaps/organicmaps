package app.organicmaps.editor;

import static org.junit.Assert.*;
import static org.mockito.Mockito.*;

import android.app.Activity;
import android.app.Application;
import android.content.pm.ApplicationInfo;
import android.graphics.Rect;
import android.os.Build;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.ImageView;
import androidx.appcompat.app.AppCompatActivity;
import androidx.recyclerview.widget.LinearLayoutManager;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.editor.Editor;
import com.google.android.material.textfield.TextInputEditText;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;
import org.robolectric.shadows.ShadowLooper;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = {23, 35}, qualifiers = "en-rUS-mdpi",
        shadows = PhoneEditorAccessibilityTest.Validation.class)
public class PhoneEditorAccessibilityTest
{
  private Activity activity;
  private PhoneListAdapter adapter;
  private PhoneListAdapter.ViewHolder holder;

  @Before
  public void setup()
  {
    var controller = Robolectric.buildActivity(AppCompatActivity.class);
    activity = controller.get();
    activity.setTheme(R.style.MwmTheme);
    controller.setup();
    activity.getApplicationInfo().flags |= ApplicationInfo.FLAG_SUPPORTS_RTL;
    adapter = new PhoneListAdapter("+12025550100;+12025550101");
    holder = spy(adapter.onCreateViewHolder(new FrameLayout(activity), 0));
    doReturn(0).when(holder).getBindingAdapterPosition();
    adapter.onBindViewHolder(holder, 0);
  }

  @Test
  public void labelsFollowEditsRecyclingAndEmptyRows()
  {
    View deletion = holder.itemView.findViewById(R.id.delete_icon);
    TextInputEditText input = holder.itemView.findViewById(R.id.input);
    assertTrue(deletion.getContentDescription().toString().contains("+12025550100"));
    input.setText("+12025550102");
    assertTrue(deletion.getContentDescription().toString().contains("+12025550102"));
    doReturn(1).when(holder).getBindingAdapterPosition();
    adapter.onBindViewHolder(holder, 1);
    assertTrue(deletion.getContentDescription().toString().contains("+12025550101"));
    assertFalse(deletion.getContentDescription().toString().contains("+12025550102"));
    input.setText("");
    assertFalse(deletion.getContentDescription().toString().contains("+12025550101"));
    assertEquals(activity.getString(R.string.editor_delete_empty_phone), deletion.getContentDescription());
    doReturn(2).when(holder).getBindingAdapterPosition();
    adapter.onBindViewHolder(holder, 2);
    assertEquals(View.INVISIBLE, deletion.getVisibility());
  }

  @Test
  public void expandedTargetPreservesIconAndDoesNotOverlapInput()
  {
    checkExpandedTarget(false);
  }

  @Test
  public void expandedTargetAlsoAvoidsTheInputInRtl()
  {
    checkExpandedTarget(true);
  }

  private void checkExpandedTarget(boolean rtl)
  {
    RecyclerView list = new RecyclerView(activity);
    list.setLayoutDirection(rtl ? View.LAYOUT_DIRECTION_RTL : View.LAYOUT_DIRECTION_LTR);
    list.setLayoutManager(new LinearLayoutManager(activity));
    list.setItemAnimator(null);
    list.setAdapter(adapter);
    activity.setContentView(list);
    list.measure(View.MeasureSpec.makeMeasureSpec(400, View.MeasureSpec.EXACTLY),
                 View.MeasureSpec.makeMeasureSpec(200, View.MeasureSpec.EXACTLY));
    list.layout(0, 0, 400, 200);
    ViewGroup row = (ViewGroup) list.findViewHolderForAdapterPosition(0).itemView;
    ImageView icon = row.findViewById(R.id.delete_icon);
    assertEquals(24, icon.getWidth());
    assertEquals(24, icon.getHeight());
    assertNotNull(row.getTouchDelegate());
    if (Build.VERSION.SDK_INT >= 29)
    {
      var info = row.getTouchDelegate().getTouchDelegateInfo();
      Rect bounds = info.getRegionAt(0).getBounds();
      assertEquals(48, bounds.width());
      assertEquals(48, bounds.height());
      if (rtl)
        assertTrue(bounds.right <= row.findViewById(R.id.phone_input).getLeft());
      else
        assertTrue(bounds.left >= row.findViewById(R.id.phone_input).getRight());
    }
    float touchX = rtl ? 2 : 398;
    MotionEvent down = MotionEvent.obtain(0, 0, MotionEvent.ACTION_DOWN, touchX, 28, 0);
    MotionEvent up = MotionEvent.obtain(0, 10, MotionEvent.ACTION_UP, touchX, 28, 0);
    assertTrue(row.dispatchTouchEvent(down));
    assertTrue(row.dispatchTouchEvent(up));
    ShadowLooper.idleMainLooper();
    down.recycle();
    up.recycle();
    assertEquals("+12025550101", adapter.getPhoneList());
  }

  @Implements(Editor.class)
  public static class Validation
  {
    @Implementation
    protected static void __staticInitializer__()
    {}

    @Implementation
    public static boolean nativeIsPhoneValid(String phone)
    {
      return true;
    }
  }
}
