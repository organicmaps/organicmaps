package app.organicmaps.sdk.search;

import android.content.Context;
import androidx.annotation.NonNull;
import app.organicmaps.sdk.util.Config;
import app.organicmaps.sdk.util.Language;
import java.util.ArrayList;
import java.util.List;
import org.chromium.base.ObserverList;

public final class SearchRecents
{
  private static final List<String> sRecents = new ArrayList<>();
  private static final ObserverList<Runnable> sChangeListeners = new ObserverList<>();

  private SearchRecents() {}

  public static void setEnabled(boolean enabled)
  {
    if (enabled == Config.isSearchHistoryEnabled())
      return;

    // Legacy history can contain titles saved while recording was disabled.
    Config.setSearchHistoryEnabled(enabled);
    clear();
  }

  public static void refresh()
  {
    sRecents.clear();
    if (Config.isSearchHistoryEnabled())
      nativeGetList(sRecents);
  }

  public static int getSize()
  {
    return sRecents.size();
  }

  public static String get(int position)
  {
    return sRecents.get(position);
  }

  public static boolean add(@NonNull String query, @NonNull Context context)
  {
    if (query.isEmpty() || !Config.isSearchHistoryEnabled())
      return false;

    nativeAdd(Language.getKeyboardLocale(context), query);
    refresh();
    notifyChanged();
    return true;
  }

  public static void clear()
  {
    nativeClear();
    sRecents.clear();
    notifyChanged();
  }

  private static void notifyChanged()
  {
    for (Runnable listener : sChangeListeners)
      listener.run();
  }

  public static void addChangeListener(@NonNull Runnable listener)
  {
    sChangeListeners.addObserver(listener);
  }

  public static void removeChangeListener(@NonNull Runnable listener)
  {
    sChangeListeners.removeObserver(listener);
  }

  private static native void nativeGetList(List<String> result);

  private static native void nativeAdd(String locale, String query);

  private static native void nativeClear();
}
