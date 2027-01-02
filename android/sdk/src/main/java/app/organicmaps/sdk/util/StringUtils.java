package app.organicmaps.sdk.util;

import android.content.Context;
import android.content.res.Resources;
import android.text.Editable;
import android.text.TextUtils;
import android.text.TextWatcher;
import android.util.Pair;
import android.view.View;
import androidx.annotation.NonNull;
import app.organicmaps.sdk.R;
import java.text.NumberFormat;
import java.util.Locale;

public class StringUtils
{
  public static String toSnakeCaseUsLocale(String input)
  {
    return input.replaceAll("([a-z])([A-Z]+)", "$1_$2").toLowerCase(Locale.US);
  }
  public static String formatUsingUsLocale(String pattern, Object... args)
  {
    return String.format(Locale.US, pattern, args);
  }

  public static String formatUsingSystemLocale(String pattern, Object... args)
  {
    return String.format(Locale.getDefault(), pattern, args);
  }

  @NonNull
  public static String formatOpeningHoursInterval(@NonNull Resources resources, long minutes)
  {
    if (minutes < 60)
      return formatUsingSystemLocale("%d %s", minutes, resources.getString(R.string.minute));

    final String hour = resources.getString(R.string.hour);
    if (minutes % 60 == 0)
      return formatUsingSystemLocale("%d %s", minutes / 60, hour);

    return formatUsingSystemLocale("%d %s %d %s", minutes / 60, hour, minutes % 60,
                                   resources.getString(R.string.minute));
  }

  /**
   * This method returns correct string representation of % (percent number) for different locales
   * For example, that's how the result of  would look like:
   * — formatPercent(0.2319) will return 23.19% (in US locale)
   * — formatPercent(0.2319) will return %23.19 (in Turkish locale)
   * — formatPercent(0.2319) will return 23,19% (in Latvian locale)
   * — formatPercent(1.23) will return 123%
   * — formatPercent(0.000145) will return 0.01%
   * — formatPercent(0.37) will return 37%
   *
   * @param fraction a double value, that represents a fraction of a whole
   * @param fixedFractionDigits if true, prints 13.00% instead of 13%
   * @return correct string representation of percent for different locales
   */
  public static String formatPercent(double fraction, boolean fixedFractionDigits)
  {
    NumberFormat percentFormat = NumberFormat.getPercentInstance();
    percentFormat.setMaximumFractionDigits(2);
    if (fixedFractionDigits)
      percentFormat.setMinimumFractionDigits(2);
    return percentFormat.format(fraction);
  }

  public static native boolean nativeIsHtml(String text);

  public static native boolean nativeContainsNormalized(String str, String substr);
  public static native String[] nativeFilterContainsNormalized(String[] strings, String substr);

  public static native int nativeFormatSpeed(double metersPerSecond);
  public static native Pair<String, String> nativeFormatSpeedAndUnits(double metersPerSecond);
  public static native Distance nativeFormatDistance(double meters);
  // The same label as route balloons, so the route preview matches them.
  @NonNull
  public static native String nativeFormatRoutingDuration(int seconds);
  @NonNull
  public static native Pair<String, String> nativeGetLocalizedDistanceUnits();
  @NonNull
  public static native Pair<String, String> nativeGetLocalizedAltitudeUnits();
  @NonNull
  public static native String nativeGetLocalizedSpeedUnits();

  /**
   * Formats size in bytes to "x MB" or "x.x GB" format.
   * Small values rounded to 1 MB without fractions.
   * Decimal separator character depends on system locale.
   *
   * @param context context for getString()
   * @param size size in bytes
   * @return formatted string
   */
  public static String getFileSizeString(@NonNull Context context, long size)
  {
    if (size < Constants.GB)
    {
      int value = (int) ((float) size / Constants.MB + 0.5f);
      if (value == 0)
        value = 1;

      return formatUsingUsLocale("%1$d %2$s", value, context.getString(R.string.mb));
    }

    float value = ((float) size / Constants.GB);
    return formatUsingSystemLocale("%1$.1f %2$s", value, context.getString(R.string.gb));
  }

  public static boolean isRtl()
  {
    return TextUtils.getLayoutDirectionFromLocale(Locale.getDefault()) == View.LAYOUT_DIRECTION_RTL;
  }

  @NonNull
  public static String toLowerCase(@NonNull String string)
  {
    return string.toLowerCase(Locale.getDefault());
  }

  @NonNull
  public static String toUpperCase(@NonNull String string)
  {
    return string.toUpperCase(Locale.getDefault());
  }

  public static class SimpleTextWatcher implements TextWatcher
  {
    @Override
    public void beforeTextChanged(CharSequence s, int start, int count, int after)
    {}

    @Override
    public void onTextChanged(CharSequence s, int start, int before, int count)
    {}

    @Override
    public void afterTextChanged(Editable s)
    {}
  }

  private StringUtils() {}
}
