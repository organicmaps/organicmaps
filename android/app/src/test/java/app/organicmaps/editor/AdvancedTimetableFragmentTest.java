package app.organicmaps.editor;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.Mockito.mockStatic;

import android.app.Application;
import android.view.View;
import android.widget.EditText;
import androidx.appcompat.app.AppCompatActivity;
import androidx.fragment.app.FragmentManager;
import app.organicmaps.R;
import app.organicmaps.sdk.bookmarks.data.Metadata;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.editor.OpeningHours;
import app.organicmaps.sdk.editor.data.HoursMinutes;
import app.organicmaps.sdk.editor.data.LocalizedName;
import app.organicmaps.sdk.editor.data.LocalizedStreet;
import app.organicmaps.sdk.editor.data.NamesDataSource;
import app.organicmaps.sdk.editor.data.Timespan;
import app.organicmaps.sdk.editor.data.Timetable;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.MockedStatic;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class,
        shadows = {AdvancedTimetableFragmentTest.OpeningHoursShadow.class,
                   AdvancedTimetableFragmentTest.EditorShadow.class})
public class AdvancedTimetableFragmentTest
{
  private static final String HOURS = "Mo-Fr sunrise-sunset";
  private static final String DRAFT = "Mo-Sa sunrise-sunset";

  @Implements(value = Editor.class, isInAndroidSdk = false)
  public static class EditorShadow
  {
    @Implementation
    protected static void nativeInit()
    {}
  }

  @Implements(value = OpeningHours.class, isInAndroidSdk = false)
  public static class OpeningHoursShadow
  {
    @Implementation
    protected static void nativeInit()
    {}

    @Implementation
    protected static Timetable[] nativeTimetablesFromString(String hours)
    {
      return hours.startsWith("09:") ? nativeGetDefaultTimetables() : null;
    }

    @Implementation
    protected static Timetable[] nativeGetDefaultTimetables()
    {
      final Timespan hours = new Timespan(new HoursMinutes(9, 0, true), new HoursMinutes(17, 0, true));
      return new Timetable[] {new Timetable(hours, new Timespan[0], false, new int[] {1, 2, 3, 4, 5, 6, 7})};
    }

    @Implementation
    protected static Timetable nativeGetComplementTimetable(Timetable[] times)
    {
      return new Timetable(times[0].workingTimespan, new Timespan[0], false, new int[0]);
    }

    @Implementation
    protected static Timetable nativeSetOpeningTime(Timetable before, Timespan hours)
    {
      return new Timetable(hours, before.closedTimespans, false, before.weekdays);
    }

    @Implementation
    protected static String nativeTimetablesToString(Timetable[] times)
    {
      return times[0].workingTimespan.toString();
    }

    @Implementation
    protected static boolean nativeIsTimetableStringValid(String hours)
    {
      return hours.isEmpty() || HOURS.equals(hours) || DRAFT.equals(hours) || hours.startsWith("09:");
    }
  }

  private static EditorHostFragment openEditor(AppCompatActivity activity, MockedStatic<Editor> editor, String hours)
  {
    editor.when(Editor::nativeGetNamesDataSource).thenReturn(new NamesDataSource(new LocalizedName[0], 0));
    editor.when(Editor::nativeGetEditableProperties)
        .thenReturn(new int[] {Metadata.MetadataType.FMD_OPEN_HOURS.toInt()});
    editor.when(Editor::nativeGetStreet).thenReturn(new LocalizedStreet("", ""));
    editor.when(Editor::nativeGetOpeningHours).thenReturn(hours);

    final EditorHostFragment fragment = new EditorHostFragment();
    activity.getSupportFragmentManager().beginTransaction().add(android.R.id.content, fragment).commitNow();
    fragment.getChildFragmentManager().executePendingTransactions();
    return fragment;
  }

  private static FragmentManager editTimetable(EditorHostFragment fragment)
  {
    fragment.requireView().findViewById(R.id.opening_hours).performClick();
    final var children = fragment.getChildFragmentManager();
    children.executePendingTransactions();
    final var modes = children.findFragmentById(R.id.fragment_container).getChildFragmentManager();
    modes.executePendingTransactions();
    return modes;
  }

  @Test
  public void draftSurvivesResumeAndModeChangesUntilBack()
  {
    try (var host = Robolectric.buildActivity(AppCompatActivity.class).setup(); var editor = mockStatic(Editor.class))
    {
      final AppCompatActivity activity = host.get();
      final EditorHostFragment fragment = openEditor(activity, editor, HOURS);
      final var modes = editTimetable(fragment);
      final EditText input = activity.findViewById(R.id.et__timetable);
      final View save = activity.findViewById(R.id.save);
      assertEquals(HOURS, input.getText().toString());
      input.setText(DRAFT);
      host.pause().stop().restart().start().resume();
      assertEquals(DRAFT, input.getText().toString());
      assertTrue(save.isEnabled());

      input.setText("09:00-17:00");
      final View toggle = activity.findViewById(R.id.tv__mode_switch);
      toggle.performClick();
      modes.executePendingTransactions();
      final var simple = (SimpleTimetableFragment) modes.findFragmentById(R.id.fragment_container);
      simple.onHoursMinutesPicked(new HoursMinutes(9, 0, true), new HoursMinutes(18, 0, true), 0);
      toggle.performClick();
      modes.executePendingTransactions();
      final EditText updated = activity.findViewById(R.id.et__timetable);
      assertEquals("09:00-18:00", updated.getText().toString());

      updated.setText("invalid");
      assertFalse(save.isEnabled());
      fragment.onBackPressed();
      fragment.getChildFragmentManager().executePendingTransactions();
      assertTrue(save.isEnabled());
    }
  }

  @Test
  public void clearingHoursRemovesTheOpeningHoursTag()
  {
    try (var host = Robolectric.buildActivity(AppCompatActivity.class).setup(); var editor = mockStatic(Editor.class))
    {
      final var activity = host.get();
      final var fragment = openEditor(activity, editor, HOURS);
      editTimetable(fragment);
      ((EditText) activity.findViewById(R.id.et__timetable)).getText().clear();
      final View save = activity.findViewById(R.id.save);
      assertTrue(save.isEnabled());
      save.performClick();
      fragment.getChildFragmentManager().executePendingTransactions();
      editor.verify(() -> Editor.nativeSetOpeningHours(""));
    }
  }

  @Test
  public void invalidAdvancedDraftDoesNotDisableSaveOnTheRecreatedForm()
  {
    try (var host = Robolectric.buildActivity(AppCompatActivity.class).setup(); var editor = mockStatic(Editor.class))
    {
      final var activity = host.get();
      final var modes = editTimetable(openEditor(activity, editor, "09:00-17:00"));
      activity.findViewById(R.id.tv__mode_switch).performClick();
      modes.executePendingTransactions();
      ((EditText) activity.findViewById(R.id.et__timetable)).setText("invalid");
      assertFalse(activity.findViewById(R.id.save).isEnabled());

      host.recreate();

      assertTrue(host.get().findViewById(R.id.opening_hours).isShown());
      assertTrue(host.get().findViewById(R.id.save).isEnabled());
    }
  }
}
