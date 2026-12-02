package app.organicmaps.sdk.search;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertSame;
import static org.junit.Assert.assertTrue;

import android.os.Looper;
import java.lang.reflect.Method;
import org.junit.After;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.Shadows;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.LooperMode;

@RunWith(RobolectricTestRunner.class)
@Config(sdk = 35)
@LooperMode(LooperMode.Mode.PAUSED)
public class SearchEngineCallbackTest
{
  private final SearchEngine mEngine = SearchEngine.INSTANCE;

  private void begin(String query, long timestamp) throws Exception
  {
    Method method = SearchEngine.class.getDeclaredMethod("beginSearch", String.class, long.class);
    method.setAccessible(true);
    method.invoke(mEngine, query, timestamp);
  }

  @After
  public void reset() throws Exception
  {
    Method method = SearchEngine.class.getDeclaredMethod("clearResults");
    method.setAccessible(true);
    method.invoke(mEngine);
    Shadows.shadowOf(Looper.getMainLooper()).idle();
  }

  @Test
  public void queuedOldResultsCannotReplaceNewQueryCache() throws Exception
  {
    begin("old", 1);
    Thread callback = new Thread(() -> {
      mEngine.onResultsUpdate(new SearchResult[0], 1);
      mEngine.onResultsEnd(1);
    });
    callback.start();
    callback.join();
    begin("new", 2);
    Shadows.shadowOf(Looper.getMainLooper()).idle();
    assertNull(mEngine.getCachedResults());
    assertEquals("new", mEngine.getCachedSearchBarQuery());
    assertTrue(mEngine.isSearchRunning());
  }

  @Test
  public void partialResultsKeepRunningStateUntilMatchingEnd() throws Exception
  {
    begin("query", 2);
    SearchResult[] results = new SearchResult[0];
    mEngine.onResultsUpdate(results, 2);
    assertSame(results, mEngine.getCachedResults());
    assertTrue(mEngine.isSearchRunning());
    mEngine.onResultsEnd(1);
    assertTrue(mEngine.isSearchRunning());
    mEngine.onResultsEnd(2);
    assertFalse(mEngine.isSearchRunning());
    assertSame(results, mEngine.getCachedResults());
  }

  @Test
  public void invalidationRejectsAlreadyQueuedCallbacks() throws Exception
  {
    begin("query", 1);
    reset();
    mEngine.onResultsUpdate(new SearchResult[0], 1);
    mEngine.onResultsEnd(1);
    assertNull(mEngine.getCachedResults());
    assertNull(mEngine.getCachedSearchBarQuery());
    assertFalse(mEngine.isSearchRunning());
  }
}
