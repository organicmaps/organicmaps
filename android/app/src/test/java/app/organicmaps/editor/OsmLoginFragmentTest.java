package app.organicmaps.editor;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import android.app.Application;
import android.content.Context;
import android.os.Bundle;
import android.os.Looper;
import android.widget.TextView;
import androidx.appcompat.app.AppCompatActivity;
import app.organicmaps.R;
import app.organicmaps.sdk.editor.OsmOAuth;
import app.organicmaps.sdk.util.concurrency.ThreadPool;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 34, application = Application.class, shadows = OsmLoginFragmentTest.OsmShadow.class)
public class OsmLoginFragmentTest
{
  @Implements(value = OsmOAuth.class, isInAndroidSdk = false)
  public static class OsmShadow
  {
    static int requests;
    static CountDownLatch reply;

    @Implementation
    protected static String nativeAuthWithOAuth2Code(String code) throws InterruptedException
    {
      reply.await(10, TimeUnit.SECONDS);
      return ++requests == 1 ? "token" : null;
    }

    @Implementation
    protected static OsmOAuth.Profile nativeGetOsmProfile(String token)
    {
      return new OsmOAuth.Profile("Mapper", 42);
    }

    @Implementation
    protected static int nativeAuthWithPassword(String login, String password, String[] token)
    {
      return OsmOAuth.AUTH_INVALID_CREDENTIALS;
    }
  }

  private static void awaitResult() throws Exception
  {
    ThreadPool.getWorker().submit(() -> {}).get(5, TimeUnit.SECONDS);
    Shadows.shadowOf(Looper.getMainLooper()).idle();
  }

  @Test
  public void invalidPasswordShowsTranslatedErrorAndAllowsRetry() throws Exception
  {
    try (var host = Robolectric.buildActivity(AppCompatActivity.class).setup())
    {
      final AppCompatActivity activity = host.get();
      activity.getSupportFragmentManager()
          .beginTransaction()
          .add(android.R.id.content, new OsmLoginFragment())
          .commitNow();
      activity.findViewById(R.id.login).performClick();
      awaitResult();
      final TextView error = activity.findViewById(R.id.tv_error);
      assertTrue(error.isShown());
      assertEquals(activity.getString(R.string.invalid_username_or_password), error.getText().toString());
      assertTrue(activity.findViewById(R.id.login).isEnabled());
    }
  }

  private static void openBrowserCallback(AppCompatActivity activity)
  {
    OsmShadow.requests = 0;
    OsmShadow.reply = new CountDownLatch(1);
    final Bundle args = new Bundle();
    args.putString(OsmLoginActivity.EXTRA_OAUTH2CODE, "code");
    final OsmLoginFragment login = new OsmLoginFragment();
    login.setArguments(args);
    activity.getSupportFragmentManager().beginTransaction().add(android.R.id.content, login).commitNow();
  }

  @Test
  public void rotationDuringSignInCompletesWithoutReusingTheCode() throws Exception
  {
    try (var host = Robolectric.buildActivity(AppCompatActivity.class).setup())
    {
      OsmOAuth.init(host.get().getSharedPreferences("login", Context.MODE_PRIVATE));
      OsmOAuth.setAuthorization("old-token", null);
      openBrowserCallback(host.get());
      host.recreate();
      OsmShadow.reply.countDown();
      awaitResult();
      assertEquals(1, OsmShadow.requests);
      assertEquals("token", OsmOAuth.getAuthToken());
      assertTrue(host.get().isFinishing());
    }
  }

  @Test
  public void restoredLoginDoesNotExchangeTheCompletedCodeAgain() throws Exception
  {
    final Bundle state = new Bundle();
    try (var host = Robolectric.buildActivity(AppCompatActivity.class).setup())
    {
      OsmOAuth.init(host.get().getSharedPreferences("login", Context.MODE_PRIVATE));
      openBrowserCallback(host.get());
      host.pause().stop().saveInstanceState(state);
      OsmShadow.reply.countDown();
      awaitResult();
      assertTrue(OsmOAuth.isAuthorized());
    }

    // A new activity from saved state has no retained ViewModel.
    try (var restored = Robolectric.buildActivity(AppCompatActivity.class).setup(state))
    {
      awaitResult();
      assertEquals(1, OsmShadow.requests);
      assertTrue(restored.get().isFinishing());
    }
  }
}
