package app.organicmaps.editor;

import android.content.Intent;
import android.os.Bundle;
import android.text.TextUtils;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;
import androidx.annotation.CallSuper;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.StringRes;
import androidx.core.view.ViewCompat;
import androidx.fragment.app.Fragment;
import androidx.fragment.app.FragmentManager;
import app.organicmaps.MwmApplication;
import app.organicmaps.R;
import app.organicmaps.base.BaseMwmToolbarFragment;
import app.organicmaps.sdk.bookmarks.data.Metadata;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.editor.OsmOAuth;
import app.organicmaps.sdk.editor.data.Language;
import app.organicmaps.sdk.editor.data.LocalizedName;
import app.organicmaps.sdk.editor.data.LocalizedStreet;
import app.organicmaps.sdk.editor.data.NamesDataSource;
import app.organicmaps.util.UiUtils;
import app.organicmaps.util.Utils;
import app.organicmaps.util.WindowInsetUtils.PaddingInsetsListener;
import app.organicmaps.widget.SearchToolbarController;
import app.organicmaps.widget.ToolbarController;
import com.google.android.material.dialog.MaterialAlertDialogBuilder;
import java.util.ArrayList;
import java.util.List;

public class EditorHostFragment
    extends BaseMwmToolbarFragment implements View.OnClickListener, LanguagesFragment.Listener
{
  private boolean mIsNewObject;
  @Nullable
  private View mToolbarInnerLayout;
  @Nullable
  private View mSave;

  enum Mode
  {
    MAP_OBJECT(EditorFragment.class),
    OPENING_HOURS(TimetableContainerFragment.class),
    STREET(StreetFragment.class),
    CUISINE(CuisineFragment.class),
    LANGUAGE(LanguagesFragment.class),
    SELF_SERVICE(SelfServiceFragment.class);

    private final String mFragmentTag;

    Mode(Class<? extends Fragment> fragmentClass)
    {
      mFragmentTag = fragmentClass.getName();
    }
  }

  private Mode mMode;

  /**
   * A list of localized names added by a user and those that were in metadata.
   */
  private final List<LocalizedName> mNames = new ArrayList<>();
  /**
   * Count of names which should always be shown.
   */
  private int mMandatoryNamesCount = 0;
  @Nullable
  private Fragment.SavedState mEditorState;

  static final String NOOB_ALERT_SHOWN = "Alert_for_noob_was_shown";
  private static final String STATE_NAME_LANGS = "NameLangs";
  private static final String STATE_NAMES = "Names";
  private static final String STATE_MANDATORY_NAMES_COUNT = "MandatoryNamesCount";
  private static final String STATE_EDITOR = "Editor";

  /**
   *   Used in MultilanguageAdapter to show, select and remove items.
   */
  List<LocalizedName> getNames()
  {
    return mNames;
  }

  public LocalizedName[] getNamesAsArray()
  {
    return mNames.toArray(new LocalizedName[mNames.size()]);
  }

  void setNames(LocalizedName[] names)
  {
    mNames.clear();
    for (LocalizedName name : names)
    {
      addName(name);
    }
  }

  void addName(LocalizedName name)
  {
    mNames.add(name);
  }

  public int getMandatoryNamesCount()
  {
    return mMandatoryNamesCount;
  }

  public void setMandatoryNamesCount(int mandatoryNamesCount)
  {
    mMandatoryNamesCount = mandatoryNamesCount;
  }

  private void fillNames()
  {
    NamesDataSource namesDataSource = Editor.nativeGetNamesDataSource();
    setNames(namesDataSource.getNames());
    setMandatoryNamesCount(namesDataSource.getMandatoryNamesCount());
  }

  @Override
  public void onSaveInstanceState(@NonNull Bundle outState)
  {
    super.onSaveInstanceState(outState);
    final String[] langs = new String[mNames.size()];
    final String[] names = new String[mNames.size()];
    for (int i = 0; i < mNames.size(); i++)
    {
      langs[i] = mNames.get(i).lang;
      names[i] = mNames.get(i).name;
    }
    outState.putStringArray(STATE_NAME_LANGS, langs);
    outState.putStringArray(STATE_NAMES, names);
    outState.putInt(STATE_MANDATORY_NAMES_COUNT, mMandatoryNamesCount);
    outState.putParcelable(STATE_EDITOR, mEditorState);
  }

  private void restoreNames(@NonNull Bundle state)
  {
    final String[] langs = state.getStringArray(STATE_NAME_LANGS);
    final String[] names = state.getStringArray(STATE_NAMES);
    mNames.clear();
    for (int i = 0; i < langs.length; i++)
      addName(Editor.nativeMakeLocalizedName(langs[i], names[i]));
    setMandatoryNamesCount(state.getInt(STATE_MANDATORY_NAMES_COUNT));
  }

  @Nullable
  @Override
  public View onCreateView(LayoutInflater inflater, @Nullable ViewGroup container, @Nullable Bundle savedInstanceState)
  {
    return inflater.inflate(R.layout.fragment_editor_host, container, false);
  }

  @CallSuper
  @Override
  public void onViewCreated(@NonNull View view, @Nullable Bundle savedInstanceState)
  {
    super.onViewCreated(view, savedInstanceState);

    final View toolbar = getToolbarController().getToolbar();
    mToolbarInnerLayout = toolbar.findViewById(R.id.toolbar_inner_layout);
    mSave = toolbar.findViewById(R.id.save);
    mSave.setOnClickListener(this);
    UiUtils.setupHomeUpButtonAsNavigationIcon(getToolbarController().getToolbar(), v -> onBackPressed());

    if (getArguments() != null)
      mIsNewObject = getArguments().getBoolean(EditorActivity.EXTRA_NEW_OBJECT, false);

    if (savedInstanceState == null)
      fillNames();
    else
    {
      restoreNames(savedInstanceState);
      mEditorState = Utils.getParcelable(savedInstanceState, STATE_EDITOR, Fragment.SavedState.class);
    }

    if (getChildFragmentManager().findFragmentByTag(Mode.MAP_OBJECT.mFragmentTag) == null)
      editMapObject(false /* focusToLastName */);
    else
      showMapObjectToolbar();

    View fragmentContainer = view.findViewById(R.id.fragment_container);
    ViewCompat.setOnApplyWindowInsetsListener(fragmentContainer, PaddingInsetsListener.excludeTop());
  }

  @StringRes
  private int getTitle()
  {
    return mIsNewObject ? R.string.editor_add_place_title : R.string.editor_edit_place_title;
  }

  @NonNull
  @Override
  protected ToolbarController onCreateToolbarController(@NonNull View root)
  {
    return new SearchToolbarController(root, requireActivity()) {
      @Override
      protected void onTextChanged(String query)
      {
        Fragment fragment = getChildFragmentManager().findFragmentByTag(Mode.CUISINE.mFragmentTag);
        if (fragment != null)
          ((CuisineFragment) fragment).setFilter(query);
      }

      @Override
      protected boolean showBackButton()
      {
        return false;
      }
    };
  }

  @Override
  public boolean onBackPressed()
  {
    switch (mMode)
    {
    case OPENING_HOURS, STREET, CUISINE, LANGUAGE, SELF_SERVICE -> editMapObject(false /* focusToLastName */);
    default -> Utils.navigateToParent(requireActivity());
    }
    return true;
  }

  private void editMapObject(boolean focusToLastName)
  {
    showMapObjectToolbar();
    Bundle args = new Bundle();
    if (focusToLastName)
      args.putInt(EditorFragment.LAST_INDEX_OF_NAMES_ARRAY, mNames.size() - 1);
    FragmentManager fragmentManager = getChildFragmentManager();
    final String tag = Mode.MAP_OBJECT.mFragmentTag;
    final Fragment editorFragment =
        fragmentManager.getFragmentFactory().instantiate(requireActivity().getClassLoader(), tag);
    editorFragment.setArguments(args);
    editorFragment.setInitialSavedState(mEditorState);
    mEditorState = null;
    fragmentManager.beginTransaction().replace(R.id.fragment_container, editorFragment, tag).commit();
  }

  private void showMapObjectToolbar()
  {
    mMode = Mode.MAP_OBJECT;
    showSearchControls(false);
    getToolbarController().setTitle(getTitle());
    UiUtils.show(getToolbarController().getToolbar().findViewById(R.id.save));
  }

  protected void editTimetable()
  {
    final Bundle args = new Bundle();
    args.putString(TimetableContainerFragment.EXTRA_TIME, Editor.nativeGetOpeningHours());
    editWithFragment(Mode.OPENING_HOURS, R.string.editor_time_title, args, false);
  }

  protected void editStreet()
  {
    editWithFragment(Mode.STREET, R.string.choose_street, null, false);
  }

  protected void editCuisine()
  {
    editWithFragment(Mode.CUISINE, R.string.select_cuisine, null, true);
  }

  protected void editSelfService()
  {
    editWithFragment(Mode.SELF_SERVICE, R.string.select_option, null, false);
  }

  protected void addLanguage()
  {
    Bundle args = new Bundle();
    ArrayList<String> languages = new ArrayList<>(mNames.size());
    for (LocalizedName name : mNames)
      languages.add(name.lang);
    args.putStringArrayList(LanguagesFragment.EXISTING_LOCALIZED_NAMES, languages);
    editWithFragment(Mode.LANGUAGE, R.string.choose_language, args, false);
  }

  private void editWithFragment(Mode newMode, @StringRes int toolbarTitle, @Nullable Bundle args, boolean showSearch)
  {
    mEditorState = getChildFragmentManager().saveFragmentInstanceState(getEditorFragment());
    mMode = newMode;
    getToolbarController().setTitle(toolbarTitle);
    showSearchControls(showSearch);
    final FragmentManager fragmentManager = getChildFragmentManager();
    final String tag = newMode.mFragmentTag;
    final Fragment fragment = fragmentManager.getFragmentFactory().instantiate(requireActivity().getClassLoader(), tag);
    fragment.setArguments(args);
    fragmentManager.beginTransaction().replace(R.id.fragment_container, fragment, tag).commit();
  }

  private void showSearchControls(boolean showSearch)
  {
    ((SearchToolbarController) getToolbarController()).showSearchControls(showSearch);
    if (mToolbarInnerLayout != null && mSave != null)
    {
      // Make room for the toolbar title if the search controls are hidden.
      mToolbarInnerLayout.getLayoutParams().width =
          showSearch ? ViewGroup.LayoutParams.MATCH_PARENT : mSave.getLayoutParams().width;
    }
  }

  @NonNull
  private EditorFragment getEditorFragment()
  {
    return (EditorFragment) getChildFragmentManager().findFragmentByTag(Mode.MAP_OBJECT.mFragmentTag);
  }

  @Override
  public void onClick(View v)
  {
    if (v.getId() != R.id.save)
      return;

    // The toolbar can change before the child fragment transaction runs.
    final Fragment fragment = getChildFragmentManager().findFragmentById(R.id.fragment_container);
    if (fragment == null || !mMode.mFragmentTag.equals(fragment.getTag()))
      return;

    switch (mMode)
    {
    case OPENING_HOURS ->
    {
      Editor.nativeSetOpeningHours(((TimetableContainerFragment) fragment).getTimetable());
      editMapObject(false /* focusToLastName */);
    }
    case CUISINE ->
    {
      Editor.nativeSetSelectedCuisines(((CuisineFragment) fragment).getCuisines());
      editMapObject(false /* focusToLastName */);
    }
    // These pickers apply the choice immediately. Save without a choice leaves the value alone.
    case STREET, SELF_SERVICE, LANGUAGE -> editMapObject(false /* focusToLastName */);
    case MAP_OBJECT ->
    {
      if (!((EditorFragment) fragment).setEdits())
        return;

      if (!MwmApplication.prefs(requireContext()).contains(NOOB_ALERT_SHOWN))
      {
        showNoobDialog();
      }
      else
      {
        saveNote();
        saveMapObjectEdits();
      }
    }
    }
  }

  private void saveMapObjectEdits()
  {
    if (Editor.nativeSaveEditedFeature())
      processEditedFeatures();
    else
      processNoFeatures();
  }

  private void processNoFeatures()
  {
    new MaterialAlertDialogBuilder(requireActivity(), R.style.MwmTheme_AlertDialog)
        .setTitle(R.string.downloader_no_space_title)
        .setPositiveButton(R.string.ok, null)
        .show();
  }

  private void processEditedFeatures()
  {
    if (OsmOAuth.isAuthorized())
    {
      Utils.navigateToParent(requireActivity());
      return;
    }

    showLoginDialog();
  }

  private void showLoginDialog()
  {
    startActivity(new Intent(requireContext(), OsmLoginActivity.class));
    requireActivity().finish();
  }

  private void saveNote()
  {
    String note = getEditorFragment().getDescription();
    if (!TextUtils.isEmpty(note))
      Editor.nativeCreateNote(note);
  }

  private void showNoobDialog()
  {
    new MaterialAlertDialogBuilder(requireActivity(), R.style.MwmTheme_AlertDialog)
        .setTitle(R.string.editor_share_to_all_dialog_title)
        .setMessage(getString(R.string.editor_share_to_all_dialog_message_1) + " "
                    + getString(R.string.editor_share_to_all_dialog_message_2))
        .setPositiveButton(android.R.string.ok,
                           (dlg, which) -> {
                             MwmApplication.prefs(requireContext()).edit().putBoolean(NOOB_ALERT_SHOWN, true).apply();
                             saveNote();
                             saveMapObjectEdits();
                           })
        .setNegativeButton(android.R.string.cancel, null)
        .show();
  }

  // A second picker tap can arrive after handing off the draft and before replace() runs.
  void setStreet(LocalizedStreet street)
  {
    if (mMode != Mode.STREET)
      return;
    Editor.nativeSetStreet(street);
    editMapObject(false /* focusToLastName */);
  }

  void setSelfService(String selection)
  {
    if (mMode != Mode.SELF_SERVICE)
      return;
    Editor.nativeSetMetadata(Metadata.MetadataType.FMD_SELF_SERVICE.toInt(), selection);
    editMapObject(false /* focusToLastName */);
  }

  public boolean addingNewObject()
  {
    return mIsNewObject;
  }

  @Override
  public void onLanguageSelected(Language lang)
  {
    if (mMode != Mode.LANGUAGE)
      return;

    addName(Editor.nativeMakeLocalizedName(lang.code, ""));
    editMapObject(true /* focusToLastName */);
  }
}
