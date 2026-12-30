package app.organicmaps.help;

import androidx.activity.SystemBarStyle;
import androidx.annotation.NonNull;
import androidx.fragment.app.Fragment;
import app.organicmaps.R;
import app.organicmaps.base.BaseToolbarActivity;

public class HelpActivity extends BaseToolbarActivity
{
  @Override
  protected Class<? extends Fragment> getFragmentClass()
  {
    return HelpFragment.class;
  }

  @Override
  protected int getContentLayoutResId()
  {
    return R.layout.activity_settings;
  }

  @NonNull
  @Override
  protected SystemBarStyle getStatusBarStyle()
  {
    return statusBarStyleForSurfaceToolbar();
  }
}
