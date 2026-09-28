package app.organicmaps.editor;

import android.os.Bundle;
import android.view.View;
import android.widget.FrameLayout;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.fragment.app.Fragment;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmRecyclerFragment;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.editor.data.Language;
import app.organicmaps.settings.SettingsCardDecoration;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.List;
import java.util.Set;

public class LanguagesFragment extends BaseMwmRecyclerFragment<LanguagesAdapter>
{
  final static String EXISTING_LOCALIZED_NAMES = "ExistingLocalizedNames";

  public interface Listener
  {
    void onLanguageSelected(Language language);
  }

  private Listener mListener;

  @NonNull
  @Override
  protected LanguagesAdapter createAdapter()
  {
    final Language[] languages = Editor.nativeGetSupportedLanguages(false);
    final Bundle args = getArguments();
    if (args == null)
      return new LanguagesAdapter(this, languages);

    final Set<String> existing = new HashSet<>(args.getStringArrayList(EXISTING_LOCALIZED_NAMES));
    final List<Language> available = new ArrayList<>();
    for (Language language : languages)
      if (!existing.contains(language.code))
        available.add(language);
    return new LanguagesAdapter(this, available.toArray(new Language[available.size()]));
  }

  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);
    // The settings host this screen on their own, under a toolbar which draws its own shadow on scroll.
    if (getParentFragment() == null)
      ((FrameLayout) view).setForeground(null);
    getRecyclerView().setBackgroundResource(R.color.bg_window);
    getRecyclerView().addItemDecoration(new SettingsCardDecoration(requireContext()));
  }

  public void setListener(Listener listener)
  {
    this.mListener = listener;
  }

  protected void onLanguageSelected(Language language)
  {
    Fragment parent = getParentFragment();
    if (parent instanceof Listener)
      ((Listener) parent).onLanguageSelected(language);
    if (mListener != null)
      mListener.onLanguageSelected(language);
  }
}
