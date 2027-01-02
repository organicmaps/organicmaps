package app.organicmaps.car.util;

import android.annotation.SuppressLint;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.util.Base64;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.RestrictTo;
import app.organicmaps.sdk.util.log.Logger;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;
import java.util.Objects;

@RestrictTo(RestrictTo.Scope.LIBRARY)
public final class CarPreferences
{
  private static final String TAG = CarPreferences.class.getSimpleName();
  private static final String LAST_REQUEST = "LastAttemptDigest";

  private CarPreferences() {}

  @NonNull
  static SharedPreferences get(@NonNull Context context)
  {
    return context.getSharedPreferences("ANDROID_AUTO_PREFERENCES_FILE_KEY", Context.MODE_PRIVATE);
  }

  public static void onSessionEnded(@NonNull Context context)
  {
    // The same destination can start a different trip after a clean session end.
    get(context).edit().remove(LAST_REQUEST).apply();
  }

  public static boolean isRepeatedRequest(@NonNull Context context, @NonNull Intent intent)
  {
    final String recorded = get(context).getString(LAST_REQUEST, null);
    // The host can repeat a request long after dispatch. An unclean disconnect can also leave the same
    // destination in the next trip indistinguishable from a replay.
    return recorded != null && recorded.equals(requestDigest(intent));
  }

  @SuppressLint("ApplySharedPref")
  public static void recordRequest(@NonNull Context context, @Nullable Intent intent)
  {
    final SharedPreferences prefs = get(context);
    final String digest = intent == null ? null : requestDigest(intent);
    if (Objects.equals(digest, prefs.getString(LAST_REQUEST, null)))
      return;
    // Finish the write before dispatch so a crashing request cannot keep restarting the process.
    if (!prefs.edit().putString(LAST_REQUEST, digest).commit())
      Logger.w(TAG, "Could not persist the car request state");
  }

  @Nullable
  private static String requestDigest(@NonNull Intent intent)
  {
    if (intent.getData() == null || intent.getAction() == null)
      return null;
    try
    {
      // Dispatch can crash before the route or search is saved. Do not persist the destination itself.
      final MessageDigest hash = MessageDigest.getInstance("SHA-256");
      hash.update(intent.getAction().getBytes(StandardCharsets.UTF_8));
      hash.update((byte) 0);
      return Base64.encodeToString(hash.digest(intent.getDataString().getBytes(StandardCharsets.UTF_8)),
                                   Base64.NO_WRAP);
    }
    catch (NoSuchAlgorithmException e)
    {
      throw new AssertionError(e);
    }
  }
}
