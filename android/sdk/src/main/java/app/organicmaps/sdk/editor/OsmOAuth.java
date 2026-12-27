package app.organicmaps.sdk.editor;

import android.content.SharedPreferences;
import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.Size;
import androidx.annotation.WorkerThread;

public final class OsmOAuth
{
  private OsmOAuth() {}

  @SuppressWarnings("NotNullFieldNotInitialized")
  @NonNull
  private static SharedPreferences mPrefs;

  private static final String PREF_OSM_TOKEN = "OsmToken"; // Unused after migration from OAuth1 to OAuth2
  private static final String PREF_OSM_SECRET = "OsmSecret"; // Unused after migration from OAuth1 to OAuth2
  private static final String PREF_OSM_USERNAME = "OsmUsername";
  private static final String PREF_OSM_CHANGESETS_COUNT = "OsmChangesetsCount";
  private static final String PREF_OSM_OAUTH2_TOKEN = "OsmOAuth2Token";

  public static void init(@NonNull SharedPreferences prefs)
  {
    mPrefs = prefs;
  }

  public static boolean isAuthorized()
  {
    return mPrefs.contains(PREF_OSM_OAUTH2_TOKEN);
  }

  public static boolean containsOAuth1Credentials()
  {
    return mPrefs.contains(PREF_OSM_TOKEN) && mPrefs.contains(PREF_OSM_SECRET);
  }

  public static void clearOAuth1Credentials()
  {
    mPrefs.edit().remove(PREF_OSM_TOKEN).remove(PREF_OSM_SECRET).apply();
  }

  public static String getAuthToken()
  {
    return mPrefs.getString(PREF_OSM_OAUTH2_TOKEN, "");
  }

  public static String getUsername()
  {
    return mPrefs.getString(PREF_OSM_USERNAME, "");
  }

  @Keep
  public record Profile(@NonNull String username, int changesets)
  {}

  public static synchronized void setAuthorization(@NonNull String token, @Nullable Profile profile)
  {
    final SharedPreferences.Editor editor = mPrefs.edit().putString(PREF_OSM_OAUTH2_TOKEN, token);
    if (profile != null)
      editor.putString(PREF_OSM_USERNAME, profile.username()).putInt(PREF_OSM_CHANGESETS_COUNT, profile.changesets());
    else if (!token.equals(getAuthToken()))
      editor.remove(PREF_OSM_USERNAME).remove(PREF_OSM_CHANGESETS_COUNT);
    editor.apply();
  }

  public static synchronized void clearAuthorization()
  {
    mPrefs.edit()
        .remove(PREF_OSM_TOKEN)
        .remove(PREF_OSM_SECRET)
        .remove(PREF_OSM_USERNAME)
        .remove(PREF_OSM_CHANGESETS_COUNT)
        .remove(PREF_OSM_OAUTH2_TOKEN)
        .apply();
  }

  @NonNull
  public static String getHistoryUrl()
  {
    return nativeGetHistoryUrl(getUsername());
  }

  @NonNull
  public static String getNotesUrl()
  {
    return nativeGetNotesUrl(getUsername());
  }

  @NonNull
  public static native String nativeGetOAuth2Url();

  public static final int AUTH_SUCCESS = 0;
  public static final int AUTH_INVALID_CREDENTIALS = 1;
  public static final int AUTH_NETWORK_ERROR = 2;
  public static final int AUTH_FAILURE = 3;

  /** Returns an AUTH_* result and writes the token to outToken[0] only on success. */
  @WorkerThread
  public static native int nativeAuthWithPassword(String login, String password, @NonNull @Size(1) String[] outToken);

  /**
   * @return string with OAuth2 token
   */
  @WorkerThread
  @Nullable
  public static native String nativeAuthWithOAuth2Code(String oauth2code);

  @WorkerThread
  @Nullable
  public static native Profile nativeGetOsmProfile(@NonNull String token);

  @NonNull
  public static native String nativeGetHistoryUrl(String user);

  @NonNull
  public static native String nativeGetNotesUrl(String user);

  public static int getCachedChangesetsCount()
  {
    return mPrefs.getInt(PREF_OSM_CHANGESETS_COUNT, 0);
  }

  @WorkerThread
  public static boolean refreshProfile(@NonNull String token)
  {
    // Logout can happen while waiting for the worker or while the request is in flight.
    if (!token.equals(getAuthToken()))
      return false;
    final Profile profile = nativeGetOsmProfile(token);
    if (profile == null)
      return false;

    synchronized (OsmOAuth.class)
    {
      if (!token.equals(getAuthToken()))
        return false;
      setAuthorization(token, profile);
      return true;
    }
  }
}
