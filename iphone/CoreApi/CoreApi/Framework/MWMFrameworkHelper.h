#import <CoreLocation/CoreLocation.h>
#import <UIKit/UIKit.h>

#import "MWMTypes.h"

@class MWMMapSearchResult;
@class PlacePageTrackSelectionData;
@class TrackInfo;
@class ElevationProfileData;

typedef NS_ENUM(NSUInteger, MWMZoomMode) {
  MWMZoomModeIn = 0,
  MWMZoomModeOut
};

typedef NS_ENUM(NSInteger, ProductsPopupCloseReason) {
  ProductsPopupCloseReasonClose,
  ProductsPopupCloseReasonSelectProduct,
  ProductsPopupCloseReasonAlreadyDonated,
  ProductsPopupCloseReasonRemindLater
};

NS_ASSUME_NONNULL_BEGIN

typedef void (^SearchInDownloaderCompletions)(NSArray<MWMMapSearchResult *> * results, BOOL finished);
typedef void (^TrackRecordingUpdatedHandler)(TrackInfo * _Nonnull trackInfo);

@protocol TrackRecorder

+ (void)startTrackRecording;
+ (void)setTrackRecordingUpdateHandler:(TrackRecordingUpdatedHandler _Nullable)trackRecordingDidUpdate;
+ (void)discardTrackRecording;
+ (BOOL)saveTrackRecordingWithName:(nonnull NSString *)name;
+ (BOOL)isTrackRecordingEnabled;
+ (ElevationProfileData * _Nullable)trackRecordingElevationInfo;

@end

@class ProductsConfiguration;
@class Product;

@protocol ProductsManager <NSObject>

+ (nullable ProductsConfiguration *)getProductsConfiguration;
+ (void)didCloseProductsPopupWithReason:(ProductsPopupCloseReason)reason;
+ (void)didSelectProduct:(Product *)product;

@end

NS_SWIFT_NAME(FrameworkHelper)
@interface MWMFrameworkHelper : NSObject <TrackRecorder, ProductsManager>

+ (void)processFirstLaunch:(BOOL)hasLocation;
+ (void)setVisibleViewport:(CGRect)rect scaleFactor:(CGFloat)scale;
+ (void)setMapFontScaleFactor:(double)scaleFactor;
+ (void)setTheme:(MWMTheme)theme;
+ (MWMDayTime)daytimeAtLocation:(nullable CLLocation *)location;
+ (void)createFramework;
/// Returns YES after the C++ Framework was destroyed during app termination.
+ (BOOL)isFrameworkDestroyed;
+ (MWMMarkID)invalidBookmarkId;
+ (MWMMarkGroupID)invalidCategoryId;
+ (void)zoomMap:(MWMZoomMode)mode;
+ (void)moveMap:(UIOffset)offset;
+ (void)scrollMapToDistanceX:(double)x andY:(double)y;
+ (void)deactivateMapSelection;
+ (void)showRouteTransit:(uint32_t)relId;
+ (NSString *)activeTransitRouteRef;
+ (void)switchMyPositionMode;
+ (void)setCarPlayNorthUp:(BOOL)northUp recenter:(BOOL)recenter NS_SWIFT_NAME(setCarPlayNorthUp(_:recenter:));
+ (void)clearCarPlayOrientation;
+ (void)stopLocationFollow;
/// Returns NO when navigation, power saving or an unavailable renderer prevents the change.
+ (BOOL)setExploration3D:(BOOL)enabled NS_SWIFT_NAME(setExploration3D(_:));
+ (BOOL)isExploration3D NS_SWIFT_NAME(isExploration3D());
+ (NSArray<NSString *> *)obtainLastSearchQueries;
+ (void)rotateMap:(double)azimuth animated:(BOOL)isAnimated;
+ (void)updatePositionArrowOffset:(BOOL)useDefault offset:(int)offsetY;
+ (int64_t)dataVersion;
+ (void)searchInDownloader:(NSString *)query
               inputLocale:(NSString *)locale
                completion:(SearchInDownloaderCompletions)completion;
+ (BOOL)canEditMapAtViewportCenter;
+ (BOOL)canEditMapAtMercatorPoint:(CGPoint)point;
+ (void)startChoosePositionModeWithEnableBounds:(BOOL)enableBounds
                        initialMercatorPosition:(nullable NSValue *)initialMercatorPosition
                           shouldChangeViewport:(BOOL)shouldChangeViewport;
+ (void)stopChoosePositionMode;
+ (CGPoint)mercatorViewportCenter;
/// Returns a formatted nearby address, or nil when none is available.
+ (nullable NSString *)addressAtMercatorPoint:(CGPoint)point NS_SWIFT_NAME(address(at:));
+ (void)showOnMap:(MWMMarkGroupID)categoryId;
+ (void)showBookmark:(MWMMarkID)bookmarkId;
+ (void)showTrack:(MWMTrackID)trackId;
+ (BOOL)showArea:(MWMAreaID)areaId;
+ (void)selectTrackCandidate:(PlacePageTrackSelectionData *)trackSelection;
+ (void)updatePlacePageData;
+ (void)updateAfterDeleteBookmark;
+ (int)currentZoomLevel;
+ (BOOL)needUpdateForRoutes;

+ (BOOL)canShowRateUsRequest;
+ (void)didShowRateUsRequest;

@end

NS_ASSUME_NONNULL_END
