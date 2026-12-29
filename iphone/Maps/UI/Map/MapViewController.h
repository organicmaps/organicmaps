#import "MWMMapDownloaderMode.h"
#import <CoreLocation/CoreLocation.h>
#import "MWMMyPositionMode.h"
#import "MWMViewController.h"

@class MWMMapViewControlsManager;
@class EAGLView;
@class MWMMapDownloadDialog;
@class BookmarksCoordinator;
@class SearchOnMapManager;
@class SideButtonsArea;
@class WidgetsArea;
@class TrafficButtonArea;
@class PlacePageArea;
@class NavigationInfoArea;

@protocol MWMLocationModeListener;

@interface MapViewController : MWMViewController

+ (MapViewController * _Nullable)sharedController;
- (void)addListener:(id<MWMLocationModeListener> _Nonnull)listener;
- (void)removeListener:(id<MWMLocationModeListener> _Nonnull)listener;

// called when app is terminated by system
- (void)onTerminate;
- (void)onGetFocus:(BOOL)isOnFocus;

- (void)updateStatusBarStyle;

- (void)migrateOAuthCredentials;

- (void)performAction:(NSString * _Nonnull)action;

- (void)openMenu;
- (void)closeCurrentView;
- (void)openSettings;
- (void)openMapsDownloader:(MWMMapDownloaderMode)mode;
- (void)openEditor;
- (void)openBookmarkEditor;
- (void)openFullPlaceDescriptionWithHtml:(NSString * _Nonnull)htmlString;
- (void)openDrivingOptions;
- (void)showTrackRecordingPlacePage;

/// Updates the map's visible viewport area.
/// - Parameters:
///   - object: The source object for which the visible area is being set.
///   - insets: The insets defining the portion of the map that is not covered or obstructed by the source object's
///   view.
///   - updatingViewport: Should the core be notified to uptade a viewport.
- (void)updateVisibleAreaInsetsFor:(NSObject * _Nonnull)object
                            insets:(UIEdgeInsets)insets
                  updatingViewport:(BOOL)updateViewport;

+ (void)setViewport:(double)lat lon:(double)lon zoomLevel:(int)zoomlevel;

- (void)initialize;
- (void)enableCarPlayRepresentation;
- (void)disableCarPlayRepresentation;

- (void)dismissPlacePage;
- (BOOL)isMapFullyVisible;
- (CGPoint)dirtPointForLatitude:(double)latitude longitude:(double)longitude
    NS_SWIFT_NAME(dirtPoint(latitude:longitude:));
- (CLLocationCoordinate2D)dirtCoordinateAt:(CGPoint)point NS_SWIFT_NAME(dirtCoordinate(at:));
- (NSNumber * _Nullable)dirtElevationAt:(CLLocationCoordinate2D)coordinate NS_SWIFT_NAME(dirtElevation(at:));
- (void)planLegFrom:(CLLocationCoordinate2D)start
                 to:(CLLocationCoordinate2D)finish
         completion:(void (^ _Nonnull)(NSArray<CLLocation *> * _Nonnull))completion
    NS_SWIFT_NAME(planLeg(from:to:completion:));
- (void)cancelPlannedLeg;
- (void)driveToDirtPoint:(CLLocationCoordinate2D)coordinate title:(NSString * _Nonnull)title
    NS_SWIFT_NAME(driveToDirtPoint(_:title:));
- (NSNumber * _Nullable)plannedAscent:(NSArray<CLLocation *> * _Nonnull)points NS_SWIFT_NAME(plannedAscent(_:));
- (NSNumber * _Nullable)saveDirtRoute:(NSString * _Nonnull)name
                               points:(NSArray<CLLocation *> * _Nonnull)points
                            waypoints:(NSDictionary<NSNumber *, NSString *> * _Nonnull)waypoints
    NS_SWIFT_NAME(saveDirtRoute(_:points:waypoints:));
- (void)recenterDirtRoamNorthUp:(BOOL)northUp NS_SWIFT_NAME(recenterDirtRoam(northUp:));
- (void)centerDirtRoamPointAt:(CLLocationCoordinate2D)coordinate NS_SWIFT_NAME(centerDirtRoamPoint(at:));
- (void)setDirtRoamVisiblePointIDs:(NSArray<NSNumber *> * _Nullable)pointIDs
    NS_SWIFT_NAME(setDirtRoamVisiblePointIDs(_:));
- (void)setDirtRoamPreviewTrack:(NSNumber * _Nullable)trackID NS_SWIFT_NAME(setDirtRoamPreviewTrack(_:));
@property(nonatomic, readonly) CGFloat dirtRoamNorthAngle;
- (void)fitDirtRoamPoints:(NSArray<CLLocation *> * _Nonnull)points NS_SWIFT_NAME(fitDirtRoamPoints(_:));
- (void)refreshDirtRoam;
- (BOOL)fitDirtRouteBounds:(CGRect)mercatorBounds;
- (void)updateDirtRoamTopo:(BOOL)enabled NS_SWIFT_NAME(updateDirtRoamTopo(_:));
- (void)setDirtRoamOnlineActive:(BOOL)active;
- (BOOL)applyDirtRoamVehicle:(UIImage * _Nullable)image NS_SWIFT_NAME(applyDirtRoamVehicle(_:));
- (void)pointNorth;

@property(nonatomic, readonly) MWMMapViewControlsManager * _Nonnull controlsManager;
@property(nonatomic, readonly) MWMMapDownloadDialog * _Nonnull downloadDialog;
@property(nonatomic, readonly) BookmarksCoordinator * _Nonnull bookmarksCoordinator;
@property(nonatomic, readonly) SearchOnMapManager * _Nonnull searchManager;

@property(nonatomic) MWMMyPositionMode currentPositionMode;
@property(strong, nonatomic) IBOutlet EAGLView * _Nonnull mapView;
@property(strong, nonatomic) IBOutlet UIView * _Nonnull controlsView;
@property(nonatomic) UIView * _Nonnull placePageContainer;
@property(nonatomic) UIView * _Nonnull searchContainer;

@property(weak, nonatomic) IBOutlet SideButtonsArea * sideButtonsArea;
@property(weak, nonatomic) IBOutlet WidgetsArea * widgetsArea;
@property(weak, nonatomic) IBOutlet TrafficButtonArea * trafficButtonArea;
@property(weak, nonatomic) IBOutlet PlacePageArea * placePageArea;
@property(weak, nonatomic) IBOutlet NavigationInfoArea * navigationInfoArea;

@end
