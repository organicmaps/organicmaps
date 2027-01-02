package app.organicmaps.editor;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;
import static org.robolectric.Shadows.shadowOf;

import android.app.Application;
import android.os.Looper;
import android.widget.EditText;
import androidx.appcompat.app.AppCompatActivity;
import androidx.recyclerview.widget.RecyclerView;
import app.organicmaps.R;
import app.organicmaps.sdk.bookmarks.data.Metadata;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.editor.data.Language;
import app.organicmaps.sdk.editor.data.LocalizedName;
import app.organicmaps.sdk.editor.data.LocalizedStreet;
import app.organicmaps.sdk.editor.data.NamesDataSource;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.android.controller.ActivityController;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34, shadows = EditorDraftTest.EditorData.class)
public class EditorDraftTest
{
  @Implements(Editor.class)
  public static class EditorData
  {
    private static LocalizedStreet sStreet;

    @Implementation
    protected static void __staticInitializer__()
    {}
    @Implementation
    protected static NamesDataSource nativeGetNamesDataSource()
    {
      return new NamesDataSource(new LocalizedName[0], 0);
    }
    @Implementation
    protected static boolean nativeIsNameEditable()
    {
      return true;
    }
    @Implementation
    protected static Language[] nativeGetSupportedLanguages(boolean includeServiceLangs)
    {
      return new Language[] {new Language("fr", "French"), new Language("de", "German")};
    }
    @Implementation
    protected static LocalizedName nativeMakeLocalizedName(String language, String name)
    {
      return new LocalizedName(0, name, language, language);
    }
    @Implementation
    protected static LocalizedStreet nativeGetStreet()
    {
      return sStreet;
    }
    @Implementation
    protected static void nativeSetStreet(LocalizedStreet street)
    {
      sStreet = street;
    }
    @Implementation
    protected static LocalizedStreet[] nativeGetNearbyStreets()
    {
      return new LocalizedStreet[0];
    }
    @Implementation
    protected static String nativeGetPhone()
    {
      return "55555";
    }
    @Implementation
    protected static boolean nativeIsPhoneValid(String phone)
    {
      return !phone.equals("12");
    }
    @Implementation
    protected static String nativeGetHouseNumber()
    {
      return "";
    }
    @Implementation
    protected static int[] nativeGetEditableProperties()
    {
      return new int[] {Metadata.MetadataType.FMD_PHONE_NUMBER.toInt()};
    }
    @Implementation
    protected static String nativeGetMetadata(int id)
    {
      return "";
    }
  }

  private ActivityController<AppCompatActivity> mController;
  private AppCompatActivity mActivity;
  private EditorHostFragment mHost;

  @Before
  public void openEditor()
  {
    EditorData.sStreet = new LocalizedStreet("Main", "");
    mController = Robolectric.buildActivity(AppCompatActivity.class);
    mActivity = mController.get();
    mActivity.setTheme(R.style.MwmTheme);
    mController.setup();
    mHost = new EditorHostFragment();
    mActivity.getSupportFragmentManager().beginTransaction().add(android.R.id.content, mHost).commitNow();
    mHost.getChildFragmentManager().executePendingTransactions();
    shadowOf(Looper.getMainLooper()).idle();
  }

  @After
  public void closeEditor()
  {
    mController.close();
  }

  @Test
  public void twoStreetSelectionsKeepTheFirstStreetAndTheNote()
  {
    note().setText("Draft note");
    mHost.editStreet();
    mHost.getChildFragmentManager().executePendingTransactions();
    mHost.setStreet(new LocalizedStreet("First", ""));
    mHost.setStreet(new LocalizedStreet("Second", ""));
    mHost.getChildFragmentManager().executePendingTransactions();
    assertEquals("First", Editor.nativeGetStreet().defaultName);
    assertEquals("Draft note", note().getText().toString());
  }

  @Test
  public void twoLanguageSelectionsKeepTheDraftAndAddOnlyTheFirstLanguage()
  {
    note().setText("Draft note");
    mActivity.findViewById(R.id.add_langs).performClick();
    mHost.getChildFragmentManager().executePendingTransactions();
    final var picker = (LanguagesFragment) mHost.getChildFragmentManager().findFragmentById(R.id.fragment_container);

    picker.onLanguageSelected(new Language("fr", "French"));
    picker.onLanguageSelected(new Language("de", "German"));
    mHost.getChildFragmentManager().executePendingTransactions();

    assertEquals("Draft note", note().getText().toString());
    assertEquals(1, mHost.getNames().size());
    assertEquals("fr", mHost.getNames().get(0).lang);
  }

  @Test
  public void saveTapWhileOpeningPickerWaitsForItsFragment()
  {
    mHost.editStreet();
    mActivity.findViewById(R.id.save).performClick();
    mHost.getChildFragmentManager().executePendingTransactions();

    assertTrue(mHost.getChildFragmentManager().findFragmentById(R.id.fragment_container) instanceof StreetFragment);
  }

  @Test
  public void saveTapWhileReturningFromPickerKeepsTheDraft()
  {
    note().setText("Draft note");
    mHost.editStreet();
    mHost.getChildFragmentManager().executePendingTransactions();
    final var picker = (StreetFragment) mHost.getChildFragmentManager().findFragmentById(R.id.fragment_container);

    picker.saveStreet(new LocalizedStreet("First", ""));
    mActivity.findViewById(R.id.save).performClick();
    mHost.getChildFragmentManager().executePendingTransactions();

    assertEquals("Draft note", note().getText().toString());
  }

  @Test
  public void phoneRowsSurviveRecreation()
  {
    phoneInput(1).setText("12345");
    final RecyclerView restored = mController.recreate().get().findViewById(R.id.edit_phones_recycler);
    final var adapter = (PhoneListAdapter) restored.getAdapter();
    assertEquals("55555;12345", adapter.getPhoneList());
    assertEquals(3, adapter.getItemCount());
  }

  @Test
  public void incompletePhoneRemainsAnEditAfterReturningFromPicker()
  {
    phoneInput(0).setText("12");
    mHost.editStreet();
    mHost.getChildFragmentManager().executePendingTransactions();
    mHost.onBackPressed();
    mHost.getChildFragmentManager().executePendingTransactions();
    final RecyclerView restored = mActivity.findViewById(R.id.edit_phones_recycler);
    final var adapter = (PhoneListAdapter) restored.getAdapter();
    assertEquals("12", adapter.getPhoneList());
    assertTrue(adapter.hasEdits());
    assertEquals(0, adapter.findInvalidPhone());
  }

  private EditText phoneInput(int position)
  {
    final RecyclerView phones = mActivity.findViewById(R.id.edit_phones_recycler);
    return phones.findViewHolderForAdapterPosition(position).itemView.findViewById(R.id.input);
  }

  private EditText note()
  {
    return mActivity.findViewById(R.id.editor_note);
  }
}
