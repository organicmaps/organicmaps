package app.organicmaps.routing;

import static android.Manifest.permission.ACCESS_COARSE_LOCATION;
import static android.Manifest.permission.ACCESS_FINE_LOCATION;
import static android.Manifest.permission.POST_NOTIFICATIONS;
import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import android.app.Instrumentation;
import android.content.pm.ActivityInfo;
import android.content.res.Configuration;
import android.graphics.Rect;
import android.location.Location;
import android.location.LocationManager;
import android.os.Build;
import android.os.SystemClock;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;
import androidx.core.view.ViewCompat;
import androidx.lifecycle.Lifecycle;
import androidx.lifecycle.ViewModelProvider;
import androidx.test.core.app.ActivityScenario;
import androidx.test.platform.app.InstrumentationRegistry;
import androidx.test.runner.permission.PermissionRequester;
import app.organicmaps.MwmActivity;
import app.organicmaps.MwmApplication;
import app.organicmaps.R;
import app.organicmaps.maplayer.MapButtonsController;
import app.organicmaps.maplayer.MapButtonsViewModel;
import app.organicmaps.sdk.Framework;
import app.organicmaps.sdk.Map;
import app.organicmaps.sdk.Router;
import app.organicmaps.sdk.bookmarks.data.BookmarkCategory;
import app.organicmaps.sdk.bookmarks.data.BookmarkManager;
import app.organicmaps.sdk.bookmarks.data.DataChangedListener;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.downloader.CountryItem;
import app.organicmaps.sdk.downloader.MapManager;
import app.organicmaps.sdk.routing.FollowTrackResult;
import app.organicmaps.sdk.routing.ResultCodes;
import app.organicmaps.sdk.routing.RouteMarkData;
import app.organicmaps.sdk.routing.RouteMarkType;
import app.organicmaps.sdk.routing.RoutingController;
import app.organicmaps.sdk.routing.RoutingListener;
import app.organicmaps.widget.placepage.ElevationProfileChart;
import app.organicmaps.widget.placepage.PlacePageButtons;
import app.organicmaps.widget.placepage.PlacePageController;
import com.google.android.material.bottomsheet.BottomSheetBehavior;
import java.io.File;
import java.io.FileWriter;
import java.io.IOException;
import java.io.UncheckedIOException;
import java.lang.reflect.Field;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;
import java.util.function.BooleanSupplier;
import org.junit.After;
import org.junit.Assume;
import org.junit.Before;
import org.junit.Test;

public class RoutingControllerRecoveryTest
{
  private final Instrumentation mInstrumentation = InstrumentationRegistry.getInstrumentation();
  private final MwmApplication mApplication = MwmApplication.from(mInstrumentation.getTargetContext());
  private RoutingController mController;
  private RoutingController.Container mContainer;
  private Router mOriginalRouter;

  @Before
  public void initializeCore() throws Exception
  {
    final CountDownLatch initialized = new CountDownLatch(1);
    onMain(() -> {
      try
      {
        mApplication.initOrganicMaps();
        mApplication.getMapsReadiness().runWhenReady(initialized::countDown);
      }
      catch (IOException e)
      {
        throw new UncheckedIOException(e);
      }
    });
    assertTrue("Core initialization did not complete", initialized.await(30, TimeUnit.SECONDS));
    final DataChangedListener singletonBookmarksListener = getBookmarksListener(RoutingController.get());
    onMain(() -> {
      BookmarkManager.INSTANCE.removeCategoriesUpdatesListener(singletonBookmarksListener);
      mOriginalRouter = Router.getLastUsed();
      Framework.nativeCloseRouting();
      Framework.nativeDeleteSavedRoutePoints();
      mController = new RoutingController();
      mController.initialize(mApplication.getLocationHelper());
      mController.setRouterType(Router.Ruler);
    });
  }

  @After
  public void clearRoute() throws Exception
  {
    if (mController == null)
      return;
    final DataChangedListener bookmarksListener = getBookmarksListener(mController);
    onMain(() -> {
      if (mContainer != null)
        mController.detach(mContainer);
      mController.cancel();
      Framework.nativeCloseRouting();
      Framework.nativeDeleteSavedRoutePoints();
      Router.set(mOriginalRouter);
      BookmarkManager.INSTANCE.removeCategoriesUpdatesListener(bookmarksListener);
      RoutingController.get().initialize(mApplication.getLocationHelper());
    });
  }

  @Test
  public void idlePreparationReplacesOldPointsAndDiscardsRecovery() throws Exception
  {
    onMain(() -> {
      saveRouteWithStop();
      assertTrue(Framework.nativeHasSavedRoutePoints());
      mController.prepare(point("New start", 3), point("New finish", 4), Router.Ruler);
      assertTrue(mController.isPlanning());
      assertTrue(mController.isBuilding());
      assertEquals(Router.Ruler, mController.getLastRouterType());
      final RouteMarkData[] points = Framework.nativeGetRoutePoints();
      assertEquals(2, points.length);
      assertEquals("New start", points[0].mTitle);
      assertEquals("New finish", points[1].mTitle);
      assertFalse(Framework.nativeHasSavedRoutePoints());
    });
  }

  @Test
  public void restorationStartsBuildingWithoutAnAttachedView() throws Exception
  {
    onMain(() -> {
      saveRouteWithStop();
      Framework.nativeRemoveRoutePoints();
      mController.restoreRoute();
      assertTrue(mController.isPlanning());
      assertTrue(mController.isBuilding());
      assertEquals(3, Framework.nativeGetRoutePoints().length);
      assertFalse(Framework.nativeHasSavedRoutePoints());
      Framework.nativeSaveRoutePoints();
      mController.restoreRoute();
      assertTrue(Framework.nativeHasSavedRoutePoints());
      assertTrue(mController.isBuilding());
      final int[] shown = {0};
      mContainer = new RoutingController.Container() {
        @Override
        public void showRoutePlan(boolean show)
        {
          assertTrue(show);
          ++shown[0];
        }
      };
      mController.attach(mContainer);
      mController.restore();
      assertEquals(1, shown[0]);
      assertEquals(Router.Ruler, mController.getLastRouterType());
    });
  }

  @Test
  public void cancellationDiscardsRestoredRecoveryImmediately() throws Exception
  {
    onMain(() -> {
      saveRouteWithStop();
      Framework.nativeRemoveRoutePoints();
      mController.restoreRoute();
      assertTrue(mController.cancel());
      assertFalse(Framework.nativeHasSavedRoutePoints());
      assertFalse(Framework.nativeLoadRoutePoints());
      assertEquals(0, Framework.nativeGetRoutePoints().length);
    });
    mInstrumentation.waitForIdleSync();
    onMain(() -> {
      assertFalse(mController.isPlanning());
      assertEquals(0, Framework.nativeGetRoutePoints().length);
    });
  }

  @Test
  public void missingRecoveryLeavesTheControllerIdle() throws Exception
  {
    onMain(() -> {
      mController.restoreRoute();
      assertFalse(mController.isPlanning());
      assertFalse(mController.isNavigating());
      assertEquals(RoutingController.BuildState.NONE, mController.getBuildState());
      assertEquals(0, Framework.nativeGetRoutePoints().length);
    });
  }

  @Test
  public void emptyPlanningHasNoActiveNativeItinerary() throws Exception
  {
    onMain(() -> {
      mController.prepare(null, null, Router.Ruler);
      assertTrue(mController.isPlanning());
      assertFalse(Framework.nativeIsRoutingActive());
      assertEquals(0, Framework.nativeGetRoutePoints().length);
    });
  }

  @Test
  public void validationFailureKeepsTheNewItineraryInPlanning() throws Exception
  {
    onMain(() -> {
      saveRouteWithStop();
      mContainer = new RoutingController.Container() {};
      mController.attach(mContainer);
      mController.prepare(point("New start", 3), point("New finish", 3), Router.Ruler);
      assertTrue(mController.isPlanning());
      assertEquals(RoutingController.BuildState.NONE, mController.getBuildState());
      assertEquals(Router.Ruler, mController.getLastRouterType());
      assertEquals(2, Framework.nativeGetRoutePoints().length);
      assertFalse(Framework.nativeHasSavedRoutePoints());
    });
  }

  @Test
  public void detachedValidationResultDoesNotReplaceANewBuild() throws Exception
  {
    onMain(() -> {
      mController.prepare(point("Invalid start", 3), point("Invalid finish", 3), Router.Ruler);
      mController.setEndPoint(point("New finish", 4));
      mContainer = new RoutingController.Container() {};
      mController.attach(mContainer);
      mController.restore();
      assertTrue(mController.isBuilding());
    });
  }

  @Test
  public void routeFromMyPositionKeepsTheDestinationAtItsSavedFix() throws Exception
  {
    onMain(() -> {
      assertTrue(Framework.nativeAddRoutePoint("Origin", "", RouteMarkType.Start, false, 0, 1, false));
      assertTrue(Framework.nativeAddRoutePoint("First stop", "", RouteMarkType.Intermediate, false, 0, 2, false));
      assertTrue(Framework.nativeAddRoutePoint("Second stop", "", RouteMarkType.Intermediate, false, 0, 3, false));
      assertTrue(Framework.nativeAddRoutePoint("My Position", "", RouteMarkType.Finish, true, 0, 4, false));

      assertTrue(mController.setStartPoint(MapObject.createMapObject(MapObject.MY_POSITION, "Updated fix", "", 0, 5)));

      final RouteMarkData[] points = Framework.nativeGetRoutePoints();
      assertEquals(4, points.length);
      assertEquals(RouteMarkType.Start, points[0].mPointType);
      assertTrue(points[0].mIsMyPosition);
      assertEquals("First stop", points[1].mTitle);
      assertEquals("Second stop", points[2].mTitle);
      assertEquals(RouteMarkType.Finish, points[3].mPointType);
      assertEquals("0, 4", points[3].mTitle);
      assertFalse(points[3].mIsMyPosition);
      assertTrue(points[3].mIsVisible);
      assertEquals(4.0, points[3].mLon, 1e-9);
    });
  }

  @Test
  public void routeToTheOriginMakesAReturnTripWhenThereIsAStop() throws Exception
  {
    onMain(() -> {
      mController.prepare(point("Origin", 1), point("Finish", 3), Router.Ruler);
      assertTrue(Framework.nativeAddRoutePoint("Stop", "", RouteMarkType.Intermediate, false, 2, 2, false));

      assertTrue(mController.setEndPoint(point("Origin", 1)));

      final RouteMarkData[] points = Framework.nativeGetRoutePoints();
      assertEquals(3, points.length);
      assertEquals("Origin", points[0].mTitle);
      assertEquals("Stop", points[1].mTitle);
      assertEquals("Origin", points[2].mTitle);
      assertEquals(points[0].mLon, points[2].mLon, 1e-9);
    });
  }

  @Test
  public void searchCannotDuplicateTheOnlyEndpoint() throws Exception
  {
    onMain(() -> {
      mController.prepare(null, point("Finish", 3), Router.Ruler);
      mController.waitForPoiPick(RouteMarkType.Start);
      mController.onPoiSelected(MapObject.createMapObject(MapObject.SEARCH, "Search label", "", 3.000000001, 3));
      assertNull(mController.getStartPoint());
      assertFalse(mController.isWaitingPoiPick());
      assertEquals(1, Framework.nativeGetRoutePoints().length);
    });
  }

  @Test
  public void addingMyPositionAsAStopKeepsTheExistingOrigin() throws Exception
  {
    onMain(() -> {
      assertTrue(Framework.nativeAddRoutePoint("My Position", "", RouteMarkType.Start, true, 1, 1, false));
      assertTrue(Framework.nativeAddRoutePoint("Finish", "", RouteMarkType.Finish, false, 3, 3, false));
      mController.addStop(MapObject.createMapObject(MapObject.MY_POSITION, "", "", 2, 2));
      assertTrue(mController.getStartPoint().isMyPosition());
      assertEquals(2, Framework.nativeGetRoutePoints().length);
    });
  }

  @Test
  public void approachKeepsTheSelectedOriginAndIgnoresAnObsoleteOffer() throws Exception
  {
    try (ActivityScenario<MwmActivity> scenario = launchMap())
    {
      scenario.onActivity(activity -> {
        setCurrentPosition(2, 2);
        mController.prepare(point("A", 1), point("B", 3), Router.Ruler);
      });
      await("Native position unavailable", Framework::nativeHasMyPosition);
      await("Preview did not finish building", mController::isBuilt);
      scenario.onActivity(activity -> {
        final MapObject fix = mApplication.getLocationHelper().getMyPosition();
        mController.planToRouteStart(point("Obsolete origin", 4), fix);
        assertEquals(2, Framework.nativeGetRoutePoints().length);
        mController.planToRouteStart(mController.getStartPoint(), fix);
        final RouteMarkData[] points = Framework.nativeGetRoutePoints();
        assertEquals(3, points.length);
        assertTrue(points[0].mIsMyPosition);
        assertEquals("A", points[1].mTitle);
        assertEquals(RouteMarkType.Intermediate, points[1].mPointType);
        assertEquals("B", points[2].mTitle);
      });
    }
  }

  @Test
  public void editingAPartialRouteKeepsTheStopAndLeavesTheStartEmpty() throws Exception
  {
    onMain(() -> {
      assertTrue(Framework.nativeAddRoutePoint("Finish", "", RouteMarkType.Finish, false, 0, 2, false));
      assertTrue(Framework.nativeAddRoutePoint("Stop", "", RouteMarkType.Intermediate, false, 0, 1, false));

      assertNull(mController.getStartPoint());
      assertTrue(mController.setEndPoint(point("New finish", 3)));

      final RouteMarkData[] points = Framework.nativeGetRoutePoints();
      assertEquals(2, points.length);
      assertNull(mController.getStartPoint());
      assertEquals(RouteMarkType.Intermediate, points[0].mPointType);
      assertEquals("Stop", points[0].mTitle);
      assertEquals(RouteMarkType.Finish, points[1].mPointType);
      assertEquals("New finish", points[1].mTitle);
    });
  }

  @Test
  public void cancelledErrorDoesNotBecomeTheResultOfANewEmptyPlan() throws Exception
  {
    final Field listener = RoutingController.class.getDeclaredField("mRoutingListener");
    listener.setAccessible(true);
    final RoutingListener events = (RoutingListener) listener.get(mController);
    onMain(() -> {
      mController.prepare(point("Start", 1), point("Finish", 2), Router.Ruler);
      events.onRoutingEvent(ResultCodes.ROUTE_NOT_FOUND, new String[0]);
      assertTrue(mController.cancel());
      mController.prepare(null, null, Router.Ruler);
      mContainer = new RoutingController.Container() {};
      mController.attach(mContainer);
      mController.restore();
      assertEquals(RoutingController.BuildState.NONE, mController.getBuildState());
    });
  }

  @Test
  public void acceptedTrackBuildReplacesTheSavedHostsCancelledResult() throws Exception
  {
    try (ImportedTrack track = new ImportedTrack())
    {
      onMain(() -> {
        mContainer = new RoutingController.Container() {};
        mController.attach(mContainer);
        mController.onSaveState(mContainer);
        mController.prepare(point("Start", 3), point("Finish", 3), Router.Ruler);
        mController.detach(mContainer);
        assertEquals(FollowTrackResult.Ok, mController.navigateTrack(track.id));
        mController.attach(mContainer);
        mController.restore();
        assertTrue(mController.isPlanning());
        assertTrue(mController.isBuilding());
        assertEquals("Trail 🏔", mController.getFollowedTrackInfo().getName());
        assertEquals(0.0, mController.getFollowedTrackInfo().getEntryDistanceMeters(), 0.0);
      });
      await("Track preview did not finish building", mController::isBuilt);
      onMain(() -> assertTrue(Framework.nativeIsRouteBuilt()));
    }
  }

  @Test
  public void movingTheEntryToEitherEndpointUsesItsOnlyDirection() throws Exception
  {
    try (ImportedTrack track = new ImportedTrack())
    {
      onMain(() -> assertEquals(FollowTrackResult.Ok, mController.navigateTrack(track.id)));
      await("Track preview did not finish building", mController::isBuilt);
      onMain(() -> assertEquals(FollowTrackResult.Ok, mController.updateFollowedTrackEntryAt(400.0)));
      await("Entry update did not finish building", mController::isBuilt);
      onMain(() -> {
        BookmarkManager.INSTANCE.setElevationActivePoint(track.id, 800.0);
        assertEquals(FollowTrackResult.Ok, mController.setFollowTrackProfile(Router.Vehicle));
      });
      await("Profile update did not finish building", mController::isBuilt);
      onMain(() -> {
        assertEquals(400.0, mController.getFollowedTrackInfo().getEntryDistanceMeters(), 0.0);
        assertEquals(FollowTrackResult.Ok, mController.updateFollowedTrackEntryAt(2000.0));
        assertTrue(mController.isBuilding());
      });
      await("Backward preview did not finish building", mController::isBuilt);
      onMain(() -> {
        assertTrue(mController.getFollowedTrackInfo().isReversed());
        assertFalse(mController.getFollowedTrackInfo().canReverse());
        assertEquals(FollowTrackResult.Ok, mController.updateFollowedTrackEntryAt(0.0));
      });
      await("Forward preview did not finish building", mController::isBuilt);
      onMain(() -> {
        assertFalse(mController.getFollowedTrackInfo().isReversed());
        assertEquals(0.0, mController.getFollowedTrackInfo().getEntryDistanceMeters(), 0.0);
      });
    }
  }

  @Test
  public void openingATrackPreviewAnnouncesItOnce() throws Exception
  {
    try (ImportedTrack track = new ImportedTrack())
    {
      onMain(() -> {
        final List<String> events = new ArrayList<>();
        mContainer = new RoutingController.Container() {
          @Override
          public void showRoutePlan(boolean show)
          {
            events.add("plan " + show);
          }

          @Override
          public void updateBuildProgress(int progress, Router router)
          {
            events.add("progress " + progress);
          }

          @Override
          public void onPlanningStarted()
          {
            events.add("planning started");
          }
        };
        mController.attach(mContainer);
        assertEquals(FollowTrackResult.Ok, mController.navigateTrack(track.id));
        assertEquals(List.of("plan true", "progress 0", "planning started"), events);
      });
    }
  }

  @Test
  public void plannerReversesOrdinaryRoutePoints() throws Exception
  {
    try (ActivityScenario<MwmActivity> scenario = launchMap())
    {
      onMain(() -> mController.prepare(point("Start", 1), point("Finish", 2), Router.Ruler));
      await("Route did not finish building", mController::isBuilt);
      scenario.onActivity(activity -> {
        final View reverse = activity.findViewById(R.id.reverse_route_btn);
        assertTrue(reverse.isShown());
        assertTrue(reverse.isEnabled());
        assertTrue(reverse.performClick());
        final RouteMarkData[] points = Framework.nativeGetRoutePoints();
        assertEquals("Finish", points[0].mTitle);
        assertEquals("Start", points[1].mTitle);
      });
    }
  }

  @Test
  public void navigatingATrackClearsTheSelectionBeforeRecreation() throws Exception
  {
    try (ImportedTrack track = new ImportedTrack(); ActivityScenario<MwmActivity> scenario = launchMap())
    {
      final AtomicReference<BottomSheetBehavior<View>> sheet = new AtomicReference<>();
      scenario.onActivity(activity -> {
        Framework.nativeShowTrackRect(track.id);
        sheet.set(BottomSheetBehavior.from(activity.findViewById(R.id.placepage)));
      });
      await("Track place page did not open", () -> sheet.get().getState() == BottomSheetBehavior.STATE_COLLAPSED);
      scenario.onActivity(activity -> {
        final PlacePageController page = (PlacePageController) activity.getSupportFragmentManager().findFragmentById(
            R.id.place_page_container_fragment);
        page.onPlacePageButtonClick(PlacePageButtons.ButtonType.TRACK_NAVIGATE);
        // Recreation can interrupt the close animation before the sheet reaches HIDDEN.
        assertFalse(Framework.nativeHasPlacePageInfo());
      });
      scenario.recreate();
      await("Track preview did not finish building", mController::isBuilt);
      scenario.onActivity(activity -> {
        assertEquals(track.id, mController.getFollowedTrackInfo().getTrackId());
        assertEquals(Boolean.FALSE,
                     new ViewModelProvider(activity).get(RoutingPlanViewModel.class).getIsPlacePageActive().getValue());
      });
    }
  }

  @Test
  public void portraitPlannerKeepsTheMapDownloadCentered() throws Exception
  {
    checkMapDownloadPosition(Configuration.ORIENTATION_PORTRAIT);
  }

  @Test
  public void landscapePlannerLeavesTheMapDownloadVisible() throws Exception
  {
    checkMapDownloadPosition(Configuration.ORIENTATION_LANDSCAPE);
  }

  private void checkMapDownloadPosition(int orientation) throws Exception
  {
    // Pan the preview to a missing map with a long region name.
    final double lat = 42.36;
    final double lon = 1.46;
    final FutureTask<CountryItem> region =
        new FutureTask<>(() -> CountryItem.fill(MapManager.nativeFindCountry(lat, lon)));
    mInstrumentation.runOnMainSync(region);
    final CountryItem country = region.get();
    Assume.assumeTrue("Lleida must be available to download", country.status == CountryItem.STATUS_DOWNLOADABLE);

    final boolean landscape = orientation == Configuration.ORIENTATION_LANDSCAPE;
    try (ImportedTrack track = new ImportedTrack(); ActivityScenario<MwmActivity> scenario = launchMap())
    {
      final int requestedOrientation =
          landscape ? ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE : ActivityInfo.SCREEN_ORIENTATION_PORTRAIT;
      scenario.onActivity(activity -> activity.setRequestedOrientation(requestedOrientation));
      await("Map did not rotate", () -> mApplication.getResources().getConfiguration().orientation == orientation);
      await("Map engine did not resume", Map::isEngineCreated);
      final AtomicReference<TextView> titleRef = new AtomicReference<>();
      scenario.onActivity(activity -> {
        titleRef.set(activity.findViewById(R.id.downloader_title));
        assertEquals(FollowTrackResult.Ok, mController.navigateTrack(track.id));
      });
      await("Track preview did not finish building", mController::isBuilt);
      onMain(() -> {
        Framework.nativeStopLocationFollow();
        Framework.nativeSetViewportCenter(lat, lon, 15);
      });
      final TextView title = titleRef.get();
      await("Download prompt did not appear",
            () -> title.isShown() && !title.isLayoutRequested() && country.name.contentEquals(title.getText()));
      scenario.onActivity(activity -> {
        final ViewGroup downloader = activity.findViewById(R.id.onmap_downloader);
        assertTrue(activity.findViewById(R.id.downloader_button).isShown());
        final Rect prompt = new Rect();
        final Rect bounds = new Rect();
        if (!landscape)
        {
          assertTrue(activity.findViewById(R.id.map).getGlobalVisibleRect(bounds));
          assertTrue(downloader.getGlobalVisibleRect(prompt));
          assertEquals(bounds.centerX(), prompt.centerX(), 1);
          return;
        }

        // The scroll view includes system insets. Its child is the visible card.
        assertTrue(downloader.getChildAt(0).getGlobalVisibleRect(prompt));
        assertTrue(activity.findViewById(R.id.routing_sheet_frame).getGlobalVisibleRect(bounds));
        assertTrue("Planner overlaps the download prompt", prompt.left >= bounds.right || prompt.right <= bounds.left);
        assertTrue(activity.findViewById(R.id.map_buttons_inner_right).getGlobalVisibleRect(bounds));
        assertFalse("Map controls overlap the download prompt", Rect.intersects(bounds, prompt));
      });
    }
  }

  @Test
  public void plannerReversesAReadyTrackAtItsSelectedEntry() throws Exception
  {
    try (ImportedTrack track = new ImportedTrack(); ActivityScenario<MwmActivity> scenario = launchMap())
    {
      onMain(() -> assertEquals(FollowTrackResult.Ok, mController.navigateTrack(track.id)));
      await("Track preview did not finish building", mController::isBuilt);
      scenario.onActivity(activity -> {
        final View reverse = activity.findViewById(R.id.reverse_route_btn);
        assertTrue(reverse.isShown());
        assertFalse(reverse.isEnabled());
        assertEquals(activity.getString(R.string.navigate_track_finish), ViewCompat.getStateDescription(reverse));
        assertEquals(FollowTrackResult.NoRemainingGeometry, mController.reverseFollowedTrack());
        assertTrue(mController.isPlanning());
        assertTrue(mController.isBuilt());
        assertFalse(mController.getFollowedTrackInfo().isReversed());
        assertEquals(FollowTrackResult.Ok, mController.updateFollowedTrackEntryAt(400.0));
      });
      await("Entry update did not finish building", mController::isBuilt);
      scenario.onActivity(activity -> {
        final View reverse = activity.findViewById(R.id.reverse_route_btn);
        assertTrue(reverse.isShown());
        assertTrue(reverse.isEnabled());
        assertTrue(reverse.performClick());
        assertTrue(mController.isBuilding());
        assertFalse(reverse.isEnabled());
        assertEquals(FollowTrackResult.Busy, mController.reverseFollowedTrack());
      });
      await("Reversed preview did not finish building", mController::isBuilt);
      scenario.onActivity(activity -> {
        final View reverse = activity.findViewById(R.id.reverse_route_btn);
        assertTrue(reverse.isEnabled());
        assertEquals(activity.getString(R.string.navigate_track_start), ViewCompat.getStateDescription(reverse));
        assertEquals(400.0, mController.getFollowedTrackInfo().getEntryDistanceMeters(), 0.0);
      });
    }
  }

  @Test
  public void reversingAClosedTrackMovesTheChartMarkerToItsFinish() throws Exception
  {
    try (ImportedTrack track = new ImportedTrack("0,51.47,100 0,51.48,120 0.01,51.48,150 0,51.470049,100");
         ActivityScenario<MwmActivity> scenario = launchMap())
    {
      onMain(() -> {
        BookmarkManager.INSTANCE.setElevationActivePoint(track.id, 3.0);
        assertEquals(FollowTrackResult.Ok, mController.navigateTrack(track.id));
      });
      await("Loop preview did not finish building", mController::isBuilt);
      scenario.onActivity(activity -> {
        final View reverse = activity.findViewById(R.id.reverse_route_btn);
        assertTrue(reverse.isEnabled());
        assertTrue(reverse.performClick());
      });
      await("Reversed loop did not finish building", mController::isBuilt);
      scenario.onActivity(activity -> {
        final ElevationProfileChart chart = activity.findViewById(R.id.elevation_profile_chart);
        assertTrue(mController.getFollowedTrackInfo().isReversed());
        assertEquals(chart.getXChartMax(), chart.getHighlightX(), 0f);
      });
    }
  }

  @Test
  public void deletingTheTrackCategoryEndsItsPreview() throws Exception
  {
    try (ImportedTrack track = new ImportedTrack())
    {
      onMain(() -> assertEquals(FollowTrackResult.Ok, mController.navigateTrack(track.id)));
      await("Track preview did not finish building", mController::isBuilt);
      onMain(track::deleteCategory);
      await("Deleting the track did not end its preview", () -> !mController.isPlanning());
    }
  }

  @Test
  public void deletingTheTrackEndsItsNavigation() throws Exception
  {
    try (ImportedTrack track = new ImportedTrack(); ActivityScenario<MwmActivity> ignored = launchMap())
    {
      startTrackNavigation(track);
      onMain(() -> BookmarkManager.INSTANCE.deleteTrack(track.id));
      await("Deleting the track did not end its navigation", () -> !mController.isNavigating());
      onMain(() -> {
        assertFalse(mController.isPlanning());
        assertFalse(mController.isFollowingTrack());
        assertFalse(Framework.nativeIsRoutingFollowing());
      });
    }
  }

  @Test
  public void deletingTheTrackListWhileTheMapIsStoppedEndsItsNavigation() throws Exception
  {
    try (ImportedTrack track = new ImportedTrack(); ActivityScenario<MwmActivity> scenario = launchMap())
    {
      startTrackNavigation(track);
      scenario.moveToState(Lifecycle.State.CREATED);
      onMain(track::deleteCategory);
      await("Deleting the track list did not end its navigation", () -> !mController.isNavigating());
      onMain(() -> assertFalse(Framework.nativeIsRoutingFollowing()));

      scenario.moveToState(Lifecycle.State.RESUMED);
      scenario.onActivity(activity -> {
        final MapButtonsViewModel buttons = new ViewModelProvider(activity).get(MapButtonsViewModel.class);
        assertEquals(MapButtonsController.LayoutMode.regular, buttons.getLayoutMode().getValue());
        assertNull(activity.getSupportFragmentManager().findFragmentByTag(RoutingPlanFragment.TAG));
      });
    }
  }

  @Test
  public void configurationRecreationKeepsRouteRecovery() throws Exception
  {
    // A location permission dialog would pause the Activity during recreation. Below API 23 the permissions are
    // granted at install time; above, the requester grants them with pm grant.
    final PermissionRequester permissions = new PermissionRequester();
    permissions.addPermissions(ACCESS_COARSE_LOCATION, ACCESS_FINE_LOCATION);
    permissions.requestPermissions();
    useTheAppController();
    try (ActivityScenario<MwmActivity> scenario = ActivityScenario.launch(MwmActivity.class))
    {
      final AtomicReference<MwmActivity> original = new AtomicReference<>();
      scenario.onActivity(activity -> {
        original.set(activity);
        mController.prepare(point("Start", 1), point("Finish", 2), Router.Ruler);
      });
      await("Route did not finish building", mController::isBuilt);
      onMain(() -> {
        mController.saveRoute();
        assertTrue(Framework.nativeHasSavedRoutePoints());
      });

      scenario.recreate();

      onMain(() -> {
        assertTrue(original.get().isChangingConfigurations());
        assertTrue(mController.isPlanning());
        assertTrue(Framework.nativeHasSavedRoutePoints());
      });
    }
  }

  private static void saveRouteWithStop()
  {
    assertTrue(Framework.nativeAddRoutePoint("Saved start", "", RouteMarkType.Start, false, 1, 1, false));
    assertTrue(Framework.nativeAddRoutePoint("Saved stop", "", RouteMarkType.Intermediate, false, 1.5, 1.5, false));
    assertTrue(Framework.nativeAddRoutePoint("Saved finish", "", RouteMarkType.Finish, false, 2, 2, false));
    Framework.nativeSaveRoutePoints();
  }

  private static MapObject point(String name, double coordinate)
  {
    return MapObject.createMapObject(MapObject.API_POINT, name, "", coordinate, coordinate);
  }

  // The map activity attaches to the app's controller.
  private void useTheAppController() throws Exception
  {
    final DataChangedListener bookmarksListener = getBookmarksListener(mController);
    onMain(() -> {
      BookmarkManager.INSTANCE.removeCategoriesUpdatesListener(bookmarksListener);
      mController = RoutingController.get();
      mController.initialize(mApplication.getLocationHelper());
    });
  }

  // Following a route needs the map engine and, without a permission dialog, keeps the activity resumed.
  private ActivityScenario<MwmActivity> launchMap() throws Exception
  {
    final PermissionRequester permissions = new PermissionRequester();
    permissions.addPermissions(ACCESS_COARSE_LOCATION, ACCESS_FINE_LOCATION);
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU)
      permissions.addPermissions(POST_NOTIFICATIONS);
    permissions.requestPermissions();
    useTheAppController();
    final ActivityScenario<MwmActivity> scenario = ActivityScenario.launch(MwmActivity.class);
    await("The map engine was not created", Map::isEngineCreated);
    await("Location did not start", () -> mApplication.getLocationHelper().isActive());
    return scenario;
  }

  private void setCurrentPosition(double lat, double lon)
  {
    final Location fix = new Location(LocationManager.GPS_PROVIDER);
    fix.setLatitude(lat);
    fix.setLongitude(lon);
    fix.setAccuracy(1);
    fix.setTime(System.currentTimeMillis());
    fix.setElapsedRealtimeNanos(SystemClock.elapsedRealtimeNanos());
    mApplication.getLocationHelper().onLocationChanged(fix);
  }

  // The core starts following from its latest fix: put it at the track start to follow at once. The track lies on
  // land, where navigation can read the speed limit signs of a country.
  private void startTrackNavigation(ImportedTrack track) throws Exception
  {
    onMain(() -> {
      setCurrentPosition(51.47, 0);
      assertEquals(FollowTrackResult.Ok, mController.navigateTrack(track.id));
    });
    await("Track preview did not finish building", mController::isBuilt);
    onMain(mController::start);
    await("Track navigation did not start", mController::isNavigating);
    onMain(() -> assertTrue(Framework.nativeIsRoutingFollowing()));
  }

  private static DataChangedListener getBookmarksListener(RoutingController controller)
      throws ReflectiveOperationException
  {
    final Field listener = RoutingController.class.getDeclaredField("mBookmarksListener");
    listener.setAccessible(true);
    return (DataChangedListener) listener.get(controller);
  }

  private void onMain(Runnable action) throws Exception
  {
    final FutureTask<Void> task = new FutureTask<>(action, null);
    mInstrumentation.runOnMainSync(task);
    task.get();
  }

  private void await(String message, BooleanSupplier condition) throws Exception
  {
    final long deadline = SystemClock.uptimeMillis() + TimeUnit.SECONDS.toMillis(30);
    while (true)
    {
      final FutureTask<Boolean> task = new FutureTask<>(condition::getAsBoolean);
      mInstrumentation.runOnMainSync(task);
      if (task.get())
        return;
      assertTrue(message, SystemClock.uptimeMillis() < deadline);
      Thread.sleep(10);
    }
  }

  private final class ImportedTrack implements AutoCloseable
  {
    private final File source = File.createTempFile("track-preview-", ".kml", mApplication.getCacheDir());
    final long id;

    ImportedTrack() throws Exception
    {
      this("0,51.47,100 0,51.48,200");
    }

    ImportedTrack(String coordinates) throws Exception
    {
      try (FileWriter writer = new FileWriter(source))
      {
        writer.write(String.format("""
            <kml xmlns="http://www.opengis.net/kml/2.2"><Document>
            <name>%s</name><Placemark><name>Trail 🏔</name>
            <LineString><coordinates>%s</coordinates></LineString>
            </Placemark></Document></kml>
            """, source.getName(), coordinates));
      }
      onMain(() -> BookmarkManager.INSTANCE.loadBookmarksFile(source.getAbsolutePath(), false));
      await("Track was not imported", () -> category() != null && category().getTracksCount() == 1);
      final FutureTask<Long> selected = new FutureTask<>(() -> category().getTrackIdByPosition(0));
      mInstrumentation.runOnMainSync(selected);
      id = selected.get();
      onMain(() -> BookmarkManager.INSTANCE.setElevationActivePoint(id, 0.0));
    }

    private BookmarkCategory category()
    {
      return BookmarkManager.INSTANCE.getCategories()
          .stream()
          .filter(item -> item.getName().equals(source.getName()))
          .findFirst()
          .orElse(null);
    }

    // Runs on the main thread.
    void deleteCategory()
    {
      final BookmarkCategory category = category();
      if (category != null)
        BookmarkManager.INSTANCE.deleteCategory(category.getId());
    }

    @Override
    public void close() throws Exception
    {
      onMain(() -> {
        mController.cancel();
        deleteCategory();
      });
      source.delete();
    }
  }
}
