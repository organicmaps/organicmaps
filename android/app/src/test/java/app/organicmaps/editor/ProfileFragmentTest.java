package app.organicmaps.editor;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.mockStatic;

import android.app.Application;
import android.content.Context;
import android.os.Looper;
import android.widget.TextView;
import androidx.appcompat.app.AppCompatActivity;
import app.organicmaps.R;
import app.organicmaps.sdk.editor.OsmOAuth;
import app.organicmaps.sdk.util.NetworkPolicy;
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, shadows = ProfileFragmentTest.OsmShadow.class)
public class ProfileFragmentTest
{
  @Implements(value = OsmOAuth.class, isInAndroidSdk = false)
  public static class OsmShadow
  {
    static int requests;
    static boolean requestedOnMain;

    @Implementation
    protected static int nativeGetOsmChangesetsCount(String token)
    {
      requests++;
      requestedOnMain = Looper.myLooper() == Looper.getMainLooper();
      return 42;
    }
  }

  @Test
  public void delayedConsentUpdatesVisibleCountAndCacheOffTheClickThread() throws Exception
  {
    try (var host = Robolectric.buildActivity(AppCompatActivity.class); var policy = mockStatic(NetworkPolicy.class))
    {
      final AppCompatActivity activity = host.get();
      activity.setTheme(R.style.MwmTheme);
      host.setup();
      OsmOAuth.init(activity.getSharedPreferences("profile", Context.MODE_PRIVATE));
      OsmOAuth.setAuthorization("test", "Mapper");
      final var pending = new AtomicReference<NetworkPolicy.NetworkPolicyListener>();
      policy.when(() -> NetworkPolicy.checkNetworkPolicy(any(), any(), any())).thenAnswer(call -> {
        assertTrue(Looper.getMainLooper().isCurrentThread());
        pending.set(call.getArgument(2));
        return null;
      });

      final ProfileFragment fragment = new ProfileFragment();
      activity.getSupportFragmentManager().beginTransaction().add(android.R.id.content, fragment).commitNow();
      assertEquals(0, OsmShadow.requests);
      pending.get().onResult(true);
      ThreadPool.getWorker().submit(() -> {}).get(5, TimeUnit.SECONDS);
      Shadows.shadowOf(Looper.getMainLooper()).idle();
      assertFalse(OsmShadow.requestedOnMain);
      assertEquals(1, OsmShadow.requests);
      assertEquals(42, OsmOAuth.getCachedChangesetsCount());
      final TextView label = fragment.requireView().findViewById(R.id.user_sent_edits);
      assertEquals("42", label.getText().toString());
      OsmOAuth.clearAuthorization();
      assertEquals(0, OsmOAuth.getCachedChangesetsCount());
    }
  }
}
