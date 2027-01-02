package app.organicmaps.editor;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;

import android.app.Application;
import android.os.Bundle;
import android.view.ContextThemeWrapper;
import android.widget.FrameLayout;
import app.organicmaps.R;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.editor.data.Language;
import java.util.ArrayList;
import java.util.List;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34, qualifiers = "en-rUS",
        shadows = LanguagesFragmentTest.EditorShadow.class)
public class LanguagesFragmentTest
{
  @Implements(value = Editor.class, isInAndroidSdk = false)
  public static class EditorShadow
  {
    @Implementation
    protected static void nativeInit()
    {}

    @Implementation
    protected static Language[] nativeGetSupportedLanguages(boolean includeServiceLangs)
    {
      assertFalse(includeServiceLangs);
      // Use Czech order so sorting again with the test device's English locale would change it.
      return new Language[] {new Language("cy", "Cymraeg"), new Language("cs", "Čeština"), new Language("da", "Dansk")};
    }
  }

  @Test
  public void preservesCoreOrderAndSkipsExistingNamesInTheEditor()
  {
    final LanguagesFragment fragment = new LanguagesFragment();
    assertEquals(List.of("Cymraeg", "Čeština", "Dansk"), names(fragment.createAdapter()));

    final Bundle args = new Bundle();
    args.putStringArrayList(LanguagesFragment.EXISTING_LOCALIZED_NAMES, new ArrayList<>(List.of("da")));
    fragment.setArguments(args);
    assertEquals(List.of("Cymraeg", "Čeština"), names(fragment.createAdapter()));
  }

  private static List<String> names(LanguagesAdapter adapter)
  {
    final var context = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
    final var holder = adapter.onCreateViewHolder(new FrameLayout(context), 0);
    final List<String> names = new ArrayList<>();
    for (int i = 0; i < adapter.getItemCount(); ++i)
    {
      adapter.onBindViewHolder(holder, i);
      names.add(holder.name.getText().toString());
    }
    return names;
  }
}
