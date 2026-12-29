#import "MapViewController.h"
#import <CoreApi/MWMBookmarksManager.h>
#import "EAGLView.h"
#import "MWMAuthorizationCommon.h"
#import "MWMAutoupdateController.h"
#import "MWMEditorViewController.h"
#import "MWMFrameworkListener.h"
#import "MWMFrameworkObservers.h"
#import "MWMLocationHelpers.h"
#import "MWMLocationModeListener.h"
#import "MWMMapDownloadDialog.h"
#import "MWMMapViewControlsManager.h"
#import "MWMNetworkPolicy+UI.h"
#import "MWMObjectsCategorySelectorController.h"
#import "MWMPlacePageProtocol.h"
#import "MWMSideButtons.h"
#import "MWMRoutePoint+CPP.h"
#import "MapsAppDelegate.h"
#import "SwiftBridge.h"
#import "TrackRecordingState.h"

#import <CoreApi/Framework.h>
#import <CoreApi/MWMFrameworkHelper.h>
#import <CoreApi/PlacePageData.h>

#include "drape_frontend/user_event_stream.hpp"
#include "drape_frontend/drape_engine.hpp"

#include "map/bookmark.hpp"
#include "map/track.hpp"

#include "geometry/mercator.hpp"
#include "geometry/screenbase.hpp"

#include <optional>

#import "../../../private.h"

extern NSString * const kMap2FBLoginSegue = @"Map2FBLogin";
extern NSString * const kMap2GoogleLoginSegue = @"Map2GoogleLogin";

static CGFloat kPlacePageCompactWidth = 350;
static CGFloat const kPlacePageLeadingOffset = 20;
static CGFloat const kPlacePageTabletTopInset = 20;
static CGFloat const kPlacePagePhoneLandscapeTopInset = 8;

typedef NS_ENUM(NSUInteger, UserTouchesAction) {
  UserTouchesActionNone,
  UserTouchesActionDrag,
  UserTouchesActionScale
};

namespace
{
NSString * const kDownloaderSegue = @"Map2MapDownloaderSegue";
NSString * const kEditorSegue = @"Map2EditorSegue";
NSString * const kUDViralAlertWasShown = @"ViralAlertWasShown";
NSString * const kPP2BookmarkEditingSegue = @"PP2BookmarkEditing";
// Mirrors kMapToCategorySelectorSegue in MWMMapViewControlsManager.mm.
NSString * const kCategorySelectorSegue = @"MapToCategorySelectorSegue";
}  // namespace

@interface NSValueWrapper : NSObject

- (NSValue *)getInnerValue;

@end

@implementation NSValueWrapper
{
  NSValue * m_innerValue;
}

- (NSValue *)getInnerValue
{
  return m_innerValue;
}
- (id)initWithValue:(NSValue *)value
{
  self = [super init];
  if (self)
    m_innerValue = value;
  return self;
}

- (BOOL)isEqual:(id)anObject
{
  return [anObject isMemberOfClass:[NSValueWrapper class]];
}

@end

@interface MapViewController () <MWMFrameworkDrapeObserver,
                                 MWMKeyboardObserver,
                                 MWMBookmarksObserver,
                                 UIGestureRecognizerDelegate>

@property(nonatomic, readwrite) MWMMapViewControlsManager * controlsManager;
@property(nonatomic, readwrite) SearchOnMapManager * searchManager;
@property(nonatomic, readwrite) TrackRecordingManager * trackRecordingManager;

@property(nonatomic) BOOL disableStandbyOnLocationStateMode;

@property(nonatomic) UserTouchesAction userTouchesAction;
@property(nonatomic) CGPoint pointerLocation;
@property(nonatomic) CGFloat currentScale;
@property(nonatomic) CGFloat currentRotation;
@property(nonatomic) NSMapTable<NSObject *, NSValue *> * availableAreaInsetsMap;

@property(nonatomic, readwrite) MWMMapDownloadDialog * downloadDialog;

@property(nonatomic) BOOL skipForceTouch;

@property(strong, nonatomic) IBOutlet NSLayoutConstraint * visibleAreaBottom;
@property(strong, nonatomic) IBOutlet NSLayoutConstraint * visibleAreaLeft;
@property(strong, nonatomic) IBOutlet NSLayoutConstraint * visibleAreaRight;
@property(weak, nonatomic) IBOutlet VisibleArea * visibleArea;
@property(strong, nonatomic) IBOutlet NSLayoutConstraint * visibleAreaKeyboard;
@property(strong, nonatomic) IBOutlet NSLayoutConstraint * placePageAreaKeyboard;
@property(strong, nonatomic) IBOutlet NSLayoutConstraint * sideButtonsAreaBottom;
@property(weak, nonatomic) IBOutlet NSLayoutConstraint * sideButtonsAreaCompactBottom;  // Enabled only in landscape
@property(strong, nonatomic) IBOutlet NSLayoutConstraint * sideButtonsAreaKeyboard;
@property(strong, nonatomic) IBOutlet UIView * carplayPlaceholderView;
@property(strong, nonatomic) BookmarksCoordinator * bookmarksCoordinator;

@property(strong, nonatomic) NSHashTable<id<MWMLocationModeListener>> * listeners;

@property(nonatomic) BOOL needDeferFocusNotification;
@property(nonatomic) BOOL deferredFocusValue;
@property(nonatomic) PlacePageViewController * placePageVC;

@property(nonatomic) NSLayoutConstraint * placePageWidthConstraint;
@property(nonatomic) NSLayoutConstraint * placePageLeadingConstraint;
@property(nonatomic) NSLayoutConstraint * placePageTrailingConstraint;
@property(nonatomic) NSLayoutConstraint * placePageTopConstraint;
@property(nonatomic) NSLayoutConstraint * placePageBottomConstraint;
@property(nonatomic) NSLayoutConstraint * placePageBottomLimitConstraint;
@property(nonatomic, readonly) BOOL placePageFitsBesideSearch;
@property(nonatomic) BOOL appliedPlacePageFitsBesideSearch;

@property(nonatomic, readwrite) BOOL isMapVisible;

@end

@implementation MapViewController
{
  std::optional<ScreenBase> m_trailScreen;
  DirtRoamMap * m_trailHUD;
}
@synthesize mapView, controlsView;

- (void)processViewportChangedEvent:(ScreenBase const &)screen
{
  m_trailScreen = screen;
  [m_trailHUD projectPins];
}

- (BOOL)fitDirtRouteBounds:(CGRect)mercatorBounds
{
  if (UIDevice.currentDevice.userInterfaceIdiom != UIUserInterfaceIdiomPhone || !m_trailScreen || !m_trailHUD ||
      self.controlsView.isHidden || [MWMCarPlayService shared].isCarplayActivated)
    return NO;

  // Reserve the DirtRoamMap controls even when previewing a track before its card appears.
  CGRect const bounds = self.mapView.bounds;
  UIEdgeInsets const safe = m_trailHUD.window ? m_trailHUD.safeAreaInsets : self.navigationController.view.safeAreaInsets;
  bool const wide = bounds.size.width > bounds.size.height;
  CGFloat const bar = safe.bottom < 8 ? 81 : 70;
  // Playback replaces the tab bar and uses a shorter gap above the waypoint card.
  CGFloat const bottom = 10 + (m_trailHUD.showsRouteSteps ? (wide ? 115 : 136 + 58)
                                                         : bar + (wide ? 69 : 126 + 67));
  UIEdgeInsets const hud = UIEdgeInsetsMake(68, 16, bottom + 8, wide ? 16 : 72);
  CGRect const available = UIEdgeInsetsInsetRect(UIEdgeInsetsInsetRect(bounds, safe), hud);
  if (CGRectIsEmpty(available))
    return NO;

  // ShowRect preserves heading. Fit the rotated envelope in the unobstructed part of the screen.
  auto target = *m_trailScreen;
  auto const viewport = target.PixelRectIn3d();
  if (viewport.IsEmptyInterior())
    return NO;
  double const c = std::abs(std::cos(target.GetAngle()));
  double const s = std::abs(std::sin(target.GetAngle()));
  double const w = mercatorBounds.size.width, h = mercatorBounds.size.height;
  double const px = viewport.SizeX() / bounds.size.width;
  double const py = viewport.SizeY() / bounds.size.height;
  double const scale = std::max((w * c + h * s) / (available.size.width * px),
                                (w * s + h * c) / (available.size.height * py));
  if (!(scale > 0) || !std::isfinite(scale))
    return NO;

  // Match the route to the desired pixel at the target zoom, including the map's perspective.
  target.SetScale(scale);
  m2::PointD const midpoint(CGRectGetMidX(available) * px, CGRectGetMidY(available) * py);
  target.MatchGandP3d({CGRectGetMidX(mercatorBounds), CGRectGetMidY(mercatorBounds)}, midpoint);
  auto const center = target.PtoG(target.P3dtoP(viewport.Center()));
  double const dx = viewport.SizeX() * scale / 2, dy = viewport.SizeY() * scale / 2;
  m2::RectD const rect(center.x - dx, center.y - dy, center.x + dx, center.y + dy);
  GetFramework().ShowRect(rect, true /* animation */, false /* useVisibleViewport */);
  return YES;
}

- (CGPoint)dirtPointForLatitude:(double)latitude longitude:(double)longitude
{
  if (!m_trailScreen)
    return CGPointMake(-1000, -1000);
  auto const & screen = *m_trailScreen;
  auto const pixel = screen.GtoP(mercator::FromLatLon(latitude, longitude));
  if (screen.isPerspective() && screen.IsReverseProjection3d(pixel))
    return CGPointMake(-1000, -1000);
  auto const projected = screen.isPerspective() ? screen.PtoP3d(pixel) : pixel;
  CGFloat const scale = self.mapView.contentScaleFactor;
  return CGPointMake(projected.x / scale, projected.y / scale);
}

- (CLLocationCoordinate2D)dirtCoordinateAt:(CGPoint)point
{
  if (!m_trailScreen)
    return kCLLocationCoordinate2DInvalid;
  auto const & screen = *m_trailScreen;
  CGFloat const scale = self.mapView.contentScaleFactor;
  m2::PointD const pixel(point.x * scale, point.y * scale);
  auto const ground = screen.PtoG(screen.isPerspective() ? screen.P3dtoP(pixel) : pixel);
  if (screen.isPerspective() && screen.IsReverseProjection3d(screen.GtoP(ground)))
    return kCLLocationCoordinate2DInvalid;
  auto const ll = mercator::ToLatLon(ground);
  return CLLocationCoordinate2DMake(ll.m_lat, ll.m_lon);
}

- (NSNumber *)dirtElevationAt:(CLLocationCoordinate2D)coordinate
{
  if (!CLLocationCoordinate2DIsValid(coordinate))
    return nil;
  auto const elevation = GetFramework().GetLocalElevation(mercator::FromLatLon(coordinate.latitude, coordinate.longitude));
  return elevation && std::isfinite(*elevation) ? @(*elevation) : nil;
}

- (void)planLegFrom:(CLLocationCoordinate2D)start
                 to:(CLLocationCoordinate2D)finish
         completion:(void (^)(NSArray<CLLocation *> *))completion
{
  auto & manager = GetFramework().GetRoutingManager();
  manager.PlanDrivingLeg(mercator::FromLatLon(start.latitude, start.longitude),
                         mercator::FromLatLon(finish.latitude, finish.longitude),
                         [completion](std::vector<m2::PointD> const & path)
  {
    NSMutableArray<CLLocation *> * locations = [NSMutableArray arrayWithCapacity:path.size()];
    for (auto const & pt : path)
    {
      auto const ll = mercator::ToLatLon(pt);
      [locations addObject:[[CLLocation alloc] initWithLatitude:ll.m_lat longitude:ll.m_lon]];
    }
    completion(locations);
  });
}

- (void)driveToDirtPoint:(CLLocationCoordinate2D)coordinate title:(NSString *)title
{
  if ([MWMRouter isRoutingActive] || self.controlsView.isHidden || !CLLocationCoordinate2DIsValid(coordinate))
    return;
  MWMRoutePoint * start = [[MWMRoutePoint alloc] initWithLastLocationAndType:MWMRoutePointTypeStart intermediateIndex:0];
  if (!start)
    return;
  MWMRoutePoint * finish = [[MWMRoutePoint alloc] initWithPoint:location_helpers::ToMercator(coordinate)
                                                         title:title
                                                      subtitle:nil
                                                          type:MWMRoutePointTypeFinish
                                             intermediateIndex:0];
  [self.searchManager close];
  [self dismissPlacePage];
  [MWMRouter buildApiRouteWithType:MWMRouterTypeVehicle startPoint:start finishPoint:finish];
}

- (void)cancelPlannedLeg
{
  GetFramework().GetRoutingManager().CancelPlannedLeg();
}

- (NSNumber *)plannedAscent:(NSArray<CLLocation *> *)points
{
  if (points.count < 2)
    return nil;
  std::vector<ElevationInfo::GeometryLine> lines(1);
  auto & line = lines.front();
  line.reserve(points.count);
  for (CLLocation * location in points)
  {
    if (location.verticalAccuracy < 0 || !std::isfinite(location.altitude))
      return nil;
    line.emplace_back(mercator::FromLatLon(location.coordinate.latitude, location.coordinate.longitude),
                      static_cast<geometry::Altitude>(std::lround(location.altitude)));
  }
  ElevationInfo elevation(lines);
  elevation.SmoothSlopeOutliers();
  elevation.Simplify();
  return @(elevation.CalculateAltitudesInfo(ElevationInfo::kDefThresholdGPS).GetTotalAscent());
}

- (NSNumber *)saveDirtRoute:(NSString *)name
                     points:(NSArray<CLLocation *> *)points
                  waypoints:(NSDictionary<NSNumber *, NSString *> *)waypoints
{
  if (points.count < 2 || !name.length)
    return nil;

  kml::TrackData track;
  auto & line = track.m_geometry.m_lines.emplace_back();
  line.reserve(points.count);
  for (CLLocation * location in points)
  {
    if (!CLLocationCoordinate2DIsValid(location.coordinate))
      return nil;
    auto const point = mercator::FromLatLon(location.coordinate.latitude, location.coordinate.longitude);
    auto const altitude = location.verticalAccuracy >= 0 && std::isfinite(location.altitude) &&
                          location.altitude >= -11000 && location.altitude <= 10000
                              ? static_cast<geometry::Altitude>(std::lround(location.altitude))
                              : geometry::kInvalidAltitude;
    if (line.empty() || line.back().GetPoint() != point)
      line.emplace_back(point, altitude);
  }
  if (line.size() < 2)
    return nil;
  track.m_geometry.m_timestamps.emplace_back();
  track.m_layers.emplace_back().m_color.m_rgba = 0xFF762BFF;
  kml::SetDefaultStr(track.m_name, name.UTF8String);
  // Match GPX ownership semantics. Shape points never become bookmarks.
  std::string const origin = NSUUID.UUID.UUIDString.UTF8String;
  track.m_properties["dirtroam.gpx"] = origin;

  auto & bm = GetFramework().GetBookmarkManager();
  std::string const base = name.UTF8String;
  auto category = base;
  for (size_t i = 2; bm.IsUsedCategoryName(category); ++i)
    category = base + " " + std::to_string(i);
  auto edit = bm.GetEditSession();
  auto const group = bm.CreateBookmarkCategory(category);
  auto const trackId = edit.CreateTrack(std::move(track))->GetId();
  edit.AttachTrack(trackId, group);
  for (NSNumber * index in waypoints)
  {
    if (index.unsignedIntegerValue >= points.count || !waypoints[index].length)
      continue;
    auto const ll = points[index.unsignedIntegerValue].coordinate;
    kml::BookmarkData mark;
    kml::SetDefaultStr(mark.m_name, waypoints[index].UTF8String);
    mark.m_point = mercator::FromLatLon(ll.latitude, ll.longitude);
    mark.m_properties["dirtroam.gpx"] = origin;
    mark.m_color.m_predefinedColor = kml::PredefinedColor::Orange;
    auto const id = edit.CreateBookmark(std::move(mark))->GetId();
    edit.AttachBookmark(id, group);
  }
  edit.SetIsVisible(group, true);
  return @(trackId);
}

- (void)recenterDirtRoamNorthUp:(BOOL)northUp
{
  auto & framework = GetFramework();
  // NextMode also *cancels* a pending location request. Only advance from off.
  if (framework.GetMyPositionMode() == location::NotFollowNoPosition)
    framework.SwitchMyPositionNextMode();
  [MWMFrameworkHelper setCarPlayNorthUp:northUp recenter:YES];
}

- (void)centerDirtRoamPointAt:(CLLocationCoordinate2D)coordinate
{
  if (!CLLocationCoordinate2DIsValid(coordinate))
    return;
  auto & framework = GetFramework();
  framework.DeactivateMapSelection();
  framework.StopLocationFollow();
  framework.SetViewportCenter(mercator::FromLatLon(coordinate.latitude, coordinate.longitude), 16, true, true);
}

- (void)setDirtRoamVisiblePointIDs:(NSArray<NSNumber *> *)pointIDs
{
  std::optional<kml::MarkIdSet> visible;
  if (pointIDs != nil)
  {
    visible.emplace();
    for (NSNumber * value in pointIDs)
      visible->insert(value.unsignedLongLongValue);
  }
  GetFramework().GetBookmarkManager().SetBookmarkDisplayFilter(visible);
}

- (void)setDirtRoamPreviewTrack:(NSNumber *)trackID
{
  auto const id = trackID ? trackID.unsignedLongLongValue : kml::kInvalidTrackId;
  GetFramework().GetBookmarkManager().SetTrackPreview(id);
}

- (CGFloat)dirtRoamNorthAngle
{
  if (!m_trailScreen)
    return 0;
  // Geographic north is +Y in Mercator. UIKit rotates clockwise from the upward (−Y) vector.
  auto const & screen = *m_trailScreen;
  auto const center = screen.GetOrg();
  auto const north = screen.GtoP(center + m2::PointD(0, screen.GetScale() * 32)) - screen.GtoP(center);
  if (!std::isfinite(north.x) || !std::isfinite(north.y) || (north.x == 0 && north.y == 0))
    return 0;
  return std::atan2(north.x, -north.y);
}

- (void)fitDirtRoamPoints:(NSArray<CLLocation *> *)points
{
  m2::RectD rect;
  for (CLLocation * point in points)
  {
    auto const p = point.coordinate;
    if (CLLocationCoordinate2DIsValid(p))
      rect.Add(mercator::FromLatLon(p.latitude, p.longitude));
  }
  if (!rect.IsValid())
    return;

  // Adjust the camera only. Never select a different track or expose a hidden collection.
  auto & framework = GetFramework();
  framework.StopLocationFollow();
  if (rect.SizeX() == 0 && rect.SizeY() == 0)
  {
    framework.SetViewportCenter(rect.Center(), 16, true, true);
    return;
  }
  rect.Add(mercator::RectByCenterXYAndSizeInMeters(rect.Center(), 120.0));
  rect.Scale(1.3);
  CGRect const bounds = CGRectMake(rect.minX(), rect.minY(), rect.SizeX(), rect.SizeY());
  if (![self fitDirtRouteBounds:bounds])
    framework.ShowRect(rect, true /* animation */, true /* useVisibleViewport */);
}

- (void)pointNorth
{
  GetFramework().StopLocationFollow();
  GetFramework().Rotate(0, true);
}

// Use the same animated pose, heading and projection as the navigation arrow, including on CarPlay.
- (BOOL)applyDirtRoamVehicle:(UIImage *)image
{
  auto engine = GetFramework().GetDrapeEngine();
  if (!engine)
    return NO;
  if (!image)
  {
    engine->SetCustomArrow3d(std::nullopt);
    return YES;
  }

  // Drape requires a power-of-two RGBA texture. The mesh faces the viewer (-z), with +y forward.
  NSString * directory = [NSTemporaryDirectory() stringByAppendingPathComponent:@"DirtRoamVehicle"];
  if (![NSFileManager.defaultManager createDirectoryAtPath:directory
                               withIntermediateDirectories:YES attributes:nil error:nil])
    return NO;
  NSString * model = [directory stringByAppendingPathComponent:@"position.obj"];
  NSString * texture = [directory stringByAppendingPathComponent:@"position.png"];
  NSString * quad = @"v -1.85 1.85 0\nv 1.85 1.85 0\nv 1.85 -1.85 0\nv -1.85 -1.85 0\n"
                     "vt 0 1\nvt 1 1\nvt 1 0\nvt 0 0\nvn 0 0 -1\n"
                     "f 1/1/1 2/2/1 3/3/1\nf 1/1/1 3/3/1 4/4/1\n";
  UIGraphicsImageRendererFormat * format = [UIGraphicsImageRendererFormat defaultFormat];
  format.scale = 1;
  format.opaque = NO;
  format.preferredRange = UIGraphicsImageRendererFormatRangeStandard;
  UIGraphicsImageRenderer * canvas = [[UIGraphicsImageRenderer alloc] initWithSize:CGSizeMake(128, 128) format:format];
  NSData * png = [canvas PNGDataWithActions:^(UIGraphicsImageRendererContext * context) {
    [image drawInRect:CGRectMake(0, 0, 128, 128)];
  }];
  if (![quad writeToFile:model atomically:YES encoding:NSUTF8StringEncoding error:nil] ||
      ![png writeToFile:texture atomically:YES])
    return NO;

  df::Arrow3dCustomDecl marker;
  marker.m_arrowMeshPath = model.UTF8String;
  marker.m_arrowMeshTexturePath = texture.UTF8String;
  engine->SetCustomArrow3d(std::move(marker));
  return YES;
}

- (void)setDirtRoamOnlineActive:(BOOL)active
{
  [m_trailHUD setOnlineMapActive:active];
}

- (void)updateDirtRoamTopo:(BOOL)enabled
{
  GetFramework().SetDirtRoamTopo(enabled);
  [m_trailHUD updateAttribution];
}

- (void)refreshDirtRoam
{
  if (_controlsManager)
    [m_trailHUD refresh];
}

+ (MapViewController *)sharedController
{
  return [MapsAppDelegate theApp].mapViewController;
}

#pragma mark - PlacePage

- (void)showOrUpdatePlacePage:(PlacePageData *)data
{
  // Map API requests deselect and select in one call: remove the closing page before showing the new one.
  [self.placePageVC finishClosingIfNeeded];

  if (self.searchManager.isSearching)
    [self.searchManager placeOnMapSelectedWithFitsBesideSearch:self.placePageFitsBesideSearch];

  self.controlsManager.trafficButtonHidden = YES;
  if (self.placePageVC != nil)
  {
    [PlacePageBuilder update:self.placePageVC with:data];
    return;
  }

  [self showPlacePageFor:data];
}

- (void)showPlacePageFor:(PlacePageData *)data
{
  self.placePageContainer.hidden = NO;
  self.placePageVC = [PlacePageBuilder buildFor:data];
  [self addChildViewController:self.placePageVC];
  [self.placePageContainer addSubview:self.placePageVC.view];
  self.placePageVC.view.translatesAutoresizingMaskIntoConstraints = NO;
  [NSLayoutConstraint activateConstraints:@[
    [self.placePageVC.view.topAnchor constraintEqualToAnchor:self.placePageContainer.topAnchor],
    [self.placePageVC.view.leadingAnchor constraintEqualToAnchor:self.placePageContainer.leadingAnchor],
    [self.placePageVC.view.bottomAnchor constraintEqualToAnchor:self.placePageContainer.bottomAnchor],
    [self.placePageVC.view.trailingAnchor constraintEqualToAnchor:self.placePageContainer.trailingAnchor]
  ]];
  [self.placePageVC didMoveToParentViewController:self];
  [self refreshDirtRoam];
  [self updatePlacePageContainerConstraints];
  [self keepPlacePageBesideSearch];
  [self.view layoutIfNeeded];
}

- (void)setupPlacePageContainer
{
  self.placePageContainer = [[TouchTransparentView alloc] initWithFrame:self.view.bounds];
  self.placePageContainer.translatesAutoresizingMaskIntoConstraints = NO;
  [self.view addSubview:self.placePageContainer];
  [self.view bringSubviewToFront:self.placePageContainer];

  self.placePageLeadingConstraint =
      [self.placePageContainer.leadingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.leadingAnchor];
  if (IPAD)
    self.placePageLeadingConstraint.priority = UILayoutPriorityDefaultLow;

  self.placePageWidthConstraint =
      [self.placePageContainer.widthAnchor constraintEqualToConstant:kPlacePageCompactWidth];
  self.placePageTrailingConstraint =
      [self.placePageContainer.trailingAnchor constraintEqualToAnchor:self.view.safeAreaLayoutGuide.trailingAnchor];

  self.placePageTopConstraint = [self.placePageContainer.topAnchor constraintEqualToAnchor:self.view.topAnchor];
  self.placePageBottomConstraint =
      [self.placePageContainer.bottomAnchor constraintEqualToAnchor:self.view.bottomAnchor];
  self.placePageBottomLimitConstraint =
      [self.placePageContainer.bottomAnchor constraintLessThanOrEqualToAnchor:self.view.bottomAnchor];

  self.placePageLeadingConstraint.active = YES;
  self.placePageTopConstraint.active = YES;

  [self updatePlacePageContainerConstraints];
}

- (void)setupSearchContainer
{
  if (self.searchContainer != nil)
  {
    [self.view bringSubviewToFront:self.searchContainer];
    return;
  }
  self.searchContainer = [[TouchTransparentView alloc] initWithFrame:self.view.bounds];
  [self.view addSubview:self.searchContainer];
  [self.view bringSubviewToFront:self.searchContainer];
  self.searchContainer.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
}

- (void)updatePlacePageContainerConstraints
{
  BOOL const usesTabletLayout = self.view.usesTabletLayout;
  BOOL const isCompactHeight = self.traitCollection.verticalSizeClass == UIUserInterfaceSizeClassCompact;
  BOOL const isLimitedWidth = usesTabletLayout || isCompactHeight;
  self.placePageLeadingConstraint.constant = usesTabletLayout ? kPlacePageLeadingOffset : 0;
  // The iPad side panel yields to Search beside it. The sheet keeps the full width over the beside-Search constraint
  // and content hugging. Never Required: an installed constraint can't switch to or from it.
  if (IPAD)
    self.placePageLeadingConstraint.priority =
        usesTabletLayout ? UILayoutPriorityDefaultLow : UILayoutPriorityRequired - 1;

  CGFloat const safeTop = self.view.safeAreaInsets.top;
  // The status bar occupies the top-right corner on unfolded Duo in both landscape orientations.
  BOOL const duoPanelOnRight =
      usesTabletLayout && !IPAD &&
      self.view.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft;
  CGFloat const tabletTop = duoPanelOnRight ? MAX(safeTop, kPlacePageTabletTopInset) : kPlacePageTabletTopInset;
  // Match search and route preview: in phone landscape keep at least 8 pt from the frame, below any top safe area.
  self.placePageTopConstraint.constant = usesTabletLayout ? tabletTop
                                       : isCompactHeight  ? MAX(safeTop, kPlacePagePhoneLandscapeTopInset)
                                                          : safeTop;
  self.placePageBottomConstraint.active = !usesTabletLayout;
  self.placePageBottomLimitConstraint.active = usesTabletLayout;

  if (isLimitedWidth)
  {
    [self.placePageTrailingConstraint setActive:NO];
    [self.placePageWidthConstraint setActive:YES];
  }
  else
  {
    [self.placePageWidthConstraint setActive:NO];
    [self.placePageTrailingConstraint setActive:YES];
  }
}

// Installed on the Place Page view, so UIKit removes the constraint together with it.
- (void)keepPlacePageBesideSearch
{
  // Search always sits on the left, so in RTL it never shares the place page's leading edge.
  if (IPAD && self.searchViewAvailableArea &&
      self.view.effectiveUserInterfaceLayoutDirection != UIUserInterfaceLayoutDirectionRightToLeft)
  {
    NSLayoutConstraint * leadingToSearchConstraint = [self.placePageVC.view.leadingAnchor
        constraintGreaterThanOrEqualToAnchor:self.searchViewAvailableArea.trailingAnchor
                                    constant:kPlacePageLeadingOffset];
    leadingToSearchConstraint.priority = UILayoutPriorityDefaultHigh;
    leadingToSearchConstraint.active = YES;
  }
}

// iPad keeps Search open beside the Place Page only while both panels fit, otherwise Search hides as on iPhone.
- (BOOL)placePageFitsBesideSearch
{
  // The phone layout shows Search as a sheet that the Place Page always replaces.
  if (!IPAD || !self.view.usesTabletLayout)
    return NO;
  // Search is on the physical left. In RTL the Place Page also keeps its leading offset from the right edge.
  BOOL const isRTL = self.view.effectiveUserInterfaceLayoutDirection == UIUserInterfaceLayoutDirectionRightToLeft;
  CGFloat const requiredWidth = CGRectGetWidth(self.searchViewAvailableArea.frame) + kPlacePageLeadingOffset +
                                kPlacePageCompactWidth + (isRTL ? kPlacePageLeadingOffset : 0);
  return CGRectGetMaxX(self.view.safeAreaLayoutGuide.layoutFrame) >= requiredWidth;
}

- (void)updatePlacePageFitBesideSearch
{
  BOOL const fits = self.placePageFitsBesideSearch;
  if (fits == self.appliedPlacePageFitsBesideSearch)
    return;
  self.appliedPlacePageFitsBesideSearch = fits;
  [self.searchManager placePageFitDidChange:fits];
}

- (void)dismissPlacePage
{
  GetFramework().DeactivateMapSelection();
}

- (BOOL)isMapFullyVisible
{
  BOOL const isMapVisible = self.isMapVisible && self.navigationController.visibleViewController == self;
  BOOL const isPlacePageClosed = self.placePageVC == nil;
  BOOL const isNavigationDashboardClosed = self.navigationDashboardManager.state == MWMNavigationDashboardStateClosed;
  BOOL const isSearchingClosed = !self.searchManager.isSearching;
  BOOL const isAlertControllerClosed = !self.alertController.isAlertDisplayed;
  return isMapVisible && isPlacePageClosed && isNavigationDashboardClosed && isSearchingClosed &&
         isAlertControllerClosed;
}

- (void)hideRegularPlacePage
{
  [self stopObservingTrackRecordingUpdates];
  [self.placePageVC closeWithCompletion:^{
    [self.placePageVC willMoveToParentViewController:nil];
    [self.placePageVC.view removeFromSuperview];
    [self.placePageVC removeFromParentViewController];
    self.placePageVC = nil;
    self.placePageContainer.hidden = YES;
    [self restoreTrailControlsIfNeeded];
    [self refreshDirtRoam];
  }];
}

- (void)hidePlacePage
{
  if (self.placePageVC != nil)
    [self hideRegularPlacePage];
  self.controlsManager.trafficButtonHidden = NO;
}

- (void)onMapObjectDeselected
{
  [self hidePlacePage];
  BOOL const isSearching = self.searchManager.isSearching;
  BOOL const isNavigationDashboardHidden = self.navigationDashboardManager.state == MWMNavigationDashboardStateHidden ||
                                           self.navigationDashboardManager.state == MWMNavigationDashboardStateClosed;
  if (isSearching)
  {
    // The core reports dismissal before clearing the selection. An update without data means the object vanished.
    BOOL const restoreSearch = isNavigationDashboardHidden || !PlacePageData.hasData;
    [self.searchManager placeOnMapDeselectedWithRestoreSearch:restoreSearch];
  }
  else if (isNavigationDashboardHidden)
    [self.navigationDashboardManager onSelectPlacePage:NO];
  // Always show the controls during the navigation or planning mode.
  if (!isNavigationDashboardHidden)
    self.controlsManager.hidden = NO;
}

// Selection, navigation and distraction-free mode have independent lifetimes.
// Returning to an idle phone map must not inherit a previous hidden tab bar.
- (void)restoreTrailControlsIfNeeded
{
  if (m_trailHUD.isPlanning)
    return;
  if (UIDevice.currentDevice.userInterfaceIdiom != UIUserInterfaceIdiomPhone ||
      self.controlsView.isHidden || [MWMCarPlayService shared].isCarplayActivated ||
      self.navigationController.topViewController != self || self.searchManager.isSearching ||
      self.navigationDashboardManager.state != MWMNavigationDashboardStateClosed || self.placePageVC != nil)
    return;
  self.controlsManager.hidden = NO;
  if (self.controlsManager.menuState == MWMBottomMenuStateHidden)
    self.controlsManager.menuState = self.controlsManager.closedMenuState;
}

- (void)onSwitchFullScreen
{
  if (m_trailHUD.isPlanning)
    return;
  if (self.placePageVC != nil && UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPhone)
  {
    [self dismissPlacePage];
    return;
  }
  BOOL const isNavigationDashboardHidden = self.navigationDashboardManager.state == MWMNavigationDashboardStateClosed;
  if (!self.searchManager.isSearching && isNavigationDashboardHidden)
  {
    if (!self.controlsManager.hidden)
    {
      [self dismissPlacePage];
      if (UIDevice.currentDevice.userInterfaceIdiom != UIUserInterfaceIdiomPhone)
        [Toast showWithText:L(@"long_tap_toast")];
    }
    self.controlsManager.hidden = !self.controlsManager.hidden;
  }
}

- (void)onMapObjectSelected
{
  if (!PlacePageData.hasData)
    return;
  [self.navigationDashboardManager onSelectPlacePage:YES];
  PlacePageData * data = [[PlacePageData alloc] initWithLocalizationProvider:[[OpeinigHoursLocalization alloc] init]];
  [self stopObservingTrackRecordingUpdates];
  [self showOrUpdatePlacePage:data];
}

- (void)onMapObjectUpdated
{
  if (!PlacePageData.hasData)
  {
    [self onMapObjectDeselected];
    return;
  }
  PlacePageData * data = [[PlacePageData alloc] initWithLocalizationProvider:[[OpeinigHoursLocalization alloc] init]];
  [self showOrUpdatePlacePage:data];
}

- (void)checkMaskedPointer:(UITouch *)touch withEvent:(df::TouchEvent &)e
{
  int64_t id = reinterpret_cast<int64_t>(touch);
  int8_t pointerIndex = df::TouchEvent::INVALID_MASKED_POINTER;
  if (e.GetFirstTouch().m_id == id)
    pointerIndex = 0;
  else if (e.GetSecondTouch().m_id == id)
    pointerIndex = 1;

  if (e.GetFirstMaskedPointer() == df::TouchEvent::INVALID_MASKED_POINTER)
    e.SetFirstMaskedPointer(pointerIndex);
  else
    e.SetSecondMaskedPointer(pointerIndex);
}

- (void)sendTouchType:(df::TouchEvent::ETouchType)type withTouches:(NSSet *)touches andEvent:(UIEvent *)event
{
  if ([MWMCarPlayService shared].isCarplayActivated)
    return;

  NSArray * allTouches = [[event allTouches] allObjects];
  if ([allTouches count] < 1)
    return;

  UIView * v = self.mapView;
  CGFloat const scaleFactor = v.contentScaleFactor;

  df::TouchEvent e;
  UITouch * touch = [allTouches objectAtIndex:0];
  CGPoint const pt = [touch locationInView:v];

  if (self.searchManager.isSearching && type == df::TouchEvent::TOUCH_MOVE)
    [self.searchManager setMapIsDragging];

  e.SetTouchType(type);

  df::Touch t0;
  t0.m_location = m2::PointD(pt.x * scaleFactor, pt.y * scaleFactor);
  t0.m_id = reinterpret_cast<int64_t>(touch);
  if ([self hasForceTouch])
    t0.m_force = touch.force / touch.maximumPossibleForce;
  e.SetFirstTouch(t0);

  if (allTouches.count > 1)
  {
    UITouch * touch = [allTouches objectAtIndex:1];
    CGPoint const pt = [touch locationInView:v];

    df::Touch t1;
    t1.m_location = m2::PointD(pt.x * scaleFactor, pt.y * scaleFactor);
    t1.m_id = reinterpret_cast<int64_t>(touch);
    if ([self hasForceTouch])
      t1.m_force = touch.force / touch.maximumPossibleForce;
    e.SetSecondTouch(t1);
  }

  NSArray * toggledTouches = [touches allObjects];
  if (toggledTouches.count > 0)
    [self checkMaskedPointer:[toggledTouches objectAtIndex:0] withEvent:e];

  if (toggledTouches.count > 1)
    [self checkMaskedPointer:[toggledTouches objectAtIndex:1] withEvent:e];

  Framework & f = GetFramework();
  f.TouchEvent(e);
}

- (BOOL)hasForceTouch
{
  return self.view.traitCollection.forceTouchCapability == UIForceTouchCapabilityAvailable;
}

- (void)touchesBegan:(NSSet *)touches withEvent:(UIEvent *)event
{
  [self sendTouchType:df::TouchEvent::TOUCH_DOWN withTouches:touches andEvent:event];
}

- (void)touchesMoved:(NSSet *)touches withEvent:(UIEvent *)event
{
  [m_trailHUD pauseRoutePreview];
  [self sendTouchType:df::TouchEvent::TOUCH_MOVE withTouches:nil andEvent:event];
}

- (void)touchesEnded:(NSSet *)touches withEvent:(UIEvent *)event
{
  [self sendTouchType:df::TouchEvent::TOUCH_UP withTouches:touches andEvent:event];
}

- (void)touchesCancelled:(NSSet *)touches withEvent:(UIEvent *)event
{
  [self sendTouchType:df::TouchEvent::TOUCH_CANCEL withTouches:touches andEvent:event];
}

#pragma mark - ViewController lifecycle

- (void)viewWillTransitionToSize:(CGSize)size
       withTransitionCoordinator:(id<UIViewControllerTransitionCoordinator>)coordinator
{
  [super viewWillTransitionToSize:size withTransitionCoordinator:coordinator];
  [self.alertController viewWillTransitionToSize:size withTransitionCoordinator:coordinator];
  [self.controlsManager viewWillTransitionToSize:size withTransitionCoordinator:coordinator];
}

- (void)updateMapFontScaleFactor
{
  double const scaleFactor =
      [MapFontScaleFactor valueForContentSizeCategory:self.traitCollection.preferredContentSizeCategory];
  [MWMFrameworkHelper setMapFontScaleFactor:scaleFactor];
}

- (void)traitCollectionDidChange:(UITraitCollection *)previousTraitCollection
{
  [super traitCollectionDidChange:previousTraitCollection];

  if (previousTraitCollection == nil || ![previousTraitCollection.preferredContentSizeCategory
                                            isEqualToString:self.traitCollection.preferredContentSizeCategory])
    [self updateMapFontScaleFactor];
}

- (void)didReceiveMemoryWarning
{
  GetFramework().MemoryWarning();
  [super didReceiveMemoryWarning];
}

- (void)onTerminate
{
  [self.mapView deallocateNative];
}

- (void)onGetFocus:(BOOL)isOnFocus
{
  self.needDeferFocusNotification = (self.mapView == nil);
  self.deferredFocusValue = isOnFocus;
  [self.mapView setPresentAvailable:isOnFocus];
}

- (void)viewWillAppear:(BOOL)animated
{
  [super viewWillAppear:animated];

  [self updateMapFontScaleFactor];

  if (self.navigationDashboardManager.state == MWMNavigationDashboardStateClosed)
    self.controlsManager.menuState = self.controlsManager.closedMenuState;

  [self updateStatusBarStyle];
  GetFramework().SetRenderingEnabled();
  GetFramework().InvalidateRendering();
  [self showViralAlertIfNeeded];
  [self checkAuthorization];
  [MWMRouter updateRoute];
  self.isMapVisible = YES;
}

- (void)viewDidLoad
{
  [super viewDidLoad];
  [self setupPlacePageContainer];
  [self setupSearchContainer];

  [self setupTrackPadGestureRecognizers];
  m_trailHUD = [[DirtRoamMap alloc] initWithOwner:self];
  if (UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPhone)
    GetFramework().SetDirtRoamTopo([NSUserDefaults.standardUserDefaults boolForKey:@"DirtRoam.onlineTopo"]);

  self.title = L(@"map");

  // mapView can be uninitialized when onGetFocus is called, which can lead to missing
  // the onGetFocus call and a deadlock on start. Defer the call until mapView exists.
  if (self.needDeferFocusNotification)
    [self onGetFocus:self.deferredFocusValue];

  [MWMRouter restoreRouteIfNeeded];

  self.view.clipsToBounds = YES;
  [MWMKeyboard addObserver:self];

  if ([FirstSession isFirstSession])
  {
    [MWMLocationManager start];
    dispatch_async(dispatch_get_main_queue(),
                   ^{ [MWMFrameworkHelper processFirstLaunch:[MWMLocationManager isStarted]]; });
  }
  else
  {
    [self processMyPositionStateModeEvent:[MWMLocationManager isLocationProhibited]
                                              ? MWMMyPositionModeNotFollowNoPosition
                                              : MWMMyPositionModePendingPosition];
  }

  if (self.navigationDashboardManager.state == MWMNavigationDashboardStateClosed)
    self.controlsManager.menuState = self.controlsManager.closedMenuState;

  // Added in https://github.com/organicmaps/organicmaps/pull/7333
  // After all users migrate to OAuth2 we can remove next code
  [self migrateOAuthCredentials];

  // On iPhone the map already shows the resumed recording and its controls.
  if (UIDevice.currentDevice.userInterfaceIdiom != UIUserInterfaceIdiomPhone && self.trackRecordingManager.isActive)
    [self showTrackRecordingPlacePage];

  /// @todo: Uncomment update dialog when will be ready to handle big traffic bursts.
  /*
  if (!DeepLinkHandler.shared.hasPendingColdLaunchDeepLink)
  {
    auto const todo = GetFramework().ToDoAfterUpdate();
    switch (todo) {
      case Framework::DoAfterUpdate::Migrate:
      case Framework::DoAfterUpdate::Nothing:
        break;
      case Framework::DoAfterUpdate::AutoupdateMaps:
      case Framework::DoAfterUpdate::AskForUpdateMaps:
        [self presentViewController:[MWMAutoupdateController instanceWithPurpose:todo] animated:YES completion:nil];
        break;
    }
  }
  */
}

- (void)viewDidAppear:(BOOL)animated
{
  [super viewDidAppear:animated];
  [self restoreTrailControlsIfNeeded];
  // Cold start deep links should be handled when the map is initialized.
  // Otherwise PP container view is nil, or there is no animation/selection of the point.
  if (DeepLinkHandler.shared.hasPendingColdLaunchDeepLink)
    (void)[DeepLinkHandler.shared handlePendingDeepLink];
  else if (UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPhone && !self.controlsView.isHidden && [self isMapFullyVisible] && !self.presentedViewController &&
           ![MWMRouter isRoutingActive] && !self.trackRecordingManager.isActive)
    [DirtRoamWelcome presentIfNeededOn:self];
  [self refreshDirtRoam];
}

- (void)viewWillLayoutSubviews
{
  [super viewWillLayoutSubviews];
  [_downloadDialog updateTrailInsets];
  if (self.placePageContainer)
    [self updatePlacePageContainerConstraints];
}

- (void)viewDidLayoutSubviews
{
  [super viewDidLayoutSubviews];
  [self updatePlacePageFitBesideSearch];
  if (!self.mapView.drapeEngineCreated && !MapsAppDelegate.isTestsEnvironment)
    [self.mapView createDrapeEngine];
}

- (void)applyTheme
{
  [super applyTheme];
  [MapsAppDelegate customizeAppearance];
}

- (void)setupTrackPadGestureRecognizers
{
  if (!NSProcessInfo.processInfo.isiOSAppOnMac)
    return;
  // Mouse zoom
  UIPanGestureRecognizer * panRecognizer = [[UIPanGestureRecognizer alloc] initWithTarget:self
                                                                                   action:@selector(handlePan:)];
  panRecognizer.allowedScrollTypesMask = UIScrollTypeMaskAll;
  panRecognizer.allowedTouchTypes = @[@(UITouchTypeIndirect)];
  [self.view addGestureRecognizer:panRecognizer];

  // Trackpad zoom
  UIPinchGestureRecognizer * pinchRecognizer =
      [[UIPinchGestureRecognizer alloc] initWithTarget:self action:@selector(handlePinch:)];
  pinchRecognizer.allowedTouchTypes = @[@(UITouchTypeIndirect)];
  pinchRecognizer.delegate = self;
  [self.view addGestureRecognizer:pinchRecognizer];

  // Trackpad rotation
  UIRotationGestureRecognizer * rotationRecognizer =
      [[UIRotationGestureRecognizer alloc] initWithTarget:self action:@selector(handleRotation:)];
  rotationRecognizer.allowedTouchTypes = @[@(UITouchTypeIndirect | UITouchTypeDirect)];
  rotationRecognizer.delegate = self;
  [self.view addGestureRecognizer:rotationRecognizer];

  // Pointer location
  UIHoverGestureRecognizer * hoverRecognizer =
      [[UIHoverGestureRecognizer alloc] initWithTarget:self action:@selector(handlePointerHover:)];
  hoverRecognizer.allowedTouchTypes = @[@(UITouchTypeIndirectPointer)];
  [self.view addGestureRecognizer:hoverRecognizer];
}

- (void)showViralAlertIfNeeded
{
  NSUserDefaults * ud = NSUserDefaults.standardUserDefaults;

  using namespace osm_auth_ios;
  if (!AuthorizationIsNeedCheck() || [ud objectForKey:kUDViralAlertWasShown] || !AuthorizationHaveCredentials())
    return;

  if (osm::Editor::Instance().GetStats().m_edits.size() < 2)
    return;

  if (!Platform::IsConnected())
    return;

  [self.alertController presentEditorViralAlert];

  [ud setObject:[NSDate date] forKey:kUDViralAlertWasShown];
}

- (void)viewWillDisappear:(BOOL)animated
{
  [super viewWillDisappear:animated];

  // The shared EAGLView may already be hosted by CarPlay while the phone controller disappears.
  if (![MWMCarPlayService shared].isCarplayActivated)
    GetFramework().SetRenderingDisabled(false);
  self.isMapVisible = NO;
}

- (BOOL)prefersStatusBarHidden
{
  return NO;
}
- (UIStatusBarStyle)preferredStatusBarStyle
{
  MWMMapViewControlsManager * manager = _controlsManager;
  if (manager)
    return manager.preferredStatusBarStyle;
  return UIStatusBarStyleDefault;
}

- (void)updateStatusBarStyle
{
  [self setNeedsStatusBarAppearanceUpdate];
}

- (void)migrateOAuthCredentials
{
  if (osm_auth_ios::AuthorizationHaveOAuth1Credentials())
  {
    osm_auth_ios::AuthorizationClearOAuth1Credentials();
    [self.alertController presentOsmReauthAlert];
  }
}

- (id)initWithCoder:(NSCoder *)coder
{
  NSLog(@"MapViewController initWithCoder Started");
  self = [super initWithCoder:coder];
  if (self)
    [self initialize];

  NSLog(@"MapViewController initWithCoder Ended");
  return self;
}

- (void)initialize
{
  self.listeners = [NSHashTable<id<MWMLocationModeListener>> weakObjectsHashTable];
  self.availableAreaInsetsMap = [NSMapTable weakToStrongObjectsMapTable];
  Framework & f = GetFramework();
  // TODO: Review and improve this code.
  f.SetMapEditTapHandler([self](m2::PointD const & point)
  {
    if (!m_trailHUD.isPlanning || self.controlsView.isHidden)
      return false;
    auto const ll = mercator::ToLatLon(point);
    return static_cast<bool>([m_trailHUD consumeEditTap:CLLocationCoordinate2DMake(ll.m_lat, ll.m_lon)]);
  });
  f.SetPlacePageListeners([self]() { [self onMapObjectSelected]; }, [self]() { [self onMapObjectDeselected]; },
                          [self]() { [self onMapObjectUpdated]; }, [self]() { [self onSwitchFullScreen]; });
  // TODO: Review and improve this code.
  f.SetMyPositionModeListener([self](location::EMyPositionMode mode, bool routingActive)
  {
    // TODO: Two global listeners are subscribed to the same event from the core.
    // Probably it's better to subscribe only wnen needed and usubscribe in other cases.
    // May be better solution would be multiobservers support in the C++ core.
    [self processMyPositionStateModeEvent:location_helpers::mwmMyPositionMode(mode)];
  });

  self.userTouchesAction = UserTouchesActionNone;
  [[MWMBookmarksManager sharedManager] addObserver:self];
  [[MWMBookmarksManager sharedManager] loadBookmarks];
  [MWMFrameworkListener addObserver:self];
}

- (void)dealloc
{
  [[MWMBookmarksManager sharedManager] removeObserver:self];
  [MWMFrameworkListener removeObserver:self];
}

- (void)addListener:(id<MWMLocationModeListener>)listener
{
  [self.listeners addObject:listener];
}

- (void)removeListener:(id<MWMLocationModeListener>)listener
{
  [self.listeners removeObject:listener];
}

#pragma mark - Open controllers
- (void)openMenu
{
  // The menu belongs to the map, so a link that arrives over another screen returns to the map first.
  // Open it after the pop: viewWillAppear restores the closed state of the map controls.
  UINavigationController * navigationController = self.navigationController;
  [navigationController popToRootViewControllerAnimated:YES];
  id<UIViewControllerTransitionCoordinator> coordinator = navigationController.transitionCoordinator;
  if (!coordinator)
  {
    [self.controlsManager openMenuFromDeepLink];
    return;
  }
  // A link handled during the pop replaces this one, so the menu must not cover its destination.
  NSURL * url = DeepLinkHandler.shared.url;
  [coordinator animateAlongsideTransition:nil
                               completion:^(id<UIViewControllerTransitionCoordinatorContext>) {
                                 if ([DeepLinkHandler.shared.url isEqual:url])
                                   [self.controlsManager openMenuFromDeepLink];
                               }];
}

- (void)openSettings
{
  // Opening Settings from a link or the menu also closes the menu or layers sheet covering the map.
  MWMMapViewControlsManager * controlsManager = self.controlsManager;
  MWMBottomMenuState const menuState = controlsManager.menuState;
  if (menuState == MWMBottomMenuStateActive || menuState == MWMBottomMenuStateLayers)
    controlsManager.menuState = controlsManager.closedMenuState;
  // Switching apps to open a link outlasts the short menu/Layers animations,
  // so normal cross-app links need no modal-transition queue.
  [SettingsBuilder showRootIn:self.navigationController];
}

- (void)openMapsDownloader:(MWMMapDownloaderMode)mode
{
  [self performSegueWithIdentifier:kDownloaderSegue sender:@(mode)];
}

- (void)openEditor
{
  [self performSegueWithIdentifier:kEditorSegue sender:self.controlsManager.featureHolder];
}

- (void)openBookmarkEditor
{
  [self performSegueWithIdentifier:kPP2BookmarkEditingSegue sender:nil];
}

- (void)openFullPlaceDescriptionWithHtml:(NSString *)htmlString
{
  WebViewController * descriptionViewController =
      [[PlacePageDescriptionViewController alloc] initWithHtml:htmlString
                                                       baseUrl:nil
                                                         title:L(@"place_description_title")];
  descriptionViewController.openInSafari = YES;
  [self.navigationController pushViewController:descriptionViewController animated:YES];
}

- (void)openDrivingOptions
{
  [self.navigationController pushViewController:[SettingsBuilder buildRoutingOptionsWithRouterType:MWMRouter.renderType]
                                       animated:YES];
}

- (void)processMyPositionStateModeEvent:(MWMMyPositionMode)mode
{
  self.currentPositionMode = mode;
  [MWMLocationManager setMyPositionMode:mode];
  [[MWMSideButtons buttons] processMyPositionStateModeEvent:mode];
  NSArray<id<MWMLocationModeListener>> * objects = self.listeners.allObjects;
  for (id<MWMLocationModeListener> object in objects)
    [object processMyPositionStateModeEvent:mode];
  self.disableStandbyOnLocationStateMode = NO;
  switch (mode)
  {
  case MWMMyPositionModeNotFollowNoPosition: [MWMLocationManager stop]; break;
  case MWMMyPositionModePendingPosition:
    [MWMLocationManager start];
    if (![MWMLocationManager isStarted])
      [self processMyPositionStateModeEvent:MWMMyPositionModeNotFollowNoPosition];
    break;
  case MWMMyPositionModeNotFollow: break;
  case MWMMyPositionModeFollow:
  case MWMMyPositionModeFollowAndRotate: self.disableStandbyOnLocationStateMode = YES; break;
  }
}

#pragma mark - MWMFrameworkDrapeObserver

- (void)processViewportCountryEvent:(CountryId const &)countryId
{
  [self.downloadDialog processViewportCountryEvent:countryId];
}

#pragma mark - Authorization

- (void)checkAuthorization
{
  using namespace osm_auth_ios;
  BOOL const isAfterEditing = AuthorizationIsNeedCheck() && !AuthorizationHaveCredentials();
  if (isAfterEditing)
  {
    AuthorizationSetNeedCheck(NO);
    if (!Platform::IsConnected())
      return;
    [self.alertController presentOsmAuthAlert];
  }
}

#pragma mark - 3d touch

- (void)performAction:(NSString *)action
{
  [self.navigationController popToRootViewControllerAnimated:NO];
  if (self.isViewLoaded)
  {
    [MWMRouter stopRouting];
    if ([action isEqualToString:@"app.organicmaps.3daction.bookmarks"])
      [self.bookmarksCoordinator open];
    else if ([action isEqualToString:@"app.organicmaps.3daction.search"])
      [self.searchManager startSearchingWithIsRouting:NO];
    else if ([action isEqualToString:@"app.organicmaps.3daction.route"])
      [self.controlsManager onRoutePrepare];
    else if ([action isEqualToString:@"app.organicmaps.3daction.report_bug"])
      [MailComposer sendBugReportWithTitle:@"Bug Report / DirtRoam"];
  }
  else
    dispatch_async(dispatch_get_main_queue(), ^{ [self performAction:action]; });
}

#pragma mark - ShowDialog callback

- (void)presentDisabledLocationAlert
{
  [self.alertController presentDisabledLocationAlert];
}
- (void)setDisableStandbyOnLocationStateMode:(BOOL)disableStandbyOnLocationStateMode
{
  if (_disableStandbyOnLocationStateMode == disableStandbyOnLocationStateMode)
    return;
  _disableStandbyOnLocationStateMode = disableStandbyOnLocationStateMode;
  if (disableStandbyOnLocationStateMode)
    [[MapsAppDelegate theApp] disableStandby];
  else
    [[MapsAppDelegate theApp] enableStandby];
}

#pragma mark - Segue

- (void)prepareForSegue:(UIStoryboardSegue *)segue sender:(id)sender
{
  if ([segue.identifier isEqualToString:kEditorSegue])
  {
    MWMEditorViewController * dvc = segue.destinationViewController;
    [dvc setFeatureToEdit:static_cast<id<MWMFeatureHolder>>(sender).featureId];
  }
  else if ([segue.identifier isEqualToString:kDownloaderSegue])
  {
    MWMDownloadMapsViewController * dvc = segue.destinationViewController;
    NSNumber * mode = sender;
    dvc.mode = (MWMMapDownloaderMode)mode.integerValue;
  }
  else if ([segue.identifier isEqualToString:kCategorySelectorSegue])
  {
    MWMObjectsCategorySelectorController * dvc = segue.destinationViewController;
    m2::PointD position;
    [(NSValue *)sender getValue:&position];
    [dvc setCreatedPosition:position];
  }
}

#pragma mark - MWMKeyboard

- (void)onKeyboardWillAnimate
{
  [self.view setNeedsLayout];
}
- (void)onKeyboardAnimation
{
  auto const kbHeight = [MWMKeyboard keyboardHeight];
  self.sideButtonsAreaKeyboard.constant = kbHeight;
  if (IPAD)
  {
    self.visibleAreaKeyboard.constant = kbHeight;
    self.placePageAreaKeyboard.constant = kbHeight;
  }
}
#pragma mark - Properties

- (MWMMapViewControlsManager *)controlsManager
{
  if (!self.isViewLoaded)
  {
    // TODO: Returns nil when called from MapViewController.preferredStatusBarStyle.
    return nil;
  }
  if (!_controlsManager)
    _controlsManager = [[MWMMapViewControlsManager alloc] initWithParentController:self];
  return _controlsManager;
}

- (SearchOnMapManager *)searchManager
{
  if (!_searchManager)
    _searchManager = [[SearchOnMapManager alloc] init];
  return _searchManager;
}

- (TrackRecordingManager *)trackRecordingManager
{
  if (!_trackRecordingManager)
    _trackRecordingManager = TrackRecordingManager.shared;
  return _trackRecordingManager;
}

- (MWMNavigationDashboardManager *)navigationDashboardManager
{
  return MWMNavigationDashboardManager.sharedManager;
}

- (UIView * _Nullable)searchViewAvailableArea
{
  return self.searchManager.viewController.availableAreaView;
}

- (BOOL)hasNavigationBar
{
  return NO;
}

- (MWMMapDownloadDialog *)downloadDialog
{
  if (!_downloadDialog)
    _downloadDialog = [MWMMapDownloadDialog dialogForController:self];
  return _downloadDialog;
}

- (void)updateVisibleAreaInsetsFor:(NSObject * _Nonnull)object
                            insets:(UIEdgeInsets)insets
                  updatingViewport:(BOOL)updateViewport
{
  if (object == nil)
    return;
  [self.availableAreaInsetsMap setObject:[NSValue valueWithUIEdgeInsets:insets] forKey:object];

  UIEdgeInsets availableAreaInsets = [self availableAreaInsets];

  if (updateViewport)
  {
    BOOL const sidePanelChanged = self.visibleAreaLeft.constant != availableAreaInsets.left ||
                                  self.visibleAreaRight.constant != availableAreaInsets.right;
    self.visibleAreaBottom.constant = availableAreaInsets.bottom;
    self.visibleAreaLeft.constant = availableAreaInsets.left;
    self.visibleAreaRight.constant = availableAreaInsets.right;
    // A side panel can appear right before a route overview is fitted to the viewport,
    // so send it now instead of after the deferred layout notification.
    if (sidePanelChanged)
    {
      [self.view layoutIfNeeded];
      [self.visibleArea notifyObserver];
    }
  }
  self.sideButtonsAreaBottom.constant = availableAreaInsets.bottom;
  self.sideButtonsAreaCompactBottom.constant = availableAreaInsets.bottom;
}

- (UIEdgeInsets)availableAreaInsets
{
  CGRect bounds = self.view.bounds;

  CGFloat top = 0;
  CGFloat left = 0;
  CGFloat bottom = 0;
  CGFloat right = 0;

  for (id key in self.availableAreaInsetsMap)
  {
    NSValue * value = [self.availableAreaInsetsMap objectForKey:key];
    if (!value)
      continue;

    UIEdgeInsets areaInsets = [value UIEdgeInsetsValue];

    top = MAX(top, areaInsets.top);
    left = MAX(left, areaInsets.left);
    bottom = MAX(bottom, areaInsets.bottom);
    right = MAX(right, areaInsets.right);
  }

  if (top + bottom >= CGRectGetHeight(bounds) || left + right >= CGRectGetWidth(bounds))
    return UIEdgeInsetsZero;

  return UIEdgeInsetsMake(top, left, bottom, right);
}

+ (void)setViewport:(double)lat lon:(double)lon zoomLevel:(int)zoomLevel
{
  Framework & f = GetFramework();

  f.StopLocationFollow();

  auto const center = mercator::FromLatLon(lat, lon);
  f.SetViewportCenter(center, zoomLevel, false);
}

- (BookmarksCoordinator *)bookmarksCoordinator
{
  if (!_bookmarksCoordinator)
    _bookmarksCoordinator = [[BookmarksCoordinator alloc] initWithNavigationController:self.navigationController];
  return _bookmarksCoordinator;
}

#pragma mark - CarPlay map append/remove

- (void)disableCarPlayRepresentation
{
  self.carplayPlaceholderView.hidden = YES;
  self.mapView.frame = self.view.bounds;
  [self.view insertSubview:self.mapView atIndex:0];
  [[self.mapView.topAnchor constraintEqualToAnchor:self.view.topAnchor] setActive:YES];
  [[self.mapView.bottomAnchor constraintEqualToAnchor:self.view.bottomAnchor] setActive:YES];
  [[self.mapView.leadingAnchor constraintEqualToAnchor:self.view.leadingAnchor] setActive:YES];
  [[self.mapView.trailingAnchor constraintEqualToAnchor:self.view.trailingAnchor] setActive:YES];
  self.controlsView.hidden = NO;
  [self.downloadDialog setCarDisplayActive:NO];
  [MWMFrameworkHelper setVisibleViewport:self.view.bounds scaleFactor:self.view.contentScaleFactor];
}

- (void)enableCarPlayRepresentation
{
  [_searchManager close];
  if (![_controlsManager dismissBottomMenuIfPresentedAnimated:NO])
    [self.presentedViewController dismissViewControllerAnimated:NO completion:nil];
  [[MapsAppDelegate theApp] showMap];
  [self loadViewIfNeeded];
  [self.downloadDialog setCarDisplayActive:YES];
  [self.mapView removeFromSuperview];
  if (!self.controlsView.isHidden)
    self.controlsView.hidden = YES;
  self.carplayPlaceholderView.hidden = NO;
}

#pragma mark - MWMBookmarksObserver
- (void)onBookmarksFileLoadSuccess
{
  if ([self.navigationController.topViewController isKindOfClass:DirtRoamRoutes.class])
    return;
  [[MWMAlertViewController activeAlertController] presentInfoAlert:L(@"load_kmz_title") text:L(@"load_kmz_successful")];
}

- (void)onBookmarksFileLoadError
{
  if ([self.navigationController.topViewController isKindOfClass:DirtRoamRoutes.class])
    return;
  [[MWMAlertViewController activeAlertController] presentInfoAlert:L(@"load_kmz_title") text:L(@"load_kmz_failed")];
}

- (BOOL)canBecomeFirstResponder
{
  return YES;
}

- (NSArray<UIKeyCommand *> *)keyCommands
{
  UIKeyCommand * downArrow = [UIKeyCommand keyCommandWithInput:UIKeyInputDownArrow
                                                 modifierFlags:0
                                                        action:@selector(zoomOut)];

  UIKeyCommand * zoomOut = [UIKeyCommand keyCommandWithInput:@"-"
                                               modifierFlags:UIKeyModifierCommand
                                                      action:@selector(zoomOut)];
  zoomOut.discoverabilityTitle = @"Zoom Out";

  UIKeyCommand * upArrow = [UIKeyCommand keyCommandWithInput:UIKeyInputUpArrow
                                               modifierFlags:0
                                                      action:@selector(zoomIn)];

  UIKeyCommand * zoomInEquals = [UIKeyCommand keyCommandWithInput:@"="
                                                    modifierFlags:UIKeyModifierCommand
                                                           action:@selector(zoomIn)];

  UIKeyCommand * zoomInPlus = [UIKeyCommand keyCommandWithInput:@"+"
                                                  modifierFlags:UIKeyModifierCommand
                                                         action:@selector(zoomIn)];
  zoomInPlus.discoverabilityTitle = @"Zoom In";

  UIKeyCommand * escape = [UIKeyCommand keyCommandWithInput:UIKeyInputEscape modifierFlags:0 action:@selector(goBack)];
  escape.discoverabilityTitle = @"Go Back";

  UIKeyCommand * switchPositionMode = [UIKeyCommand keyCommandWithInput:@"0"
                                                          modifierFlags:UIKeyModifierCommand
                                                                 action:@selector(switchPositionMode)];
  switchPositionMode.discoverabilityTitle = @"Switch position mode";

  NSArray<UIKeyCommand *> * commands =
      @[downArrow, zoomOut, upArrow, zoomInEquals, zoomInPlus, escape, switchPositionMode];

  for (UIKeyCommand * command in commands)
    command.wantsPriorityOverSystemBehavior = YES;

  return commands;
}

- (void)zoomOut
{
  GetFramework().Scale(Framework::SCALE_MIN, true);
}

- (void)zoomIn
{
  GetFramework().Scale(Framework::SCALE_MAG, true);
}

- (void)switchPositionMode
{
  GetFramework().SwitchMyPositionNextMode();
}

- (void)goBack
{
  NSString * backURL = [DeepLinkHandler.shared getBackUrl];
  if (backURL != nil)
    [[UIApplication sharedApplication] openURL:[NSURL URLWithString:backURL] options:@{} completionHandler:nil];
}

- (void)closeCurrentView
{
  if ([_controlsManager dismissBottomMenuIfPresentedAnimated:YES])
    return;

  if (self.presentedViewController)
  {
    [self dismissViewControllerAnimated:YES completion:nil];
    return;
  }

  if (self.navigationController.viewControllers.count > 1)
  {
    [self.navigationController popViewControllerAnimated:YES];
    return;
  }
}

// MARK: - Track Recording Place Page

- (void)showTrackRecordingPlacePage
{
  if ([self.trackRecordingManager contains:self])
  {
    [self dismissPlacePage];
    return;
  }
  PlacePageData * placePageData =
      [[PlacePageData alloc] initWithTrackInfo:self.trackRecordingManager.trackRecordingInfo
                                 elevationInfo:self.trackRecordingManager.trackRecordingElevationProfileData];
  [self.controlsManager setTrackRecordingButtonVisible:NO];
  [self showOrUpdatePlacePage:placePageData];
  [self startObservingTrackRecordingUpdatesForPlacePageData:placePageData];
}

- (void)startObservingTrackRecordingUpdatesForPlacePageData:(PlacePageData *)placePageData
{
  __weak __typeof(self) weakSelf = self;
  [self.trackRecordingManager addObserver:self
        recordingIsActiveDidChangeHandler:^(TrackRecordingState state, TrackInfo * _Nonnull trackInfo,
                                            ElevationProfileData * _Nullable (^elevationData)()) {
          __strong __typeof(weakSelf) self = weakSelf;
          if (!self)
            return;
          switch (state)
          {
          case TrackRecordingStateInactive: [self stopObservingTrackRecordingUpdates]; break;
          case TrackRecordingStateActive:
            if (UIApplication.sharedApplication.applicationState != UIApplicationStateActive)
              return;
            [self.controlsManager setTrackRecordingButtonVisible:NO];
            [placePageData updateWithTrackInfo:trackInfo elevationInfo:elevationData()];
            break;
          }
        }];
}

- (void)stopObservingTrackRecordingUpdates
{
  [self.trackRecordingManager removeObserver:self];
  // Saving can open the completed track while the recording place page is still observing updates.
  [self.controlsManager setTrackRecordingButtonVisible:self.trackRecordingManager.isActive];
}

// MARK: - Handle macOS trackpad gestures

- (void)handlePan:(UIPanGestureRecognizer *)recognizer
{
  switch (recognizer.state)
  {
  case UIGestureRecognizerStateBegan:
  case UIGestureRecognizerStateChanged:
  {
    CGPoint translation = [recognizer translationInView:self.view];
    if (translation.x == 0 && CGPointEqualToPoint(translation, CGPointZero))
      return;
    self.userTouchesAction = UserTouchesActionScale;
    static CGFloat const kScaleFactor = 0.9;
    CGFloat const factor = translation.y > 0 ? 1 / kScaleFactor : kScaleFactor;
    GetFramework().Scale(factor, [self getZoomPoint], false);
    [recognizer setTranslation:CGPointZero inView:self.view];
    break;
  }
  case UIGestureRecognizerStateEnded: self.userTouchesAction = UserTouchesActionNone; break;
  default: break;
  }
}

- (void)handlePinch:(UIPinchGestureRecognizer *)recognizer
{
  switch (recognizer.state)
  {
  case UIGestureRecognizerStateBegan: self.currentScale = 1.0;
  case UIGestureRecognizerStateChanged:
  {
    CGFloat const scale = [recognizer scale];
    static CGFloat const kScaleDeltaMultiplier = 4.0;  // map trackpad scale to the map scale
    CGFloat const delta = scale - self.currentScale;
    CGFloat const scaleFactor = 1 + delta * kScaleDeltaMultiplier;
    GetFramework().Scale(scaleFactor, [self getZoomPoint], false);
    self.currentScale = scale;
    break;
  }
  case UIGestureRecognizerStateEnded: self.userTouchesAction = UserTouchesActionNone; break;
  default: break;
  }
}

- (void)handleRotation:(UIRotationGestureRecognizer *)recognizer
{
  switch (recognizer.state)
  {
  case UIGestureRecognizerStateBegan:
  case UIGestureRecognizerStateChanged:
  {
    self.userTouchesAction = UserTouchesActionDrag;
    GetFramework().Rotate(self.currentRotation == 0 ? recognizer.rotation : self.currentRotation + recognizer.rotation,
                          false);
    break;
  }
  case UIGestureRecognizerStateEnded:
    self.currentRotation += recognizer.rotation;
    self.userTouchesAction = UserTouchesActionNone;
    break;
  default: break;
  }
}

- (void)handlePointerHover:(UIHoverGestureRecognizer *)recognizer
{
  self.pointerLocation = [recognizer locationInView:self.view];
}

- (m2::PointD)getZoomPoint
{
  CGFloat const scale = [UIScreen mainScreen].scale;
  return m2::PointD(self.pointerLocation.x * scale, self.pointerLocation.y * scale);
}

// MARK: - UIGestureRecognizerDelegate

- (BOOL)gestureRecognizer:(UIGestureRecognizer *)gestureRecognizer
    shouldRecognizeSimultaneouslyWithGestureRecognizer:(UIGestureRecognizer *)otherGestureRecognizer
{
  return YES;
}

@end
