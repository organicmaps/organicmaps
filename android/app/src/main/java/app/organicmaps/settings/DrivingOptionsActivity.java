package app.organicmaps.settings;

import android.app.Activity;
import android.content.Intent;
import androidx.activity.SystemBarStyle;
import androidx.annotation.NonNull;
import androidx.fragment.app.Fragment;
import app.organicmaps.base.BaseMwmFragmentActivity;

public class DrivingOptionsActivity extends BaseMwmFragmentActivity
{
  @Override
  protected Class<? extends Fragment> getFragmentClass()
  {
    return DrivingOptionsFragment.class;
  }

  @NonNull
  @Override
  protected SystemBarStyle getStatusBarStyle()
  {
    return statusBarStyleForSurfaceToolbar();
  }

  public static void start(@NonNull Activity activity)
  {
    activity.startActivity(new Intent(activity, DrivingOptionsActivity.class));
  }
}
