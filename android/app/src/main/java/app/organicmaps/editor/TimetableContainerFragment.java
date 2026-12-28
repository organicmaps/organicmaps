package app.organicmaps.editor;

import android.os.Bundle;
import android.text.TextUtils;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.view.WindowManager;
import android.widget.TextView;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.fragment.app.Fragment;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmFragment;
import app.organicmaps.sdk.editor.OpeningHours;
import app.organicmaps.util.UiUtils;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;

public class TimetableContainerFragment extends BaseMwmFragment
{
  public static final String EXTRA_TIME = "Time";

  private TimetableProvider mTimetableProvider;

  @SuppressWarnings("NullableProblems")
  @NonNull
  private TextView mSwitchMode;

  @SuppressWarnings("NullableProblems")
  @NonNull
  private View mBottomBar;

  @Nullable
  @Override
  public View onCreateView(@NonNull LayoutInflater inflater, ViewGroup container, Bundle savedInstanceState)
  {
    return inflater.inflate(R.layout.fragment_timetable, container, false);
  }

  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);

    requireActivity().getWindow().setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_ADJUST_RESIZE);
    mSwitchMode = view.findViewById(R.id.tv__mode_switch);
    mSwitchMode.setOnClickListener(v -> switchMode());
    mBottomBar = view.findViewById(R.id.v__bottom_bar);

    final String time = requireArguments().getString(EXTRA_TIME);
    setMode(canUseSimpleMode(time), time);
  }

  private static boolean canUseSimpleMode(@Nullable String time)
  {
    return TextUtils.isEmpty(time) || OpeningHours.nativeTimetablesFromString(time) != null;
  }

  @Nullable
  public String getTimetable()
  {
    return mTimetableProvider.getTimetables();
  }

  void onTimetableChanged(@Nullable String timetable)
  {
    final boolean canSwitch = canUseSimpleMode(timetable);
    UiUtils.showIf(canSwitch, mSwitchMode, mBottomBar);
  }

  private void switchMode()
  {
    final String time = getTimetable();
    if (time != null && !OpeningHours.nativeIsTimetableStringValid(time))
    {
      new MaterialAlertDialogBuilder(requireActivity(), R.style.MwmTheme_AlertDialog)
          .setMessage(R.string.editor_correct_mistake)
          .setPositiveButton(android.R.string.ok, null)
          .show();
      return;
    }

    setMode(mTimetableProvider instanceof AdvancedTimetableFragment, time);
  }

  private void setMode(boolean simple, @Nullable String timetable)
  {
    mSwitchMode.setText(simple ? R.string.editor_time_advanced : R.string.editor_time_simple);
    // Reusing a removed fragment would restore stale input over the hours passed from the other mode.
    final Fragment fragment = simple ? new SimpleTimetableFragment() : new AdvancedTimetableFragment();
    mTimetableProvider = (TimetableProvider) fragment;
    mTimetableProvider.setTimetables(timetable);
    getChildFragmentManager().beginTransaction().replace(R.id.fragment_container, fragment).commit();
  }
}
