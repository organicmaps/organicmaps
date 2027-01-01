package app.organicmaps.settings;

import android.content.Context;
import android.content.Intent;
import android.os.Bundle;
import androidx.activity.SystemBarStyle;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.fragment.app.Fragment;
import app.organicmaps.R;
import app.organicmaps.base.BaseToolbarActivity;

public class SettingsActivity extends BaseToolbarActivity
{
  private static final String EXTRA_OPEN_VOICE_INSTRUCTIONS = "open_voice_instructions";

  public static void startForVoiceInstructions(@NonNull Context context)
  {
    final Intent intent = new Intent(context, SettingsActivity.class).putExtra(EXTRA_OPEN_VOICE_INSTRUCTIONS, true);
    context.startActivity(intent);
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

  @Override
  protected Class<? extends Fragment> getFragmentClass()
  {
    return SettingsPrefsFragment.class;
  }

  @Override
  protected void onSafeCreate(@Nullable Bundle savedInstanceState)
  {
    super.onSafeCreate(savedInstanceState);

    if (savedInstanceState == null && getIntent().getBooleanExtra(EXTRA_OPEN_VOICE_INSTRUCTIONS, false))
      stackFragment(VoiceInstructionsSettingsFragment.class, getString(R.string.pref_tts_enable_title), null);
  }
}
