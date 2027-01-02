package app.organicmaps.widget.placepage;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.ArgumentMatchers.eq;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.when;
import static org.robolectric.Shadows.shadowOf;

import android.app.Application;
import android.content.Context;
import android.os.Looper;
import android.view.ContextThemeWrapper;
import android.view.LayoutInflater;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.TextView;
import app.organicmaps.R;
import app.organicmaps.downloader.MapManagerHelper;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.editor.Editor;
import app.organicmaps.sdk.routing.RoutingController;
import java.util.List;
import org.junit.Before;
import org.junit.Test;
import org.junit.runner.RunWith;
import org.mockito.ArgumentCaptor;
import org.robolectric.RobolectricTestRunner;
import org.robolectric.RuntimeEnvironment;
import org.robolectric.annotation.Config;
import org.robolectric.annotation.Implementation;
import org.robolectric.annotation.Implements;

@RunWith(RobolectricTestRunner.class)
@Config(application = Application.class, sdk = 34,
        shadows = {PlacePageMapActionsTest.Maps.class, PlacePageMapActionsTest.Editing.class})
public class PlacePageMapActionsTest
{
  @Implements(MapManager.class)
  public static class Maps
  {
    static String id;
    static int status;
    static boolean current;
    static MapManager.StorageCallback callback;

    @Implementation
    protected static String nativeGetRoot()
    {
      return "World";
    }
    @Implementation
    protected static String nativeGetSelectedCountry()
    {
      return id;
    }
    @Implementation
    protected static boolean nativeHasLatestVersion(String country)
    {
      return current;
    }
    @Implementation
    protected static void nativeGetAttributes(CountryItem item)
    {
      item.status = status;
      item.present = status != CountryItem.STATUS_DOWNLOADABLE;
      item.name = "Region " + item.id;
    }
    @Implementation
    protected static int nativeSubscribe(MapManager.StorageCallback listener)
    {
      assertNull(callback);
      callback = listener;
      return 1;
    }
    @Implementation
    protected static void nativeUnsubscribe(int slot)
    {
      callback = null;
    }
  }

  @Implements(Editor.class)
  public static class Editing
  {
    static boolean needsMap;
    static boolean editable;

    @Implementation
    protected static void __staticInitializer__()
    {}
    @Implementation
    protected static boolean nativeShouldShowEditPlace()
    {
      return true;
    }
    @Implementation
    protected static boolean nativeShouldShowAddBusiness()
    {
      return true;
    }
    @Implementation
    protected static boolean nativeShouldShowAddPlace()
    {
      return false;
    }
    @Implementation
    protected static boolean nativeCanEditPlace()
    {
      return editable;
    }
    @Implementation
    protected static boolean nativeNeedsMapForEditing()
    {
      return needsMap;
    }
    @Implementation
    protected static void nativeRefreshPlaceAfterMapUpdate()
    {
      editable = true;
      needsMap = false;
    }
  }

  private View mPage;
  private TextView mUpdate;
  private TextView mDescription;
  private PlacePageMapActions mActions;

  @Before
  public void setUp()
  {
    Maps.id = "A";
    Maps.status = CountryItem.STATUS_UPDATABLE;
    Maps.current = false;
    Maps.callback = null;
    Editing.needsMap = true;
    Editing.editable = false;
    final Context context = new ContextThemeWrapper(RuntimeEnvironment.getApplication(), R.style.MwmTheme);
    mPage = LayoutInflater.from(context).inflate(R.layout.place_page, new FrameLayout(context), false);
    mUpdate = mPage.findViewById(R.id.update_map_for_editing);
    mDescription = mPage.findViewById(R.id.update_map_description);
    mActions = new PlacePageMapActions(mPage, v -> {});
  }

  @Test
  public void onlyMapAgeReplacesTheEditorActions()
  {
    mActions.refresh();
    assertEquals(View.GONE, mPage.findViewById(R.id.tv__place_editor).getVisibility());
    assertEquals(View.GONE, mPage.findViewById(R.id.tv__add_organisation).getVisibility());
    assertEquals(View.VISIBLE, mUpdate.getVisibility());
    assertTrue(mDescription.getText().toString().contains("Region A"));

    // Selecting an obsolete feature in the same region must not offer an update.
    Editing.needsMap = false;
    mActions.refresh();
    assertEquals(View.GONE, mUpdate.getVisibility());
    assertEquals(View.GONE, mDescription.getVisibility());
    assertEquals(View.VISIBLE, mPage.findViewById(R.id.tv__place_editor).getVisibility());
    assertFalse(mPage.findViewById(R.id.tv__place_editor).isEnabled());

    // A recent version may still allow editing when a newer one is available.
    Editing.editable = true;
    mActions.refresh();
    assertEquals(View.GONE, mUpdate.getVisibility());
    assertTrue(mPage.findViewById(R.id.tv__add_organisation).isEnabled());
  }

  @Test
  public void routingHidesTheEntireContributionSection()
  {
    mActions.refresh();
    try (var routing = mockStatic(RoutingController.class))
    {
      final RoutingController controller = mock(RoutingController.class);
      routing.when(RoutingController::get).thenReturn(controller);
      when(controller.isPlanning()).thenReturn(true);
      mActions.refresh();
      assertEquals(View.GONE, mPage.findViewById(R.id.edit_top_space).getVisibility());
      assertEquals(View.GONE, mUpdate.getVisibility());
      assertEquals(View.GONE, mDescription.getVisibility());
      assertNull(Maps.callback);
    }
  }

  @Test
  public void confirmationUpdatesOnlyTheOriginalRegion()
  {
    try (var downloads = mockStatic(MapManagerHelper.class))
    {
      mActions.refresh();
      mUpdate.performClick();
      final var accept = ArgumentCaptor.forClass(Runnable.class);
      downloads.verify(() -> MapManagerHelper.warnOn3gUpdate(any(), eq("A"), accept.capture()));
      Maps.id = "B";
      mActions.refresh();
      assertTrue(mDescription.getText().toString().contains("Region B"));
      accept.getValue().run();
      downloads.verify(() -> MapManagerHelper.startUpdate(any(), eq("A")));
    }
  }

  @Test
  public void cancelRetryAndMapCompletionRefreshTheSamePage()
  {
    mActions.refresh();
    changeStatus(CountryItem.STATUS_ENQUEUED);
    assertFalse(mUpdate.isEnabled());
    assertEquals(View.VISIBLE, mPage.findViewById(R.id.downloader_status_frame).getVisibility());
    changeStatus(CountryItem.STATUS_UPDATABLE);
    assertTrue(mUpdate.isEnabled());
    assertEquals(View.GONE, mPage.findViewById(R.id.downloader_status_frame).getVisibility());

    changeStatus(CountryItem.STATUS_FAILED);
    assertEquals(mUpdate.getContext().getText(R.string.downloader_retry), mUpdate.getText());
    try (var downloads = mockStatic(MapManagerHelper.class))
    {
      mUpdate.performClick();
      downloads.verify(() -> MapManagerHelper.warn3gAndRetry(any(), eq("A"), eq(null)));
    }
    changeStatus(CountryItem.STATUS_APPLYING);
    assertFalse(mUpdate.isEnabled());

    // Terrain is still in progress when the regional map becomes usable.
    Maps.current = true;
    changeStatus(CountryItem.STATUS_PROGRESS);
    assertTrue(Editing.editable);
    mActions.refresh();
    assertEquals(View.GONE, mUpdate.getVisibility());
    assertTrue(mPage.findViewById(R.id.tv__place_editor).isEnabled());
  }

  @Test
  public void missingMapKeepsPreviewDownloadAndDropsLateCallbacks()
  {
    Maps.status = CountryItem.STATUS_DOWNLOADABLE;
    mActions.refresh();
    assertEquals(View.GONE, mUpdate.getVisibility());
    assertEquals(View.VISIBLE, mPage.findViewById(R.id.downloader_status_frame).getVisibility());
    Maps.callback.onStatusChanged(List.of(new MapManager.StorageCallbackData("A", CountryItem.STATUS_DONE, 0, true)));
    mActions.detach();
    Maps.current = true;
    shadowOf(Looper.getMainLooper()).idle();
    assertNull(Maps.callback);
    assertFalse(Editing.editable);

    // On return the download may have finished while the page was stopped.
    Maps.status = CountryItem.STATUS_DONE;
    mActions.refresh();
    assertTrue(Editing.editable);
  }

  private void changeStatus(int status)
  {
    Maps.status = status;
    Maps.callback.onStatusChanged(List.of(new MapManager.StorageCallbackData(Maps.id, status, 0, true)));
    shadowOf(Looper.getMainLooper()).idle();
  }
}
