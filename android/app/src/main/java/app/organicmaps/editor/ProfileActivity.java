package app.organicmaps.editor;

import androidx.activity.SystemBarStyle;
import androidx.annotation.NonNull;
import androidx.fragment.app.Fragment;
import app.organicmaps.base.BaseMwmFragmentActivity;

public class ProfileActivity extends BaseMwmFragmentActivity
{
  public static final String EXTRA_REDIRECT_TO_PROFILE = "redirectToProfile";

  @Override
  protected Class<? extends Fragment> getFragmentClass()
  {
    return ProfileFragment.class;
  }

  @NonNull
  @Override
  protected SystemBarStyle getStatusBarStyle()
  {
    return statusBarStyleForSurfaceToolbar();
  }
}
