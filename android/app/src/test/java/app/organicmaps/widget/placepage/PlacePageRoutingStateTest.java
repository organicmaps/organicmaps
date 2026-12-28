package app.organicmaps.widget.placepage;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;
import static org.mockito.ArgumentMatchers.any;
import static org.mockito.Mockito.CALLS_REAL_METHODS;
import static org.mockito.Mockito.doAnswer;
import static org.mockito.Mockito.doNothing;
import static org.mockito.Mockito.doReturn;
import static org.mockito.Mockito.mock;
import static org.mockito.Mockito.mockStatic;
import static org.mockito.Mockito.never;
import static org.mockito.Mockito.spy;
import static org.mockito.Mockito.times;
import static org.mockito.Mockito.verify;
import static org.mockito.Mockito.when;
import static org.mockito.Mockito.withSettings;

import androidx.annotation.Nullable;
import androidx.fragment.app.FragmentActivity;
import androidx.lifecycle.MutableLiveData;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.bookmarks.data.RoadWarningMarkType;
import app.organicmaps.sdk.bookmarks.data.Track;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.widget.placepage.PlacePageButtons.ButtonType;
import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.List;
import org.junit.Test;
import org.mockito.ArgumentCaptor;
import org.mockito.MockedStatic;

public class PlacePageRoutingStateTest
{
  @Test
  public void trackSessionsDoNotOfferStaleRoadAvoidanceOrStopRemoval() throws ReflectiveOperationException
  {
    final RoutingController routing = mock(RoutingController.class);
    try (MockedStatic<RoutingController> singleton = mockStatic(RoutingController.class))
    {
      singleton.when(RoutingController::get).thenReturn(routing);
      final MapObject point = mock(MapObject.class);
      when(point.getRoadWarningMarkType()).thenReturn(RoadWarningMarkType.TOLL);
      assertEquals(List.of(ButtonType.ROUTE_AVOID_TOLL), buttons(point));
      when(point.getRoadWarningMarkType()).thenReturn(RoadWarningMarkType.UNKNOWN);
      when(routing.isRoutePoint(point)).thenReturn(true);
      assertEquals(List.of(ButtonType.ROUTE_REMOVE), buttons(point));
      when(routing.isFollowingTrack()).thenReturn(true);
      for (RoadWarningMarkType warning : List.of(RoadWarningMarkType.TOLL, RoadWarningMarkType.UNKNOWN))
      {
        when(point.getRoadWarningMarkType()).thenReturn(warning);
        assertEquals(List.of(ButtonType.ROUTE_FROM, ButtonType.BOOKMARK_SAVE, ButtonType.ROUTE_TO), buttons(point));
      }
    }
  }

  @Test
  public void trackPageOffersNavigateUnlessNavigating() throws ReflectiveOperationException
  {
    final RoutingController routing = mock(RoutingController.class);
    try (MockedStatic<RoutingController> singleton = mockStatic(RoutingController.class))
    {
      singleton.when(RoutingController::get).thenReturn(routing);
      final Track track = mock(Track.class);
      when(track.isTrack()).thenReturn(true);
      when(track.getRoadWarningMarkType()).thenReturn(RoadWarningMarkType.UNKNOWN);
      assertEquals(List.of(ButtonType.ROUTE_FROM, ButtonType.BOOKMARK_SAVE, ButtonType.ROUTE_TO,
                           ButtonType.TRACK_NAVIGATE, ButtonType.TRACK_DELETE),
                   buttons(track));
      when(routing.isNavigating()).thenReturn(true);
      assertEquals(
          List.of(ButtonType.ROUTE_FROM, ButtonType.BOOKMARK_SAVE, ButtonType.ROUTE_TO, ButtonType.TRACK_DELETE),
          buttons(track));

      when(track.isRelationTrack()).thenReturn(true);
      assertEquals(List.of(ButtonType.ROUTE_FROM, ButtonType.BOOKMARK_SAVE, ButtonType.ROUTE_TO), buttons(track));

      when(routing.isNavigating()).thenReturn(false);
      when(routing.isPlanning()).thenReturn(true);
      when(routing.isStopPointAllowed()).thenReturn(true);
      assertEquals(List.of(ButtonType.ROUTE_FROM, ButtonType.ROUTE_ADD, ButtonType.BOOKMARK_SAVE,
                           ButtonType.TRACK_NAVIGATE, ButtonType.ROUTE_TO),
                   buttons(track));
    }
  }

  @Test
  public void downloadLeadsOnlyRegularPages() throws ReflectiveOperationException
  {
    final RoutingController routing = mock(RoutingController.class);
    final CountryItem country = new CountryItem("Liechtenstein");
    try (MockedStatic<RoutingController> singleton = mockStatic(RoutingController.class))
    {
      singleton.when(RoutingController::get).thenReturn(routing);
      final MapObject point = mock(MapObject.class);
      when(point.getRoadWarningMarkType()).thenReturn(RoadWarningMarkType.UNKNOWN);
      assertEquals(List.of(ButtonType.DOWNLOAD, ButtonType.ROUTE_FROM, ButtonType.BOOKMARK_SAVE, ButtonType.ROUTE_TO),
                   buttons(point, country));
      when(point.getRoadWarningMarkType()).thenReturn(RoadWarningMarkType.TOLL);
      assertEquals(List.of(ButtonType.ROUTE_AVOID_TOLL), buttons(point, country));
      when(point.getRoadWarningMarkType()).thenReturn(RoadWarningMarkType.UNKNOWN);
      when(routing.isRoutePoint(point)).thenReturn(true);
      assertEquals(List.of(ButtonType.ROUTE_REMOVE), buttons(point, country));
      when(routing.isRoutePoint(point)).thenReturn(false);
      when(point.isTrackRecording()).thenReturn(true);
      assertEquals(List.of(ButtonType.TRACK_RECORDING_DELETE, ButtonType.TRACK_RECORDING_SAVE),
                   buttons(point, country));
    }
  }

  @Test
  public void downloadLeavesTheBarOnceTheMapIsOnDisk() throws ReflectiveOperationException
  {
    final RoutingController routing = mock(RoutingController.class);
    try (MockedStatic<RoutingController> singleton = mockStatic(RoutingController.class))
    {
      singleton.when(RoutingController::get).thenReturn(routing);
      final MapObject point = mock(MapObject.class);
      when(point.getRoadWarningMarkType()).thenReturn(RoadWarningMarkType.UNKNOWN);
      for (int installed : List.of(CountryItem.STATUS_DONE, CountryItem.STATUS_UPDATABLE))
      {
        final CountryItem country = spy(new CountryItem("Liechtenstein"));
        country.status = CountryItem.STATUS_PROGRESS;
        country.mapStatus = CountryItem.STATUS_PROGRESS;
        final PlacePageViewModel viewModel = mock(PlacePageViewModel.class);
        final PlacePageController controller = controller(viewModel);
        doAnswer(invocation -> PlacePageController.isDownloadAvailable(country) ? country : null)
            .when(controller)
            .getDownloadableCountry();
        doReturn(mock(FragmentActivity.class)).when(controller).requireActivity();
        setField(controller, "mMapObject", point);
        final Method statusChanged =
            PlacePageController.class.getDeclaredMethod("onDownloadStatusChanged", CountryItem.class);
        statusChanged.setAccessible(true);

        // The map still downloads: only the button is refreshed.
        doNothing().when(country).update();
        statusChanged.invoke(controller, country);
        verify(viewModel).setDownloadCountry(country);
        verify(viewModel, never()).setCurrentButtons(any());

        // The map is on disk and its terrain still downloads.
        doAnswer(invocation -> {
          country.mapStatus = installed;
          return null;
        })
            .when(country)
            .update();
        statusChanged.invoke(controller, country);
        verify(viewModel).setDownloadCountry(null);
        final List<ButtonType> buttons = List.of(ButtonType.ROUTE_FROM, ButtonType.BOOKMARK_SAVE, ButtonType.ROUTE_TO);
        verify(viewModel).setCurrentButtons(buttons);
        assertTrue(PlacePageButtons.isPrimary(ButtonType.ROUTE_TO, buttons, false));
      }
    }
  }

  @Test
  public void downloadWheelFollowsTheMapAlone() throws ReflectiveOperationException
  {
    final CountryItem country = new CountryItem("Montenegro");
    country.status = CountryItem.STATUS_PROGRESS;
    country.mapStatus = CountryItem.STATUS_PROGRESS;
    final PlacePageViewModel viewModel = mock(PlacePageViewModel.class);
    when(viewModel.getDownloadCountry()).thenReturn(new MutableLiveData<>(country));
    // The storage callback is a field initializer, so the constructor has to run.
    final PlacePageController controller =
        mock(PlacePageController.class, withSettings().useConstructor().defaultAnswer(CALLS_REAL_METHODS));
    setField(controller, "mViewModel", viewModel);
    final Field field = PlacePageController.class.getDeclaredField("mStorageCallback");
    field.setAccessible(true);
    final MapManager.StorageCallback callback = (MapManager.StorageCallback) field.get(controller);

    callback.onProgress(country.id, new MapManager.Progress(16, 32, 0, 41));
    assertEquals(47.5f, country.mapProgress, 0.01f);
    assertEquals(73, country.bytesToDownload);
    verify(viewModel).setDownloadCountry(country);

    // The map is complete with its terrain still queued: the wheel is full when the button leaves.
    callback.onProgress(country.id, new MapManager.Progress(32, 32, 0, 41));
    assertEquals(95.0f, country.mapProgress, 0.01f);
    verify(viewModel, times(2)).setDownloadCountry(country);

    // Terrain bytes alone change neither the wheel nor the size.
    callback.onProgress(country.id, new MapManager.Progress(32, 32, 20, 41));
    verify(viewModel, times(2)).setDownloadCountry(country);
  }

  private static List<ButtonType> buttons(MapObject point) throws ReflectiveOperationException
  {
    return buttons(point, null);
  }

  private static void setField(PlacePageController controller, String name, Object value)
      throws ReflectiveOperationException
  {
    final Field field = PlacePageController.class.getDeclaredField(name);
    field.setAccessible(true);
    field.set(controller, value);
  }

  private static PlacePageController controller(PlacePageViewModel viewModel) throws ReflectiveOperationException
  {
    final PlacePageController controller = mock(PlacePageController.class, CALLS_REAL_METHODS);
    setField(controller, "mViewModel", viewModel);
    // The phone's pp_buttons_max.
    setField(controller, "mMaxButtons", 4);
    return controller;
  }

  private static List<ButtonType> buttons(MapObject point, @Nullable CountryItem downloadCountry)
      throws ReflectiveOperationException
  {
    final PlacePageViewModel viewModel = mock(PlacePageViewModel.class);
    final PlacePageController controller = controller(viewModel);
    doReturn(downloadCountry).when(controller).getDownloadableCountry();
    final Method update =
        PlacePageController.class.getDeclaredMethod("updateButtons", MapObject.class, boolean.class, boolean.class);
    update.setAccessible(true);
    update.invoke(controller, point, false, true);
    @SuppressWarnings("unchecked")
    final ArgumentCaptor<List<ButtonType>> captor = ArgumentCaptor.forClass(List.class);
    verify(viewModel).setCurrentButtons(captor.capture());
    final List<ButtonType> buttons = captor.getValue();
    verify(viewModel).setDownloadCountry(buttons.contains(ButtonType.DOWNLOAD) ? downloadCountry : null);
    return buttons;
  }
}
