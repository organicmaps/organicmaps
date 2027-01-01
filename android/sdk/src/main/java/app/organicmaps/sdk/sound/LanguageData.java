package app.organicmaps.sdk.sound;

import android.speech.tts.TextToSpeech;
import java.util.Locale;

/** A voice language from {@code libs/platform/languages.hpp} and its availability in the current engine. */
public class LanguageData
{
  public final Locale locale;
  public final String name;
  public final String internalCode;
  private final int mAvailability;

  LanguageData(String line, String name, TextToSpeech tts)
  {
    this.name = name;
    // Keep the core code independent of Android's legacy language aliases (e.g. he/iw).
    final String[] parts = line.split(":");
    internalCode = parts.length > 1 ? parts[1] : parts[0].split("-")[0];
    locale = Locale.forLanguageTag(parts[0]);
    mAvailability = tts.isLanguageAvailable(locale);
  }

  boolean isSupported()
  {
    return mAvailability >= TextToSpeech.LANG_MISSING_DATA;
  }

  public boolean isDownloaded()
  {
    return mAvailability >= TextToSpeech.LANG_AVAILABLE;
  }

  boolean matchesLocale(Locale device)
  {
    final String language = device.getLanguage();
    if (!language.equals(locale.getLanguage()))
      return false;
    if (!"zh".equals(language))
      return true;

    // For Chinese, switching regions can change the spoken language or script.
    final String code = switch (device.getCountry())
    {
      case "HK" -> "yue-HK";
      case "MO" -> "yue-MO";
      case "TW" -> "zh-Hant";
      default -> "zh-Hans";
    };
    return code.equals(internalCode);
  }

  @Override
  public String toString()
  {
    return name + ": " + locale + ", internal: " + internalCode + ", availability: " + mAvailability;
  }
}
