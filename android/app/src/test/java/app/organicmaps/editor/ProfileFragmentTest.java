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
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import org.junit.After;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.Robolectric;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.android.controller.ActivityController;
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
    protected static OsmOAuth.Profile nativeGetOsmProfile(String token)
    {
      requests++;
      requestedOnMain = Looper.myLooper() == Looper.getMainLooper();
      return new OsmOAuth.Profile("Renamed", 42);
    }
  }

  private ActivityController<AppCompatActivity> mHost;
  private final ProfileFragment mFragment = new ProfileFragment();
  private NetworkPolicy.NetworkPolicyListener mConsent;

  @Before
  public void openProfile()
  {
    mHost = Robolectric.buildActivity(AppCompatActivity.class);
    final AppCompatActivity activity = mHost.get();
    activity.setTheme(R.style.MwmTheme);
    mHost.setup();
    OsmOAuth.init(activity.getSharedPreferences("profile", Context.MODE_PRIVATE));
    OsmOAuth.setAuthorization("test", new OsmOAuth.Profile("Mapper", 7));
    OsmShadow.requests = 0;
    try (var policy = mockStatic(NetworkPolicy.class))
    {
      policy.when(() -> NetworkPolicy.checkNetworkPolicy(any(), any(), any())).thenAnswer(call -> {
        assertTrue(Looper.getMainLooper().isCurrentThread());
        mConsent = call.getArgument(2);
        return null;
      });
      activity.getSupportFragmentManager().beginTransaction().add(android.R.id.content, mFragment).commitNow();
    }
  }

  @After
  public void closeProfile()
  {
    mHost.close();
  }

  @Test
  public void delayedConsentUpdatesProfileAndCacheOffTheClickThread() throws Exception
  {
    final TextView label = mFragment.requireView().findViewById(R.id.user_sent_edits);
    final TextView name = mFragment.requireView().findViewById(R.id.user_profile_name);
    assertTrue(name.isShown());
    assertEquals("Mapper", name.getText().toString());
    assertTrue(label.isShown());
    assertEquals("7", label.getText().toString());
    assertEquals(0, OsmShadow.requests);
    mConsent.onResult(true);
    ThreadPool.getWorker().submit(() -> {}).get(5, TimeUnit.SECONDS);
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    assertFalse(OsmShadow.requestedOnMain);
    assertEquals(1, OsmShadow.requests);
    assertEquals("Renamed", OsmOAuth.getUsername());
    assertEquals("Renamed", name.getText().toString());
    assertEquals(42, OsmOAuth.getCachedChangesetsCount());
    assertEquals("42", label.getText().toString());
  }

  @Test
  public void logoutCancelsQueuedRequests() throws Exception
  {
    final CountDownLatch hold = new CountDownLatch(1);
    ThreadPool.getWorker().submit(() -> hold.await(5, TimeUnit.SECONDS));
    try
    {
      mConsent.onResult(true);
      OsmOAuth.clearAuthorization();
    }
    finally
    {
      hold.countDown();
    }
    ThreadPool.getWorker().submit(() -> {}).get(5, TimeUnit.SECONDS);
    assertEquals(0, OsmShadow.requests);
    assertEquals("", OsmOAuth.getUsername());
    assertEquals(0, OsmOAuth.getCachedChangesetsCount());
  }
}
