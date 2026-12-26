package app.organicmaps.editor;

import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;

import android.app.Application;
import android.os.Bundle;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import android.widget.EditText;
import android.widget.FrameLayout;
import androidx.appcompat.app.AppCompatActivity;
import androidx.fragment.app.Fragment;
import app.organicmaps.R;
import app.organicmaps.sdk.editor.OpeningHours;
import app.organicmaps.sdk.editor.data.Timetable;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, shadows = AdvancedTimetableFragmentTest.OpeningHoursShadow.class)
public class AdvancedTimetableFragmentTest
{
  @Implements(value = OpeningHours.class, isInAndroidSdk = false)
  public static class OpeningHoursShadow
  {
    @Implementation
    protected static void nativeInit()
    {}

    @Implementation
    protected static Timetable[] nativeTimetablesFromString(String hours)
    {
      return null;
    }

    @Implementation
    protected static boolean nativeIsTimetableStringValid(String hours)
    {
      return "24/7".equals(hours);
    }
  }

  public static class EditorHost extends Fragment
  {
    @Override
    public View onCreateView(LayoutInflater inflater, ViewGroup container, Bundle state)
    {
      final FrameLayout root = new FrameLayout(requireContext());
      root.setId(R.id.fragment_container);
      final View button = new View(requireContext());
      button.setId(R.id.save);
      root.addView(button);
      return root;
    }
  }

  private static View openEditor(AppCompatActivity activity)
  {
    final EditorHost host = new EditorHost();
    activity.getSupportFragmentManager().beginTransaction().add(android.R.id.content, host).commitNow();
    final Bundle args = new Bundle();
    args.putString(TimetableContainerFragment.EXTRA_TIME, "24/7");
    final TimetableContainerFragment container = new TimetableContainerFragment();
    container.setArguments(args);
    host.getChildFragmentManager().beginTransaction().add(R.id.fragment_container, container).commitNow();
    container.getChildFragmentManager().executePendingTransactions();
    return host.requireView();
  }

  @Test
  public void validationOnlyChangesItsOwnSaveButton()
  {
    try (var host = Robolectric.buildActivity(AppCompatActivity.class))
    {
      final AppCompatActivity activity = host.get();
      activity.setTheme(R.style.MwmTheme);
      host.setup();
      final View first = openEditor(activity);
      final View second = openEditor(activity);
      final EditText input = first.findViewById(R.id.et__timetable);
      input.setText("invalid");
      assertFalse(first.findViewById(R.id.save).isEnabled());
      assertTrue(second.findViewById(R.id.save).isEnabled());
      input.setText("24/7");
      assertTrue(first.findViewById(R.id.save).isEnabled());
    }
  }
}
