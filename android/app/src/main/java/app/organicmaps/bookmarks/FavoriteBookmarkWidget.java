package app.organicmaps.bookmarks;

import android.annotation.SuppressLint;
import android.app.PendingIntent;
import android.appwidget.AppWidgetManager;
import android.appwidget.AppWidgetProvider;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.res.Resources;
import android.os.Build;
import android.os.Bundle;
import android.util.SizeF;
import android.view.View;
import android.widget.RemoteViews;
import androidx.annotation.ColorInt;
import androidx.annotation.DrawableRes;
import androidx.annotation.LayoutRes;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.VisibleForTesting;
import androidx.core.content.ContextCompat;
import app.organicmaps.MwmActivity;
import app.organicmaps.R;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.BookmarkInfo;
import java.util.Map;

public class FavoriteBookmarkWidget extends AppWidgetProvider
{
  private static final String PREFS_NAME = "FavoriteBookmarkWidget";
  private static final String PREF_PREFIX_KEY = "favorite_bookmark_";

  private static final String SUFFIX_LAT = "_latitude_bits";
  private static final String SUFFIX_LON = "_longitude_bits";
  private static final String SUFFIX_NAME = "_name";
  private static final String SUFFIX_CATEGORY_NAME = "_category_name";
  private static final String SUFFIX_COLOR = "_color";
  private static final String SUFFIX_ICON_NAME = "_icon_name";
  private static final String SUFFIX_ROUTE_TO = "_route_to";

  private static final int COMPACT_MAX_WIDTH_DP = 100;
  private static final int WIDE_MIN_WIDTH_DP = 200;
  private static final int CARD_MIN_HEIGHT_DP = 100;
  private static final SizeF COMPACT_SIZE = new SizeF(50f, 50f);
  private static final SizeF MEDIUM_SIZE = new SizeF(110f, 50f);
  private static final SizeF WIDE_SIZE = new SizeF(200f, 50f);
  private static final SizeF CARD_SIZE = new SizeF(110f, 110f);

  @Override
  public void onUpdate(@NonNull Context context, @NonNull AppWidgetManager appWidgetManager,
                       @NonNull int[] appWidgetIds)
  {
    for (int appWidgetId : appWidgetIds)
      updateWidget(context, appWidgetManager, appWidgetId);
  }

  @Override
  public void onAppWidgetOptionsChanged(@NonNull Context context, @NonNull AppWidgetManager appWidgetManager,
                                        int appWidgetId, @NonNull Bundle newOptions)
  {
    updateWidget(context, appWidgetManager, appWidgetId);
  }

  // No core calls here: Android can invoke onUpdate() in a fresh process before MwmApplication initializes the core.
  public static void updateWidget(@NonNull Context context, @NonNull AppWidgetManager appWidgetManager, int appWidgetId)
  {
    final SavedBookmark saved = loadBookmarkPref(context, appWidgetId);
    final boolean routeTo = saved != null && saved.routeTo;
    final PendingIntent pendingIntent = createPendingIntent(context, appWidgetId, saved, routeTo);

    final RemoteViews views;
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S)
    {
      final RemoteViews compact =
          createViews(context, R.layout.widget_favorite_bookmark_compact, saved, pendingIntent, false, false);
      final RemoteViews medium =
          createViews(context, R.layout.widget_favorite_bookmark, saved, pendingIntent, true, false);
      final RemoteViews wide =
          createViews(context, R.layout.widget_favorite_bookmark_wide, saved, pendingIntent, true, false);
      final RemoteViews card =
          createViews(context, R.layout.widget_favorite_bookmark_card, saved, pendingIntent, true, true);
      views = new RemoteViews(Map.of(COMPACT_SIZE, compact, MEDIUM_SIZE, medium, WIDE_SIZE, wide, CARD_SIZE, card));
    }
    else
    {
      final Bundle options = appWidgetManager.getAppWidgetOptions(appWidgetId);
      final int minWidthDp = options != null ? options.getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_WIDTH, 110) : 110;
      final int minHeightDp = options != null ? options.getInt(AppWidgetManager.OPTION_APPWIDGET_MIN_HEIGHT, 110) : 110;
      if (minWidthDp < COMPACT_MAX_WIDTH_DP)
        views = createViews(context, R.layout.widget_favorite_bookmark_compact, saved, pendingIntent, false, false);
      else if (minHeightDp >= CARD_MIN_HEIGHT_DP)
        views = createViews(context, R.layout.widget_favorite_bookmark_card, saved, pendingIntent, true, true);
      else if (minWidthDp >= WIDE_MIN_WIDTH_DP)
        views = createViews(context, R.layout.widget_favorite_bookmark_wide, saved, pendingIntent, true, false);
      else
        views = createViews(context, R.layout.widget_favorite_bookmark, saved, pendingIntent, true, false);
    }

    appWidgetManager.updateAppWidget(appWidgetId, views);
  }

  @NonNull
  private static PendingIntent createPendingIntent(@NonNull Context context, int appWidgetId,
                                                   @Nullable SavedBookmark saved, boolean routeTo)
  {
    final Intent intent = buildClickIntent(context, appWidgetId, saved, routeTo);
    final int immutableFlag = Build.VERSION.SDK_INT >= Build.VERSION_CODES.M ? PendingIntent.FLAG_IMMUTABLE : 0;
    return PendingIntent.getActivity(context, appWidgetId, intent, PendingIntent.FLAG_UPDATE_CURRENT | immutableFlag);
  }

  @NonNull
  private static RemoteViews createViews(@NonNull Context context, @LayoutRes int layoutResId,
                                         @Nullable SavedBookmark saved, @NonNull PendingIntent pendingIntent,
                                         boolean showCategory, boolean showActionLabel)
  {
    final RemoteViews views = new RemoteViews(context.getPackageName(), layoutResId);
    final String displayName =
        (saved != null && !saved.name.isEmpty()) ? saved.name : context.getString(R.string.select_bookmark);
    views.setTextViewText(R.id.tv__bookmark_name, displayName);

    if (showCategory)
    {
      if (saved != null && !saved.categoryName.isEmpty())
      {
        views.setTextViewText(R.id.tv__bookmark_category, saved.categoryName);
        views.setViewVisibility(R.id.tv__bookmark_category, View.VISIBLE);
      }
      else
      {
        views.setViewVisibility(R.id.tv__bookmark_category, View.GONE);
      }
    }

    if (showActionLabel)
    {
      final int actionTextResId = (saved == null || saved.routeTo) ? R.string.p2p_to_here : R.string.search_show_on_map;
      views.setTextViewText(R.id.tv__action_label, context.getString(actionTextResId));
    }

    if (saved != null && saved.color != 0)
    {
      views.setImageViewResource(R.id.iv__bookmark_badge_bg, R.drawable.bg_widget_bookmark_badge);
      views.setInt(R.id.iv__bookmark_badge_bg, "setColorFilter", saved.color);
      views.setInt(R.id.iv__bookmark_pin_halo, "setColorFilter", saved.color);
    }
    else
    {
      views.setImageViewResource(R.id.iv__bookmark_badge_bg, R.drawable.bg_widget_logo);
      views.setInt(R.id.iv__bookmark_pin_halo, "setColorFilter",
                   ContextCompat.getColor(context, R.color.widget_accent));
    }

    views.setImageViewResource(R.id.iv__bookmark_icon, resolveIconResId(context, saved));
    views.setOnClickPendingIntent(R.id.widget_container, pendingIntent);
    return views;
  }

  @SuppressLint("DiscouragedApi")
  @DrawableRes
  private static int resolveIconResId(@NonNull Context context, @Nullable SavedBookmark saved)
  {
    if (saved != null && !saved.iconResName.isEmpty())
    {
      final int resId = context.getResources().getIdentifier(saved.iconResName, "drawable", context.getPackageName());
      if (resId != 0)
        return resId;
    }
    return app.organicmaps.sdk.R.drawable.ic_bookmark_none;
  }

  @NonNull
  private static Intent buildClickIntent(@NonNull Context context, int appWidgetId, @Nullable SavedBookmark saved,
                                         boolean routeTo)
  {
    final Intent intent =
        new Intent(context, saved != null ? MwmActivity.class : FavoriteBookmarkWidgetConfigActivity.class);
    populateClickIntent(intent, appWidgetId, saved, routeTo);
    return intent;
  }

  @VisibleForTesting
  static void populateClickIntent(@NonNull Intent intent, int appWidgetId, @Nullable SavedBookmark saved,
                                  boolean routeTo)
  {
    if (saved != null)
    {
      intent.putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_LAT, saved.lat);
      intent.putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_LON, saved.lon);
      intent.putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_NAME, saved.name);
      intent.putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_CATEGORY, saved.categoryName);
      intent.putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_ROUTE, routeTo);
    }
    else
    {
      intent.putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, appWidgetId);
    }
  }

  public static void saveBookmarkPref(@NonNull Context context, int appWidgetId, @NonNull BookmarkInfo bookmarkInfo,
                                      @NonNull BookmarkCategory category, boolean routeTo)
  {
    final int color = bookmarkInfo.getIcon().argb();
    String iconResName = "";
    try
    {
      iconResName = context.getResources().getResourceEntryName(bookmarkInfo.getIcon().getResId());
    }
    catch (Resources.NotFoundException ignored)
    {
      // Fall back to default bookmark star icon.
    }
    saveBookmarkPref(context, appWidgetId, bookmarkInfo.getLat(), bookmarkInfo.getLon(), bookmarkInfo.getName(),
                     category.getName(), color, iconResName, routeTo);
  }

  @VisibleForTesting
  static void saveBookmarkPref(@NonNull Context context, int appWidgetId, double lat, double lon, @NonNull String name,
                               @NonNull String categoryName, @ColorInt int color, @NonNull String iconResName,
                               boolean routeTo)
  {
    final SharedPreferences.Editor prefs = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).edit();
    prefs.putLong(PREF_PREFIX_KEY + appWidgetId + SUFFIX_LAT, Double.doubleToRawLongBits(lat));
    prefs.putLong(PREF_PREFIX_KEY + appWidgetId + SUFFIX_LON, Double.doubleToRawLongBits(lon));
    prefs.putString(PREF_PREFIX_KEY + appWidgetId + SUFFIX_NAME, name);
    prefs.putString(PREF_PREFIX_KEY + appWidgetId + SUFFIX_CATEGORY_NAME, categoryName);
    prefs.putInt(PREF_PREFIX_KEY + appWidgetId + SUFFIX_COLOR, color);
    prefs.putString(PREF_PREFIX_KEY + appWidgetId + SUFFIX_ICON_NAME, iconResName);
    prefs.putBoolean(PREF_PREFIX_KEY + appWidgetId + SUFFIX_ROUTE_TO, routeTo);
    prefs.apply();
  }

  @VisibleForTesting
  @Nullable
  static SavedBookmark loadBookmarkPref(@NonNull Context context, int appWidgetId)
  {
    final SharedPreferences prefs = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE);
    final String latKey = PREF_PREFIX_KEY + appWidgetId + SUFFIX_LAT;
    final String lonKey = PREF_PREFIX_KEY + appWidgetId + SUFFIX_LON;
    if (!prefs.contains(latKey) || !prefs.contains(lonKey))
      return null;

    final double lat = Double.longBitsToDouble(prefs.getLong(latKey, 0L));
    final double lon = Double.longBitsToDouble(prefs.getLong(lonKey, 0L));
    if (Double.isNaN(lat) || Double.isNaN(lon))
      return null;

    final String name = prefs.getString(PREF_PREFIX_KEY + appWidgetId + SUFFIX_NAME, "");
    final String categoryName = prefs.getString(PREF_PREFIX_KEY + appWidgetId + SUFFIX_CATEGORY_NAME, "");
    final int color = prefs.getInt(PREF_PREFIX_KEY + appWidgetId + SUFFIX_COLOR, 0);
    final String iconResName = prefs.getString(PREF_PREFIX_KEY + appWidgetId + SUFFIX_ICON_NAME, "");
    final boolean routeTo = prefs.getBoolean(PREF_PREFIX_KEY + appWidgetId + SUFFIX_ROUTE_TO, true);
    return new SavedBookmark(lat, lon, name != null ? name : "", categoryName != null ? categoryName : "", color,
                             iconResName != null ? iconResName : "", routeTo);
  }

  @Override
  public void onDeleted(@NonNull Context context, @NonNull int[] appWidgetIds)
  {
    final SharedPreferences.Editor prefs = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE).edit();
    for (int appWidgetId : appWidgetIds)
    {
      prefs.remove(PREF_PREFIX_KEY + appWidgetId + SUFFIX_LAT);
      prefs.remove(PREF_PREFIX_KEY + appWidgetId + SUFFIX_LON);
      prefs.remove(PREF_PREFIX_KEY + appWidgetId + SUFFIX_NAME);
      prefs.remove(PREF_PREFIX_KEY + appWidgetId + SUFFIX_CATEGORY_NAME);
      prefs.remove(PREF_PREFIX_KEY + appWidgetId + SUFFIX_COLOR);
      prefs.remove(PREF_PREFIX_KEY + appWidgetId + SUFFIX_ICON_NAME);
      prefs.remove(PREF_PREFIX_KEY + appWidgetId + SUFFIX_ROUTE_TO);
    }
    prefs.apply();
  }

  static final class SavedBookmark
  {
    final double lat;
    final double lon;
    @NonNull
    final String name;
    @NonNull
    final String categoryName;
    @ColorInt
    final int color;
    @NonNull
    final String iconResName;
    final boolean routeTo;

    SavedBookmark(double lat, double lon, @NonNull String name, @NonNull String categoryName, @ColorInt int color,
                  @NonNull String iconResName, boolean routeTo)
    {
      this.lat = lat;
      this.lon = lon;
      this.name = name;
      this.categoryName = categoryName;
      this.color = color;
      this.iconResName = iconResName;
      this.routeTo = routeTo;
    }
  }
}
