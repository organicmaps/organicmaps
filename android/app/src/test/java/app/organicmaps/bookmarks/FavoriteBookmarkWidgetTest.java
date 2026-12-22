package app.organicmaps.bookmarks;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNotNull;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.anyBoolean;
import static org.mockito.ArgumentMatchers.anyInt;
import static org.mockito.ArgumentMatchers.anyLong;
import static org.mockito.ArgumentMatchers.anyString;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.verifyNoMoreInteractions;
import static org.mockito.Mockito.when;

import android.appwidget.AppWidgetManager;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import app.organicmaps.MwmActivity;
import java.util.HashMap;
import java.util.Map;
import org.junit.Test;

public class FavoriteBookmarkWidgetTest
{
  private static Context createContextWithPrefs(Map<String, Object> store)
  {
    final SharedPreferences prefs = mock(SharedPreferences.class);
    final SharedPreferences.Editor editor = mock(SharedPreferences.Editor.class);

    when(prefs.edit()).thenReturn(editor);
    when(prefs.contains(anyString())).thenAnswer(inv -> store.containsKey(inv.getArgument(0)));
    when(prefs.getLong(anyString(), anyLong())).thenAnswer(inv -> {
      final Object value = store.get(inv.getArgument(0));
      return value instanceof Long ? (Long) value : inv.getArgument(1);
    });
    when(prefs.getInt(anyString(), anyInt())).thenAnswer(inv -> {
      final Object value = store.get(inv.getArgument(0));
      return value instanceof Integer ? (Integer) value : inv.getArgument(1);
    });
    when(prefs.getString(anyString(), anyString())).thenAnswer(inv -> {
      final Object value = store.get(inv.getArgument(0));
      return value instanceof String ? (String) value : inv.getArgument(1);
    });
    when(prefs.getBoolean(anyString(), anyBoolean())).thenAnswer(inv -> {
      final Object value = store.get(inv.getArgument(0));
      return value instanceof Boolean ? (Boolean) value : inv.getArgument(1);
    });

    when(editor.putLong(anyString(), anyLong())).thenAnswer(inv -> {
      store.put(inv.getArgument(0), inv.getArgument(1));
      return editor;
    });
    when(editor.putInt(anyString(), anyInt())).thenAnswer(inv -> {
      store.put(inv.getArgument(0), inv.getArgument(1));
      return editor;
    });
    when(editor.putString(anyString(), anyString())).thenAnswer(inv -> {
      store.put(inv.getArgument(0), inv.getArgument(1));
      return editor;
    });
    when(editor.putBoolean(anyString(), anyBoolean())).thenAnswer(inv -> {
      store.put(inv.getArgument(0), inv.getArgument(1));
      return editor;
    });
    when(editor.remove(anyString())).thenAnswer(inv -> {
      store.remove(inv.getArgument(0));
      return editor;
    });

    final Context context = mock(Context.class);
    when(context.getSharedPreferences(anyString(), anyInt())).thenReturn(prefs);
    return context;
  }

  @Test
  public void saveAndLoadPreservesDoublePrecisionColorIconActionAndZeroCoordinates()
  {
    final Map<String, Object> store = new HashMap<>();
    final Context context = createContextWithPrefs(store);

    final double lat = 37.77492951234567;
    final double lon = -122.41941559876543;
    final int color = 0xFFE51B23;
    FavoriteBookmarkWidget.saveBookmarkPref(context, 42, lat, lon, "Home", "My Places", color, "ic_bookmark_food",
                                            true);

    final FavoriteBookmarkWidget.SavedBookmark loaded = FavoriteBookmarkWidget.loadBookmarkPref(context, 42);
    assertNotNull(loaded);
    assertEquals(lat, loaded.lat, 0.0);
    assertEquals(lon, loaded.lon, 0.0);
    assertEquals("Home", loaded.name);
    assertEquals("My Places", loaded.categoryName);
    assertEquals(color, loaded.color);
    assertEquals("ic_bookmark_food", loaded.iconResName);
    assertTrue(loaded.routeTo);

    FavoriteBookmarkWidget.saveBookmarkPref(context, 7, 0.0, 0.0, "Null Island", "Ocean", 0, "", false);
    final FavoriteBookmarkWidget.SavedBookmark zeroLoaded = FavoriteBookmarkWidget.loadBookmarkPref(context, 7);
    assertNotNull(zeroLoaded);
    assertEquals(0.0, zeroLoaded.lat, 0.0);
    assertEquals(0.0, zeroLoaded.lon, 0.0);
    assertFalse(zeroLoaded.routeTo);
  }

  @Test
  public void unconfiguredWidgetReturnsNull()
  {
    final Context context = createContextWithPrefs(new HashMap<>());
    assertNull(FavoriteBookmarkWidget.loadBookmarkPref(context, 99));
  }

  @Test
  public void onDeletedClearsAllStoredKeys()
  {
    final Map<String, Object> store = new HashMap<>();
    final Context context = createContextWithPrefs(store);

    FavoriteBookmarkWidget.saveBookmarkPref(context, 12, 48.8566, 2.3522, "Paris", "Trips", 0xFF3C8CE7,
                                            "ic_bookmark_hotel", true);
    assertNotNull(FavoriteBookmarkWidget.loadBookmarkPref(context, 12));

    new FavoriteBookmarkWidget().onDeleted(context, new int[] {12});
    assertNull(FavoriteBookmarkWidget.loadBookmarkPref(context, 12));
    assertEquals(0, store.size());
  }

  @Test
  public void populateClickIntentForConfiguredWidgetSetsBookmarkExtrasAndRouteFlag()
  {
    final Intent routeIntent = mock(Intent.class);
    final FavoriteBookmarkWidget.SavedBookmark saved = new FavoriteBookmarkWidget.SavedBookmark(
        37.7749, -122.4194, "Home", "My Places", 0xFFE51B23, "ic_bookmark_none", true);

    FavoriteBookmarkWidget.populateClickIntent(routeIntent, 55, saved, true);

    verify(routeIntent).putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_LAT, 37.7749);
    verify(routeIntent).putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_LON, -122.4194);
    verify(routeIntent).putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_NAME, "Home");
    verify(routeIntent).putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_CATEGORY, "My Places");
    verify(routeIntent).putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_ROUTE, true);
    verifyNoMoreInteractions(routeIntent);

    final Intent viewIntent = mock(Intent.class);
    FavoriteBookmarkWidget.populateClickIntent(viewIntent, 55, saved, false);

    verify(viewIntent).putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_LAT, 37.7749);
    verify(viewIntent).putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_LON, -122.4194);
    verify(viewIntent).putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_NAME, "Home");
    verify(viewIntent).putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_CATEGORY, "My Places");
    verify(viewIntent).putExtra(MwmActivity.EXTRA_WIDGET_BOOKMARK_ROUTE, false);
    verifyNoMoreInteractions(viewIntent);
  }

  @Test
  public void populateClickIntentForUnconfiguredWidgetIncludesWidgetId()
  {
    final Intent intent = mock(Intent.class);

    FavoriteBookmarkWidget.populateClickIntent(intent, 55, null, true);

    verify(intent).putExtra(AppWidgetManager.EXTRA_APPWIDGET_ID, 55);
    verifyNoMoreInteractions(intent);
  }
}
