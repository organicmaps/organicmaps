package app.organicmaps.sdk.search;

import android.annotation.SuppressLint;
import android.content.Context;
import android.content.res.Configuration;
import androidx.annotation.NonNull;
import androidx.annotation.StringRes;
import androidx.core.os.ConfigurationCompat;
import app.organicmaps.sdk.util.Language;
import java.util.Locale;

public class DisplayedCategories
{
  @NonNull
  public static native String[] nativeGetKeys();
  public static native boolean nativeIsLangSupported(String langCode);

  /** A complete category query and the language of its search terms. */
  public record Query(@NonNull String text, @NonNull String locale)
  {
  }

  /** Resolves a shortcut independently of the keyboard language. */
  @SuppressLint("AppBundleLocaleChanges") // English category labels are in the default resources.
  @NonNull
  public static Query getQuery(@NonNull Context context, @StringRes int label)
  {
    final Configuration config = context.getResources().getConfiguration();
    final String locale = Language.toLanguageTag(ConfigurationCompat.getLocales(config).get(0));
    // A trailing space marks the last word as complete for the search tokenizer.
    if (nativeIsLangSupported(locale))
      return new Query(context.getString(label) + " ", locale);

    final Configuration english = new Configuration(config);
    english.setLocale(Locale.ENGLISH);
    return new Query(context.createConfigurationContext(english).getString(label) + " ", "en");
  }
}
