package app.organicmaps.settings;

import android.content.Context;
import android.content.SharedPreferences;
import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;

@Keep
public final class AndroidSecretStorage
{
  private static final String PREFS_NAME = "storage_profile_secrets";
  @Nullable
  private static Context sAppContext;

  private AndroidSecretStorage() {}

  public static void init(@NonNull Context context)
  {
    sAppContext = context.getApplicationContext();
  }

  @Nullable
  private static SharedPreferences getPrefs()
  {
    return sAppContext != null ? sAppContext.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE) : null;
  }

  @Keep
  public static boolean saveSecret(@NonNull String key, @NonNull String secret)
  {
    SharedPreferences prefs = getPrefs();
    if (prefs == null)
      return false;

    String encrypted = ProfileCryptoHelper.encrypt(secret);
    prefs.edit().putString(key, encrypted).apply();
    return true;
  }

  @NonNull
  @Keep
  public static String loadSecret(@NonNull String key)
  {
    SharedPreferences prefs = getPrefs();
    if (prefs == null)
      return "";

    String encrypted = prefs.getString(key, "");
    return ProfileCryptoHelper.decrypt(encrypted);
  }

  @Keep
  public static void deleteSecret(@NonNull String key)
  {
    SharedPreferences prefs = getPrefs();
    if (prefs != null)
      prefs.edit().remove(key).apply();
  }
}
