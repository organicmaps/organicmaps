package app.organicmaps.search;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import android.app.Application;
import android.content.Context;
import android.content.res.Configuration;
import androidx.lifecycle.SavedStateHandle;
import app.organicmaps.R;
import app.organicmaps.sdk.search.DisplayedCategories;
import com.google.android.material.bottomsheet.BottomSheetBehavior;
import java.util.Locale;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 28, shadows = SearchCategoryLocaleTest.Categories.class)
public class SearchCategoryLocaleTest
{
  @Implements(value = DisplayedCategories.class, isInAndroidSdk = false)
  public static class Categories
  {
    @Implementation
    protected static boolean nativeIsLangSupported(String locale)
    {
      return !locale.equals("az");
    }
  }

  private static Context localized(String locale)
  {
    final Context app = RuntimeEnvironment.getApplication();
    final Configuration config = new Configuration(app.getResources().getConfiguration());
    config.setLocale(Locale.forLanguageTag(locale));
    return app.createConfigurationContext(config);
  }

  @Test
  public void matchesLabelAndLocale()
  {
    final Context ui = localized("de-DE");
    final DisplayedCategories.Query german = DisplayedCategories.getQuery(ui, R.string.category_fuel);
    assertEquals(ui.getString(R.string.category_fuel) + " ", german.text());
    assertEquals("de-DE", german.locale());
    final DisplayedCategories.Query fallback = DisplayedCategories.getQuery(localized("az"), R.string.category_fuel);
    assertEquals(localized("en").getString(R.string.category_fuel) + " ", fallback.text());
    assertEquals("en", fallback.locale());
  }

  @Test
  public void pendingLocaleAppliesOnceToTheOriginalQuery()
  {
    final SearchPageViewModel model = new SearchPageViewModel(new SavedStateHandle());
    final SearchRequest request = new SearchRequest("cafe", "fr");
    model.setSearchEnabled(true, request);
    assertEquals("fr", model.consumeQueryLocale("cafe", false));
    assertNull(model.consumeQueryLocale("cafe", false));

    model.setSearchEnabled(true, request);
    assertNull(model.consumeQueryLocale("cafe Berlin", false));
    assertNull(model.consumeQueryLocale("cafe", false));
  }

  @Test
  public void replayRestoresTheSavedLanguageWithoutCategoryMatching()
  {
    final SavedStateHandle state = new SavedStateHandle();
    final SearchPageViewModel model = new SearchPageViewModel(state);
    model.setQueryRequest(new SearchRequest("Tankstelle", "de-DE"));
    assertEquals("de-DE", model.consumeQueryLocale("Tankstelle", false));
    assertEquals("de-DE", model.getQueryLocale("Tankstelle"));
    assertNull(model.getQueryLocale("Tankstelle Berlin"));
    model.persistSearchState(true, "Tankstelle", BottomSheetBehavior.STATE_EXPANDED);
    final SearchRequest replay = new SearchPageViewModel(state).getPersistedRequest();
    assertEquals("de-DE", replay.locale);
    assertFalse(replay.isCategory);
  }

  @Test
  public void snapshotPreservesTheLiveCategoryUntilTheUserEditsIt()
  {
    final SavedStateHandle state = new SavedStateHandle();
    final SearchPageViewModel model = new SearchPageViewModel(state);
    model.setSearchEnabled(true, null);
    model.setQueryRequest(new SearchRequest("Tankstelle ", "de", true));
    model.persistSearchState(false, "", BottomSheetBehavior.STATE_HIDDEN);
    assertEquals("de", model.getQueryLocale("Tankstelle "));

    model.persistSearchState(true, "Tankstelle ", BottomSheetBehavior.STATE_EXPANDED);
    final SearchPageViewModel restored = new SearchPageViewModel(state);
    final SearchRequest category = restored.getPersistedRequest();
    assertTrue(category.isCategory);
    assertEquals("Tankstelle ", category.query);
    assertEquals("de", category.locale);

    restored.setSearchEnabled(true, category);
    assertEquals("de", restored.consumeQueryLocale(category.query, true));
    assertNull(restored.consumeQueryLocale("Tankstelle Berlin", false));
    restored.persistSearchState(true, "Tankstelle Berlin", BottomSheetBehavior.STATE_EXPANDED);
    final SearchRequest typed = new SearchPageViewModel(state).getPersistedRequest();
    assertFalse(typed.isCategory);
    assertEquals("Tankstelle Berlin", typed.query);
    assertNull(typed.locale);
  }

  @Test
  public void closingSearchClearsTheCategoryLocale()
  {
    final SearchPageViewModel model = new SearchPageViewModel(new SavedStateHandle());
    model.setSearchEnabled(true, new SearchRequest("Tankstelle ", "de", true));
    model.setSearchEnabled(false, null);
    assertNull(model.getQueryLocale("Tankstelle "));
  }
}
