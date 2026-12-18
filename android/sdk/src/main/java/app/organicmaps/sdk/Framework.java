package app.organicmaps.sdk;

import androidx.annotation.IntDef;
import androidx.annotation.Keep;
import androidx.annotation.NonNull;
import androidx.annotation.Nullable;
import androidx.annotation.Size;
import androidx.annotation.UiThread;
import app.organicmaps.sdk.api.ParsedRoutingData;
import app.organicmaps.sdk.api.ParsedSearchRequest;
import app.organicmaps.sdk.api.RequestType;
import app.organicmaps.sdk.bookmarks.data.DistanceAndAzimut;
import app.organicmaps.sdk.bookmarks.data.MapObject;
import app.organicmaps.sdk.products.ProductsConfig;
import app.organicmaps.sdk.routing.FollowTrackResult;
import app.organicmaps.sdk.routing.FollowedTrackInfo;
import app.organicmaps.sdk.routing.JunctionInfo;
import app.organicmaps.sdk.routing.RouteMarkData;
import app.organicmaps.sdk.routing.RouteMarkType;
import app.organicmaps.sdk.routing.RoutingInfo;
import app.organicmaps.sdk.routing.RoutingListener;
import app.organicmaps.sdk.routing.RoutingProgressListener;
import app.organicmaps.sdk.routing.RoutingRecommendationListener;
import app.organicmaps.sdk.routing.TransitRouteInfo;
import app.organicmaps.sdk.settings.SpeedCameraMode;
import app.organicmaps.sdk.widget.placepage.CoordinatesFormatEntry;
import app.organicmaps.sdk.widget.placepage.RouteInfo;
import dalvik.annotation.optimization.FastNative;
import java.lang.annotation.Retention;
import java.lang.annotation.RetentionPolicy;
import java.text.ParseException;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/**
 * Low-level JNI access to the process-wide native framework.
 * Call on the main thread after {@link OrganicMaps#init} reports map-loading completion, unless a method states
 * otherwise. Prefer feature managers such as {@link app.organicmaps.sdk.routing.RoutingController} and
 * {@link app.organicmaps.sdk.search.SearchEngine}, which also keep their Java state synchronized with the core.
 */
public class Framework
{
  @Retention(RetentionPolicy.SOURCE)
  @IntDef({DAY_TIME_TYPE_DAY, DAY_TIME_TYPE_NIGHT, DAY_TIME_TYPE_POLAR_DAY, DAY_TIME_TYPE_POLAR_NIGHT})
  public @interface DayTimeType
  {}

  public static final int DAY_TIME_TYPE_DAY = 0;
  public static final int DAY_TIME_TYPE_NIGHT = 1;
  public static final int DAY_TIME_TYPE_POLAR_DAY = 2;
  public static final int DAY_TIME_TYPE_POLAR_NIGHT = 3;

  @Retention(RetentionPolicy.SOURCE)
  @IntDef({SpeedLimitSignType.VIENNA, SpeedLimitSignType.MUTCD})
  public @interface SpeedLimitSignType
  {
    // Keep in sync with feature::RegionData::SpeedLimitSignType.
    int VIENNA = 0;
    int MUTCD = 1;
  }

  // Used by JNI.
  @Keep
  @SuppressWarnings("unused")
  public static class Params3dMode
  {
    public boolean enabled;
    public boolean buildings;
  }

  // this class is just bridge between Java and C++ worlds, we must not create it
  private Framework() {}

  // The plain body, HTML body and subject basis produced by the core share::Build. Used by JNI.
  @Keep
  @SuppressWarnings("unused")
  public static final class ShareData
  {
    @NonNull
    public final String mText;
    @NonNull
    public final String mHtml;
    /// Place name, else address, else empty. Platforms build the localized email subject from it.
    @NonNull
    public final String mSubjectBasis;
    public final boolean mIsMyPosition;

    private ShareData(@NonNull String text, @NonNull String html, @NonNull String subjectBasis, boolean isMyPosition)
    {
      mText = text;
      mHtml = html;
      mSubjectBasis = subjectBasis;
      mIsMyPosition = isMyPosition;
    }
  }

  public static void setSpeedCamerasMode(@NonNull SpeedCameraMode mode)
  {
    nativeSetSpeedCamManagerMode(mode.ordinal());
  }

  public static native void nativeRestoreDownloadQueue();

  public static native void nativeShowTrackRect(long track);

  public static native void nativeShowAreaRect(long areaId);

  public static native int nativeGetDrawScale();

  public static native void nativePokeSearchInViewport();

  @Size(2)
  public static native double[] nativeGetScreenRectCenter();

  public static native DistanceAndAzimut nativeGetDistanceAndAzimuth(double dstMerX, double dstMerY, double srcLat,
                                                                     double srcLon, double north);

  public static native DistanceAndAzimut nativeGetDistanceAndAzimuthFromLatLon(double dstLat, double dstLon,
                                                                               double srcLat, double srcLon,
                                                                               double north);

  // Stable id of place_page::CoordinatesFormat::LatLonDecimal - the always-available default format.
  // Keep in sync with the C++ enum in libs/map/place_page_info.hpp.
  public static final int COORDINATES_FORMAT_DECIMAL = 1;

  // Bare coordinate value ("SW 7400 4210") for the given stable format id (see place_page::CoordinatesFormat).
  // Returns null if the format is unavailable at this location; used for the route point titles (decimal).
  public static native String nativeFormatLatLon(double lat, double lon, int formatId);

  // The formats available at this location, in display order, each with its labelled display string and
  // bare value. Resolves the region once, so the place page renders, cycles and copies from a single
  // call. Never empty: the decimal formats apply everywhere.
  @NonNull
  @Size(min = 1)
  public static native CoordinatesFormatEntry[] nativeGetCoordinateFormats(double lat, double lon);

  public static native String nativeFormatAltitude(double alt);

  public static native String nativeFormatSpeed(double speed);

  public static native String nativeGetGeoUri(double lat, double lon, double zoomLevel, String name);

  // Built by the core share::Build. Requires an open place page.
  @NonNull
  public static native ShareData nativeGetShareData();
  @NonNull
  public static native ShareData nativeGetShareDataForMyPosition(double lat, double lon);
  @NonNull
  public static native ShareData nativeGetShareDataForBookmark(long bookmarkId);

  /** Returns the best available offline address at a WGS84 latitude and longitude in degrees. */
  public static native String nativeGetAddress(double lat, double lon);

  /** Replaces the process-wide map-selection listener; remove it when its host ends. */
  public static native void nativePlacePageActivationListener(@NonNull PlacePageActivationListener listener);

  /** Removes the supplied map-selection listener. */
  public static native void nativeRemovePlacePageActivationListener(@NonNull PlacePageActivationListener listener);

  //  @UiThread
  //  public static native String nativeGetOutdatedCountriesString();
  //
  //  @UiThread
  //  @NonNull
  //  public static native String[] nativeGetOutdatedCountries();
  //
  //  @UiThread
  //  @DoAfterUpdate
  //  public static native int nativeToDoAfterUpdate();
  //
  //  public static native boolean nativeIsDataVersionChanged();
  //
  //  public static native void nativeUpdateSavedDataVersion();

  private static native long nativeGetDataVersion();

  public static Date getDataVersion()
  {
    long dataVersion = nativeGetDataVersion();
    final SimpleDateFormat format = new SimpleDateFormat("yyMMdd", Locale.ENGLISH);
    try
    {
      return format.parse(String.valueOf(dataVersion));
    }
    catch (ParseException e)
    {
      throw new AssertionError("Invalid data version code: " + dataVersion);
    }
  }

  public static native void nativeClearApiPoints();

  @NonNull
  public static native @RequestType int nativeParseAndSetApiUrl(String url);
  public static native ParsedRoutingData nativeGetParsedRoutingData();

  // Custom raster background tiles (Settings -> Background Map tiles).
  public static native void nativeSetBackgroundTiles(boolean enabled, @NonNull String url, int cacheSizeMB,
                                                     int areaOpacityPct);
  // Flips only the on/off flag, keeping the configured URL / cache size / area opacity.
  public static native void nativeSetBackgroundTilesEnabled(boolean enabled);
  @NonNull
  public static native String nativeGetBackgroundTilesUrl();
  // Basic check: http(s):// scheme + host + literal {z}/{x}/{y} placeholders.
  public static native boolean nativeIsWellFormedBackgroundTilesUrl(@NonNull String url);
  public static native int nativeGetBackgroundTilesCacheSizeMB();
  public static native boolean nativeIsBackgroundTilesEnabled();
  public static native int nativeGetBackgroundTilesAreaOpacity();
  public static native ParsedSearchRequest nativeGetParsedSearchRequest();
  public static native @Nullable String nativeGetParsedAppName();
  public static native @Nullable String nativeGetParsedOAuth2Code();
  @Nullable
  @Size(2)
  public static native double[] nativeGetParsedCenterLatLon();
  public static native @Nullable String nativeGetParsedBackUrl();

  /**
   * Clears the current map selection. Returns {@code true} only when restoring a previous transit-route selection;
   * ordinary deactivation returns {@code false}.
   */
  public static native boolean nativeDeactivatePopup();
  public static native void nativeDeactivateMapSelectionCircle(boolean restoreViewport);

  public static native String nativeGetDataFileExt();

  public static native String[] nativeGetMovableFilesExts();

  public static native String[] nativeGetBookmarksFilesExts();

  public static native String nativeGetBookmarkDir();

  public static native String nativeGetSettingsDir();

  public static native String nativeGetWritableDir();

  public static native void nativeChangeWritableDir(String newPath);

  // Routing.
  public static native boolean nativeIsRoutingActive();

  public static native boolean nativeIsRoutingFollowing();

  public static native boolean nativeIsRouteBuilt();

  public static native boolean nativeIsRouteBuilding();

  public static native void nativeCloseRouting();

  public static native void nativeBuildRoute();

  public static native void nativeFollowRoute();

  public static native void nativeDisableFollowing();

  /**
   * Captures the selected track section and starts its asynchronous preview build.
   * The outcome arrives through the standard routing listener; navigation starts separately.
   *
   * @return a {@link FollowTrackResult} ordinal.
   */
  public static native int nativeNavigateTrack(long trackId);

  /** Explicitly returns a followed track to planning using its captured entry/profile/direction. */
  public static native int nativeResetFollowedTrackToPlanning();

  /** Moves the entry along the source, keeping the current direction whenever geometry remains. */
  public static native int nativeUpdateFollowedTrackEntryAt(double distanceMeters);

  /** Reverses the track preview; returns a FollowTrackResult ordinal. */
  public static native int nativeReverseFollowedTrack();

  /**
   * Switches this track preview's profile without changing the persisted default.
   *
   * @param routerType a {@link Router#getType()} value.
   * @return a {@link FollowTrackResult} ordinal.
   */
  public static native int nativeSetFollowTrackProfile(int routerType);

  public static native boolean nativeIsFollowingTrack();

  /**
   * Requests navigation of the followed track, completing any approach refresh before native following begins.
   * Requires {@link #nativeIsFollowingTrack()}.
   *
   * @return whether following has started or waits for a build; {@code false} when the core refuses, e.g. without a
   *         GPS fix.
   */
  public static native boolean nativeStartFollowedTrack();

  /** @return {@code null} when no track is being followed. */
  @Nullable
  public static native FollowedTrackInfo nativeGetFollowedTrackInfo();

  /**
   * The router type to present and gate on: while following a track it is the follow profile
   * (never Transit/Ruler), otherwise the current router type. Encoded like Router.nativeGet().
   */
  public static native int nativeGetRenderRouterType();

  /** Returns a JNI-created snapshot of current route guidance, or {@code null} when unavailable. */
  @FastNative
  @Nullable
  public static native RoutingInfo nativeGetRouteFollowingInfo();

  /// Returns Vienna when the region's map or its sign-type metadata is unavailable.
  public static native @SpeedLimitSignType int nativeGetSpeedLimitSignType(double lat, double lon);

  @Nullable
  /// @param[in] maxDistM Max distance between points in meters.
  public static native JunctionInfo[] nativeGetRouteJunctionPoints(double maxDistM);

  /**
   * The elevation profile of the current route. A track preview charts the whole followed track instead, so its
   * distances, including the ones passed to {@link #nativeRouteSetElevationActivePoint}, count from the track start.
   */
  @Nullable
  public static native app.organicmaps.sdk.routing.RouteAltitudeData nativeGetRouteAltitudeData();

  /**
   * Marks the route point at the given distance on the map. Ignored while a place page is open: it owns the selection.
   *
   * @param keepInView Scroll the map to the point even when it is out of view, for chart drags. Restores pass false:
   *                   they can come before a queued camera move to the route.
   */
  public static native void nativeRouteSetElevationActivePoint(double distanceMeters, boolean keepInView);

  /** Removes the route point marker from the map; the selection of an open place page stays. */
  public static native void nativeRouteRemoveElevationActivePoint();

  // When an end user is going to a turn he gets sound turn instructions.
  // If C++ part wants the client to pronounce an instruction nativeGenerateTurnNotifications returns
  // an array of one of more strings. C++ part assumes that all these strings shall be pronounced by the client's TTS.
  // For example if C++ part wants the client to pronounce "Make a right turn." this method returns
  // an array with one string "Make a right turn.". The next call of the method returns nothing.
  // nativeGenerateTurnNotifications shall be called by the client when a new position is available.
  @Nullable
  public static native String[] nativeGenerateNotifications(boolean announceStreets);

  private static native void nativeSetSpeedCamManagerMode(int mode);

  public static native void nativeSetRoutingListener(@NonNull RoutingListener listener);

  public static native void nativeSetRouteProgressListener(@NonNull RoutingProgressListener listener);

  public static native void nativeSetRoutingRecommendationListener(@NonNull RoutingRecommendationListener listener);

  // Called when a map tap moves the followed track entry and starts its rebuild.
  public static native void nativeSetTrackEntryTapListener(@NonNull Runnable listener);

  public static native void nativeShowCountry(String countryId, boolean zoomToDownloadButton);

  public static boolean addRoutePoint(RouteMarkData point, boolean allowOptimization)
  {
    return Framework.nativeAddRoutePoint(point.mTitle, point.mSubtitle, point.mPointType, point.mIsMyPosition,
                                         point.mLat, point.mLon, allowOptimization, point.mWaterwayPosition);
  }

  public static boolean nativeAddRoutePoint(String title, String subtitle, @NonNull RouteMarkType markType,
                                            boolean isMyPosition, double lat, double lon, boolean allowOptimization)
  {
    return nativeAddRoutePoint(title, subtitle, markType, isMyPosition, lat, lon, allowOptimization, null);
  }

  public static native boolean nativeAddRoutePoint(String title, String subtitle, @NonNull RouteMarkType markType,
                                                   boolean isMyPosition, double lat, double lon,
                                                   boolean allowOptimization, @Nullable double[] waterwayPosition);

  public static void nativeReplaceRoutePoint(String title, String subtitle, @NonNull RouteMarkType markType,
                                             int intermediateIndex, boolean isMyPosition, double lat, double lon)
  {
    nativeReplaceRoutePoint(title, subtitle, markType, intermediateIndex, isMyPosition, lat, lon, null);
  }

  public static native void nativeReplaceRoutePoint(String title, String subtitle, @NonNull RouteMarkType markType,
                                                    int intermediateIndex, boolean isMyPosition, double lat, double lon,
                                                    @Nullable double[] waterwayPosition);

  /**
   * Appends the point to the end of the route: the current finish becomes the last intermediate point and
   * the given point becomes the new finish.
   *
   * @return {@code false} if the route has no finish point or the route points limit is reached.
   */
  public static boolean nativeContinueRouteToPoint(String title, String subtitle, boolean isMyPosition, double lat,
                                                   double lon)
  {
    return nativeContinueRouteToPoint(title, subtitle, isMyPosition, lat, lon, null);
  }

  public static native boolean nativeContinueRouteToPoint(String title, String subtitle, boolean isMyPosition,
                                                          double lat, double lon, @Nullable double[] waterwayPosition);

  public static native void nativeRemoveRoutePoints();

  public static native void nativeRemoveRoutePoint(@NonNull RouteMarkType markType, int intermediateIndex);

  public static native void nativeRemoveIntermediateRoutePoints();

  public static native boolean nativeOptimizeRoutePoints();

  public static native boolean nativeCouldAddIntermediatePoint();

  /** Checks the mark limit even when a route build has failed and routing is inactive. */
  public static native boolean nativeIsRoutePointsLimitReached();

  @NonNull
  public static native RouteMarkData[] nativeGetRoutePoints();

  public static native void nativeMoveRoutePoint(int currentIndex, int targetIndex);

  /**
   * Reverses the complete route, including intermediate points.
   *
   * @return {@code false} without changing points if either endpoint is missing.
   */
  public static native boolean nativeReverseRoutePoints();

  @NonNull
  public static native TransitRouteInfo nativeGetTransitRouteInfo();
  /**
   * Registers all maps(.mwms). Adds them to the models, generates indexes and does all necessary stuff.
   */
  public static native void nativeReloadWorldMaps();

  /**
   * Determines if currently is day or night at the given location. Used to switch day/night styles.
   * @param utcTimeSeconds Unix time in seconds.
   * @param lat latitude of the current location.
   * @param lon longitude of the current location.
   * @return {@code true} if it is day now or {@code false} otherwise.
   */
  public static native boolean nativeIsDayTime(long utcTimeSeconds, double lat, double lon);

  /**
   * Returns the current astronomical day state at the given location.
   */
  public static native @DayTimeType int nativeGetDayTimeType(long utcTimeSeconds, double lat, double lon);

  /**
   * Returns the UTC time in seconds of sunrise for the local day represented by {@code utcTimeSeconds}.
   * Returns -1 for polar day/night.
   */
  public static native long nativeGetSunriseTime(long utcTimeSeconds, double lat, double lon);

  /**
   * Returns the UTC time in seconds of sunset for the local day represented by {@code utcTimeSeconds}.
   * Returns -1 for polar day/night.
   */
  public static native long nativeGetSunsetTime(long utcTimeSeconds, double lat, double lon);

  public static native void nativeGet3dMode(Params3dMode result);
  public static native void nativeSet3dMode(boolean allow3d, boolean allow3dBuildings);

  public static native boolean nativeGetAutoZoomEnabled();
  public static native void nativeSetAutoZoomEnabled(boolean enabled);

  public static native void nativeSetTransitSchemeEnabled(boolean enabled);
  public static native void nativeSaveSettingSchemeEnabled(boolean enabled);
  public static native boolean nativeIsTransitSchemeEnabled();

  public static native void nativeSetIsolinesLayerEnabled(boolean enabled);
  public static native boolean nativeIsIsolinesLayerEnabled();

  public static native void nativeSetOutdoorsLayerEnabled(boolean enabled);
  public static native boolean nativeIsOutdoorsLayerEnabled();

  public static native void nativeSetHikingLayerEnabled(boolean enabled);
  public static native boolean nativeIsHikingLayerEnabled();

  public static native void nativeSetCyclingLayerEnabled(boolean enabled);
  public static native boolean nativeIsCyclingLayerEnabled();

  public static native boolean nativeNeedUpdateForRoutes();

  @NonNull
  public static native MapObject nativeDeleteBookmarkFromMapObject();

  @NonNull
  public static native String nativeGetPoiContactUrl(int metadataType);

  public static native void nativeZoomToPoint(double lat, double lon, int zoom, boolean animate);

  public static native boolean nativeIsDownloadedMapAtScreenCenter();

  public static native String nativeGetActiveObjectFormattedCuisine();

  @Nullable
  public static native RouteInfo[] nativeGetActiveObjectRoutes();

  public static native void nativeShowRouteTransit(int relId);

  public static native void nativeSelectTrackCandidate(int candidateIndex);

  @Nullable
  public static native String nativeGetActiveTransitRouteRef();

  public static native void nativeSetVisibleRect(int left, int top, int right, int bottom);

  // Navigation.
  public static native boolean nativeIsRouteFinished();

  public static native void nativeRunFirstLaunchAnimation();

  public static native boolean nativeHasSavedRoutePoints();
  @UiThread
  public static native boolean nativeLoadRoutePoints();
  @UiThread
  public static native void nativeSaveRoutePoints();
  @UiThread
  public static native void nativeDeleteSavedRoutePoints();
  public static native void nativeMakeCrash();

  public static native void nativeSetPowerManagerFacility(int facilityType, boolean state);
  public static native int nativeGetPowerManagerScheme();
  public static native void nativeSetPowerManagerScheme(int schemeType);

  public static native int nativeGetBookmarksTextPlacement();
  public static native void nativeSetBookmarksTextPlacement(int enumIndex);

  public static native boolean nativeIsShowDownloadedRegions();
  public static native void nativeSetShowDownloadedRegions(boolean show);

  public static native void nativeSetViewportCenter(double lat, double lon, int zoom);
  public static native void nativeStopLocationFollow();

  public static native void nativeSetSearchViewport(double lat, double lon, int zoom);

  /**
   * In case of the app was dumped by system to the hard drive, Java map object can be
   * restored from parcelable, but c++ framework is created from scratch and internal
   * place page object is not initialized. So, do not restore place page in this case.
   *
   * @return true if c++ framework has initialized internal place page object, otherwise - false.
   */
  public static native boolean nativeHasPlacePageInfo();

  public static native void nativeMemoryWarning();

  public static native boolean nativeShouldShowProducts();

  @Nullable
  public static native ProductsConfig nativeGetProductsConfiguration();

  public static native void nativeDidCloseProductsPopup(String reason);

  public static native void nativeDidSelectProduct(String title, String link);

  public static native boolean nativeSaveRoute();

  public static native boolean nativeCanShowCrowdfundingPromo();

  public static native void nativeDidShowDonationPage();

  public static native void nativeResetDonations();
}
