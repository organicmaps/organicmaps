#import "MWMFrameworkHelper.h"
#import "ElevationProfileData+Core.h"
#import "MWMMapSearchResult+Core.h"
#import "PlacePageTrackSelectionData+Core.h"
#import "Product+Core.h"
#import "ProductsConfiguration+Core.h"
#import "TrackInfo+Core.h"

#include "Framework.h"

#include "base/sunrise_sunset.hpp"

#include "platform/local_country_file_utils.hpp"
#include "platform/network_policy_ios.h"

static Framework::ProductsPopupCloseReason ConvertProductPopupCloseReasonToCore(ProductsPopupCloseReason reason)
{
  switch (reason)
  {
  case ProductsPopupCloseReasonClose: return Framework::ProductsPopupCloseReason::Close;
  case ProductsPopupCloseReasonSelectProduct: return Framework::ProductsPopupCloseReason::SelectProduct;
  case ProductsPopupCloseReasonAlreadyDonated: return Framework::ProductsPopupCloseReason::AlreadyDonated;
  case ProductsPopupCloseReasonRemindLater: return Framework::ProductsPopupCloseReason::RemindLater;
  }
}

@implementation MWMFrameworkHelper

+ (void)processFirstLaunch:(BOOL)hasLocation
{
  auto & f = GetFramework();
  if (!hasLocation)
    f.SwitchMyPositionNextMode();
  else
    f.RunFirstLaunchAnimation();
}

+ (void)setVisibleViewport:(CGRect)rect scaleFactor:(CGFloat)scale
{
  CGFloat const x0 = rect.origin.x * scale;
  CGFloat const y0 = rect.origin.y * scale;
  CGFloat const x1 = x0 + rect.size.width * scale;
  CGFloat const y1 = y0 + rect.size.height * scale;
  GetFramework().SetVisibleViewport(m2::RectD(x0, y0, x1, y1));
}

+ (void)setMapFontScaleFactor:(double)scaleFactor
{
  GetFramework().SetFontScaleFactor(scaleFactor);
}

+ (void)setTheme:(MWMTheme)theme
{
  auto & f = GetFramework();

  auto const style = f.GetMapStyle();
  auto const isOutdoor = ^BOOL(MapStyle style) {
    switch (style)
    {
    case MapStyleOutdoorsLight:
    case MapStyleOutdoorsDark: return YES;
    default: return NO;
    }
  }(style);
  auto const newStyle = ^MapStyle(MWMTheme theme) {
    switch (theme)
    {
    case MWMThemeDay: return isOutdoor ? MapStyleOutdoorsLight : MapStyleDefaultLight;
    case MWMThemeVehicleDay: return MapStyleVehicleLight;
    case MWMThemeNight: return isOutdoor ? MapStyleOutdoorsDark : MapStyleDefaultDark;
    case MWMThemeVehicleNight: return MapStyleVehicleDark;
    case MWMThemeAuto: NSAssert(NO, @"Invalid theme"); return MapStyleDefaultLight;
    }
  }(theme);

  if (style != newStyle)
    f.SetMapStyle(newStyle);
}

+ (MWMDayTime)daytimeAtLocation:(CLLocation *)location
{
  if (!location)
    return MWMDayTimeDay;
  DayTimeType dayTime =
      GetDayTime(NSDate.date.timeIntervalSince1970, location.coordinate.latitude, location.coordinate.longitude);
  switch (dayTime)
  {
  case DayTimeType::Day:
  case DayTimeType::PolarDay: return MWMDayTimeDay;
  case DayTimeType::Night:
  case DayTimeType::PolarNight: return MWMDayTimeNight;
  }
}

+ (void)createFramework
{
  UNUSED_VALUE(GetFramework());
}

+ (BOOL)isFrameworkDestroyed
{
  return IsFrameworkDestroyed();
}

+ (MWMMarkID)invalidBookmarkId
{
  return kml::kInvalidMarkId;
}

+ (MWMMarkGroupID)invalidCategoryId
{
  return kml::kInvalidMarkGroupId;
}

+ (NSArray<NSString *> *)obtainLastSearchQueries
{
  NSMutableArray * result = [NSMutableArray array];
  auto const & queries = GetFramework().GetSearchAPI().GetLastSearchQueries();
  for (auto const & item : queries)
    [result addObject:@(item.second.c_str())];
  return [result copy];
}

#pragma mark - Map Interaction

+ (void)zoomMap:(MWMZoomMode)mode
{
  switch (mode)
  {
  case MWMZoomModeIn: GetFramework().Scale(Framework::SCALE_MAG, true); break;
  case MWMZoomModeOut: GetFramework().Scale(Framework::SCALE_MIN, true); break;
  }
}

+ (void)moveMap:(UIOffset)offset
{
  GetFramework().Move(offset.horizontal, offset.vertical, true);
}

+ (void)scrollMapToDistanceX:(double)x andY:(double)y
{
  GetFramework().Scroll(x, y);
}

+ (void)deactivateMapSelection
{
  GetFramework().DeactivateMapSelection();
}

+ (void)showRouteTransit:(uint32_t)relId
{
  GetFramework().ShowRouteTransit(relId);
}

+ (NSString *)activeTransitRouteRef
{
  return @(GetFramework().GetActiveTransitRouteRef().c_str());
}

+ (void)switchMyPositionMode
{
  GetFramework().SwitchMyPositionNextMode();
}

+ (void)setCarPlayNorthUp:(BOOL)northUp recenter:(BOOL)recenter
{
  if ([self isFrameworkDestroyed])
    return;
  if (auto engine = GetFramework().GetDrapeEngine())
    engine->SetFollowOrientation(northUp ? df::FollowOrientation::NorthUp : df::FollowOrientation::HeadingUp, recenter);
}

+ (void)clearCarPlayOrientation
{
  if ([self isFrameworkDestroyed])
    return;
  if (auto engine = GetFramework().GetDrapeEngine())
    engine->SetFollowOrientation(df::FollowOrientation::Automatic, false /* recenter */);
}

+ (void)stopLocationFollow
{
  GetFramework().StopLocationFollow();
}

+ (BOOL)setExploration3D:(BOOL)enabled
{
  return !IsFrameworkDestroyed() && GetFramework().SetExploration3D(enabled);
}

+ (BOOL)isExploration3D
{
  return !IsFrameworkDestroyed() && GetFramework().IsExploration3D();
}

+ (void)rotateMap:(double)azimuth animated:(BOOL)isAnimated
{
  GetFramework().Rotate(azimuth, isAnimated);
}

+ (void)updatePositionArrowOffset:(BOOL)useDefault offset:(int)offsetY
{
  GetFramework().UpdateMyPositionRoutingOffset(useDefault, offsetY);
}

+ (int64_t)dataVersion
{
  return GetFramework().GetCurrentDataVersion();
}

+ (void)searchInDownloader:(NSString *)query
               inputLocale:(NSString *)locale
                completion:(SearchInDownloaderCompletions)completion
{
  storage::DownloaderSearchParams params{query.UTF8String, locale.precomposedStringWithCompatibilityMapping.UTF8String,
                                         // m_onResults
                                         [completion](storage::DownloaderSearchResults const & results)
  {
    NSMutableArray * resultsArray = [NSMutableArray arrayWithCapacity:results.m_results.size()];
    for (auto const & res : results.m_results)
    {
      MWMMapSearchResult * result = [[MWMMapSearchResult alloc] initWithSearchResult:res];
      [resultsArray addObject:result];
    }
    completion(resultsArray, results.m_endMarker);
  }};

  GetFramework().GetSearchAPI().SearchInDownloader(std::move(params));
}

+ (BOOL)canEditMapAtViewportCenter
{
  return [self canEditMapAtMercatorPoint:[self mercatorViewportCenter]];
}

+ (BOOL)canEditMapAtMercatorPoint:(CGPoint)point
{
  return GetFramework().CanEditMapForPosition(m2::PointD(point.x, point.y));
}

+ (void)startChoosePositionModeWithEnableBounds:(BOOL)enableBounds
                        initialMercatorPosition:(NSValue *)initialMercatorPosition
                           shouldChangeViewport:(BOOL)shouldChangeViewport
{
  m2::PointD position;
  m2::PointD const * optionalPosition = nullptr;
  if (initialMercatorPosition)
  {
    CGPoint const point = initialMercatorPosition.CGPointValue;
    position = {point.x, point.y};
    optionalPosition = &position;
  }

  auto & framework = GetFramework();
  framework.EnableChoosePositionMode(true /* enable */, enableBounds, optionalPosition, shouldChangeViewport);
  framework.BlockTapEvents(true);
}

+ (void)stopChoosePositionMode
{
  auto & framework = GetFramework();
  framework.EnableChoosePositionMode(false /* enable */, false /* enableBounds */, nullptr /* optionalPosition */);
  framework.BlockTapEvents(false);
}

+ (CGPoint)mercatorViewportCenter
{
  auto const center = GetFramework().GetViewportCenter();
  return CGPointMake(center.x, center.y);
}

+ (NSString *)addressAtMercatorPoint:(CGPoint)point
{
  auto const address = GetFramework().GetAddressAtPoint(m2::PointD(point.x, point.y)).FormatAddress();
  return address.empty() ? nil : @(address.c_str());
}

+ (void)showOnMap:(MWMMarkGroupID)categoryId
{
  GetFramework().ShowBookmarkCategory(categoryId);
}

+ (void)showBookmark:(MWMMarkID)bookmarkId
{
  GetFramework().ShowBookmark(bookmarkId);
}

+ (BOOL)showArea:(MWMAreaID)areaId
{
  auto & framework = GetFramework();
  if (!framework.GetBookmarkManager().GetArea(areaId))
    return NO;

  framework.ShowArea(areaId);
  return YES;
}

+ (void)showTrack:(MWMTrackID)trackId
{
  GetFramework().ShowTrack(trackId);
}

+ (void)selectTrackCandidate:(PlacePageTrackSelectionData *)trackSelection
{
  GetFramework().SelectTrackCandidate(trackSelection.trackId, trackSelection.relationId);
}

+ (void)updatePlacePageData
{
  GetFramework().UpdatePlacePageInfoForCurrentSelection();
}

+ (void)updateAfterDeleteBookmark
{
  auto & frm = GetFramework();
  // A batch deletion may already have closed the Place Page.
  if (!frm.HasPlacePageInfo())
    return;

  auto buildInfo = frm.GetCurrentPlacePageInfo().GetBuildInfo();
  buildInfo.m_match = place_page::BuildInfo::Match::FeatureOnly;
  buildInfo.m_userMarkId = kml::kInvalidMarkId;
  buildInfo.m_source = place_page::BuildInfo::Source::Other;
  frm.UpdatePlacePageInfoForCurrentSelection(buildInfo);
}

+ (int)currentZoomLevel
{
  return GetFramework().GetDrawScale();
}

// MARK: - TrackRecorder

+ (void)startTrackRecording
{
  GetFramework().StartTrackRecording();
}

+ (void)setTrackRecordingUpdateHandler:(TrackRecordingUpdatedHandler _Nullable)trackRecordingDidUpdate
{
  if (!trackRecordingDidUpdate)
  {
    GetFramework().SetTrackRecordingUpdateHandler(nullptr);
    return;
  }
  GetFramework().SetTrackRecordingUpdateHandler([trackRecordingDidUpdate](TrackStatistics const & statistics)
  {
    TrackInfo * info = [[TrackInfo alloc] initWithTrackStatistics:statistics
                                                 hasElevationInfo:statistics.HasGpsElevationProfile()];
    trackRecordingDidUpdate(info);
  });
}

+ (void)discardTrackRecording
{
  GetFramework().DiscardTrackRecording();
}

+ (BOOL)saveTrackRecordingWithName:(nonnull NSString *)name
{
  return GetFramework().SaveTrackRecordingWithName(name.UTF8String);
}

+ (BOOL)isTrackRecordingEnabled
{
  return GetFramework().IsTrackRecordingEnabled();
}

+ (ElevationProfileData * _Nullable)trackRecordingElevationInfo
{
  auto const & elevationInfo = GetFramework().GetTrackRecordingElevationInfo();
  return elevationInfo.IsEmpty() ? nil : [[ElevationProfileData alloc] initWithElevationInfo:elevationInfo];
}

// MARK: - ProductsManager

+ (nullable ProductsConfiguration *)getProductsConfiguration
{
  if (auto const config = GetFramework().GetProductsConfiguration(); config)
    return [[ProductsConfiguration alloc] init:*config];
  return nil;
}

+ (void)didCloseProductsPopupWithReason:(ProductsPopupCloseReason)reason
{
  GetFramework().DidCloseProductsPopup(ConvertProductPopupCloseReasonToCore(reason));
}

+ (void)didSelectProduct:(Product *)product
{
  GetFramework().DidSelectProduct({product.title.UTF8String, product.link.UTF8String});
}

+ (BOOL)needUpdateForRoutes
{
  return GetFramework().NeedUpdateForRoutes();
}

+ (BOOL)canShowRateUsRequest
{
  return GetFramework().CanShowRateUsRequest();
}

+ (void)didShowRateUsRequest
{
  GetFramework().DidShowRateUsRequest();
}

@end
