#import <CoreLocation/CoreLocation.h>

#import "MWMTypes.h"

#import "MWMBookmarksObserver.h"
#import "PlacePageBookmarkData.h"

@class MWMArea;
@class MWMBookmark;
@class MWMBookmarkGroup;
@class MWMBookmarksSection;
@class MWMCarPlayBookmarkObject;
@class MWMTrack;
@class RecentlyDeletedCategory;
@class UIColor;

NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, MWMBookmarksSortingType) {
  MWMBookmarksSortingTypeByType,
  MWMBookmarksSortingTypeByDistance,
  MWMBookmarksSortingTypeByTime,
  MWMBookmarksSortingTypeByName
} NS_SWIFT_NAME(BookmarksSortingType);

typedef NS_ENUM(NSInteger, MWMPredefinedColor) {
  MWMPredefinedColorNone = 0,
  MWMPredefinedColorRed,
  MWMPredefinedColorBlue,
  MWMPredefinedColorPurple,
  MWMPredefinedColorYellow,
  MWMPredefinedColorPink,
  MWMPredefinedColorBrown,
  MWMPredefinedColorGreen,
  MWMPredefinedColorOrange,
  MWMPredefinedColorDeepPurple,
  MWMPredefinedColorLightBlue,
  MWMPredefinedColorCyan,
  MWMPredefinedColorTeal,
  MWMPredefinedColorLime,
  MWMPredefinedColorDeepOrange,
  MWMPredefinedColorGray,
  MWMPredefinedColorBlueGray,
  MWMPredefinedColorCount
} NS_SWIFT_NAME(PredefinedColor);

typedef void (^PingCompletionBlock)(BOOL success);
typedef void (^ElevationPointChangedBlock)(double distance);
typedef void (^SearchBookmarksCompletionBlock)(NSArray<MWMBookmark *> * bookmarks);
typedef void (^SortBookmarksCompletionBlock)(NSArray<MWMBookmarksSection *> * _Nullable sortedSections);
typedef void (^SharingResultCompletionHandler)(MWMBookmarksShareStatus status, NSURL * _Nullable urlToALocalFile);

@protocol RecentlyDeletedCategoriesManager <NSObject>
- (uint64_t)recentlyDeletedCategoriesCount;
- (NSArray<RecentlyDeletedCategory *> *)getRecentlyDeletedCategories;
- (void)deleteRecentlyDeletedCategoryAtURLs:(NSArray<NSURL *> *)urls;
- (void)recoverRecentlyDeletedCategoriesAtURLs:(NSArray<NSURL *> *)urls;
@end

NS_SWIFT_NAME(BookmarksManager)
@interface MWMBookmarksManager : NSObject <BookmarksObservable, RecentlyDeletedCategoriesManager>

+ (MWMBookmarksManager *)sharedManager;
+ (NSArray<NSNumber *> *)predefinedColors NS_SWIFT_NAME(predefinedColors());
+ (UIColor *)colorFromPredefinedColor:(MWMPredefinedColor)predefinedColor NS_SWIFT_NAME(color(from:));

- (BOOL)areBookmarksLoaded;
- (void)loadBookmarks;
- (void)loadBookmarkFile:(NSURL *)url;
- (void)reloadCategoryAtFilePath:(NSString *)filePath;
- (void)deleteCategoryAtFilePath:(NSString *)filePath;

- (BOOL)areAllCategoriesEmpty;
- (BOOL)isCategoryEmpty:(MWMMarkGroupID)groupId;
- (void)prepareForSearch:(MWMMarkGroupID)groupId;
- (NSString *)getCategoryName:(MWMMarkGroupID)groupId;
- (uint64_t)getCategoryMarksCount:(MWMMarkGroupID)groupId;
- (uint64_t)getCategoryTracksCount:(MWMMarkGroupID)groupId;
- (uint64_t)getCategoryAreasCount:(MWMMarkGroupID)groupId;
- (MWMBookmarkGroupAccessStatus)getCategoryAccessStatus:(MWMMarkGroupID)groupId;
- (NSString *)getCategoryAnnotation:(MWMMarkGroupID)groupId;
- (NSString *)getCategoryDescription:(MWMMarkGroupID)groupId;
- (NSString *)getCategoryAuthorName:(MWMMarkGroupID)groupId;
- (NSString *)getCategoryAuthorId:(MWMMarkGroupID)groupId;
- (nullable NSURL *)getCategoryImageUrl:(MWMMarkGroupID)groupId;
- (BOOL)hasExtraInfo:(MWMMarkGroupID)groupId;
- (BOOL)isHtmlDescription:(MWMMarkGroupID)groupId;

- (MWMMarkGroupID)createCategoryWithName:(NSString *)name;
- (void)setCategory:(MWMMarkGroupID)groupId name:(NSString *)name;
- (void)setCategory:(MWMMarkGroupID)groupId description:(NSString *)name;
- (BOOL)isCategoryVisible:(MWMMarkGroupID)groupId;
- (void)setCategory:(MWMMarkGroupID)groupId isVisible:(BOOL)isVisible;
- (void)setUserCategoriesVisible:(BOOL)isVisible;
- (void)setTrack:(MWMTrackID)trackId isVisible:(BOOL)isVisible;
- (void)setArea:(MWMAreaID)areaId isVisible:(BOOL)isVisible;
- (void)deleteCategory:(MWMMarkGroupID)groupId;
- (BOOL)checkCategoryName:(NSString *)name;
- (BOOL)hasCategory:(MWMMarkGroupID)groupId;
- (BOOL)hasBookmark:(MWMMarkID)bookmarkId;
- (BOOL)hasTrack:(MWMTrackID)trackId;
- (NSArray<NSNumber *> *)availableSortingTypes:(MWMMarkGroupID)groupId hasMyPosition:(BOOL)hasMyPosition;
- (void)sortBookmarks:(MWMMarkGroupID)groupId
          sortingType:(MWMBookmarksSortingType)sortingType
             location:(CLLocation * _Nullable)location
           completion:(SortBookmarksCompletionBlock)completionBlock;
- (BOOL)hasLastSortingType:(MWMMarkGroupID)groupId;
- (MWMBookmarksSortingType)lastSortingType:(MWMMarkGroupID)groupId;
- (void)resetLastSortingType:(MWMMarkGroupID)groupId;

/// Returns at most limit snapshots, skipping address lookup for bookmarks beyond the limit.
/// Must be called on the Core thread with a nonnegative limit.
/// @return an empty array when the category is not loaded.
- (NSArray<MWMCarPlayBookmarkObject *> *)bookmarksForCategory:(MWMMarkGroupID)categoryId limit:(NSInteger)limit;
- (MWMMarkIDCollection)bookmarkIdsForCategory:(MWMMarkGroupID)categoryId;
/// Saves an independent point in a local collection without changing the selected place or route.
/// Returns the new MWMMarkID boxed as NSNumber, or nil before the bookmark store is ready.
- (nullable NSNumber *)saveWaypointAtLocation:(CLLocation *)location
                                       title:(NSString *)title
                                categoryName:(NSString *)categoryName
    NS_SWIFT_NAME(saveWaypoint(at:title:categoryName:));
/// Uses the same local collection as CarPlay. The category survives edits to the displayed name.
- (nullable NSNumber *)saveWaypointAtLocation:(CLLocation *)location
                                       title:(NSString *)title
                                categoryName:(NSString *)categoryName
                                        kind:(NSString *)kind
                                        note:(NSString *)note
    NS_SWIFT_NAME(saveWaypoint(at:title:categoryName:kind:note:));
/// An omitted depth means unknown. Zero is an explicit measurement in centimeters.
- (nullable NSNumber *)saveWaypointAtLocation:(CLLocation *)location
                                       title:(NSString *)title
                                categoryName:(NSString *)categoryName
                                        kind:(NSString *)kind
                                        note:(NSString *)note
                                  difficulty:(nullable NSString *)difficulty
                                     depthCM:(nullable NSNumber *)depthCM
    NS_SWIFT_NAME(saveWaypoint(at:title:categoryName:kind:note:difficulty:depthCM:));
/// Updates an existing personal waypoint in place. Returns NO for missing or non-waypoint groups.
- (BOOL)updateWaypoint:(MWMMarkID)bookmarkId
                 title:(NSString *)title
                  kind:(NSString *)kind
                  note:(NSString *)note
    NS_SWIFT_NAME(updateWaypoint(_:title:kind:note:));
/// Replaces observations. Pass nil to clear a field, or use the shorter method to preserve observations.
- (BOOL)updateWaypoint:(MWMMarkID)bookmarkId
                 title:(NSString *)title
                  kind:(NSString *)kind
                  note:(NSString *)note
            difficulty:(nullable NSString *)difficulty
               depthCM:(nullable NSNumber *)depthCM
    NS_SWIFT_NAME(updateWaypoint(_:title:kind:note:difficulty:depthCM:));
/// Personal points and imported waypoints can be edited only in writable local collections.
- (BOOL)canEditTrailPoint:(MWMMarkID)bookmarkId NS_SWIFT_NAME(canEditTrailPoint(_:));
- (BOOL)updateTrailPoint:(MWMMarkID)bookmarkId
                   title:(NSString *)title
                    kind:(NSString *)kind
                    note:(NSString *)note
              difficulty:(nullable NSString *)difficulty
                 depthCM:(nullable NSNumber *)depthCM
    NS_SWIFT_NAME(updateTrailPoint(_:title:kind:note:difficulty:depthCM:));
/// The caller confirms deletion of this one point before invoking the method.
- (BOOL)deleteTrailPoint:(MWMMarkID)bookmarkId NS_SWIFT_NAME(deleteTrailPoint(_:));
- (NSArray<MWMBookmarkGroup *> *)waypointCategories;
- (NSDictionary<NSString *, NSString *> *)waypointPropertiesForBookmarkId:(MWMMarkID)bookmarkId
    NS_SWIFT_NAME(waypointProperties(for:));
/// Only "owned" points are exclusive to this route. Older unbound points require explicit selection.
- (NSDictionary<NSString *, NSArray<NSNumber *> *> *)routePointIdsForTrack:(MWMTrackID)trackId
    NS_SWIFT_NAME(routePointIds(for:));
/// Local origin survives KML reloads. Only a unique, visible match may restore a selection.
- (nullable NSString *)routeOriginForTrack:(MWMTrackID)trackId NS_SWIFT_NAME(routeOrigin(for:));
- (nullable NSNumber *)visibleTrackIdForRouteOrigin:(NSString *)origin NS_SWIFT_NAME(visibleTrackID(forRouteOrigin:));
- (void)deleteBookmark:(MWMMarkID)bookmarkId;
- (void)deleteTrack:(MWMTrackID)trackId;
- (void)deleteBookmarks:(MWMMarkIDCollection)bookmarkIds
                 tracks:(MWMTrackIDCollection)trackIds
                  areas:(MWMAreaIDCollection)areaIds NS_SWIFT_NAME(delete(bookmarks:tracks:areas:));
- (void)moveBookmarks:(MWMMarkIDCollection)bookmarkIds
               tracks:(MWMTrackIDCollection)trackIds
                areas:(MWMAreaIDCollection)areaIds
            toGroupId:(MWMMarkGroupID)groupId NS_SWIFT_NAME(move(bookmarks:tracks:areas:toGroupId:));
- (void)setColor:(UIColor *)color
    forBookmarks:(MWMMarkIDCollection)bookmarkIds
          tracks:(MWMTrackIDCollection)trackIds
           areas:(MWMAreaIDCollection)areaIds NS_SWIFT_NAME(setColor(_:bookmarks:tracks:areas:));
- (MWMBookmark *)bookmarkWithId:(MWMMarkID)bookmarkId;
- (MWMTrack *)trackWithId:(MWMTrackID)trackId;
- (nullable MWMArea *)areaWithId:(MWMAreaID)areaId;
- (NSArray<MWMBookmark *> *)bookmarksForGroup:(MWMMarkGroupID)groupId;
- (NSArray<MWMTrack *> *)tracksForGroup:(MWMMarkGroupID)groupId;
- (NSArray<MWMArea *> *)areasForGroup:(MWMMarkGroupID)groupId;
- (void)searchBookmarksGroup:(MWMMarkGroupID)groupId
                        text:(NSString *)text
                  completion:(SearchBookmarksCompletionBlock)completion;

- (MWMTrackIDCollection)trackIdsForCategory:(MWMMarkGroupID)categoryId;

/**
 Shares a specific category with the given group ID.

 @param groupId The identifier for the category to be shared.
 @param fileType KML/KMB/GPX/GeoJSON
 @param completion A block that handles the result of the share operation and takes two parameters:
                   - status: The status of the share operation, of type `MWMBookmarksShareStatus`.
                   - urlToALocalFile: The local file URL containing the shared data. This parameter is guaranteed to be
 non-nil only if `status` is `MWMBookmarksShareStatusSuccess`. In other cases, it will be nil.
*/
- (void)shareCategory:(MWMMarkGroupID)groupId
             fileType:(MWMFileType)fileType
           completion:(SharingResultCompletionHandler)completion;
/**
 Shares all categories.

 @param completion A block that handles the result of the share operation and takes two parameters:
                   - status: The status of the share operation, of type `MWMBookmarksShareStatus`.
                   - urlToALocalFile: The local file URL containing the shared data. This parameter is guaranteed to be
 non-nil only if `status` is `MWMBookmarksShareStatusSuccess`.  In other cases, it will be nil.
*/
- (void)shareAllCategoriesWithCompletion:(SharingResultCompletionHandler)completion;

/**
    Shares a specific track with the given track ID.

 @param trackId The identifier for the track to be shared.
 @param fileType Text/Binary/GPX
 */
- (void)shareTrack:(MWMTrackID)trackId
          fileType:(MWMFileType)fileType
        completion:(SharingResultCompletionHandler)completion;
/// Exports a single track and reviewed point IDs. Caller removes the temporary directory after sharing.
- (void)exportGPXForTrack:(MWMTrackID)trackId
                 pointIds:(MWMMarkIDCollection)pointIds
               completion:(void (NS_SWIFT_UI_ACTOR ^)(NSURL * _Nullable file))completion
    NS_SWIFT_NAME(exportGPX(for:pointIDs:completion:)) NS_SWIFT_UI_ACTOR;
- (void)finishSharing;

- (void)setNotificationsEnabled:(BOOL)enabled;
- (BOOL)areNotificationsEnabled;

- (NSArray<MWMBookmarkGroup *> *)sortedUserCategories;
- (size_t)userCategoriesCount;
- (MWMBookmarkGroup *)categoryWithId:(MWMMarkGroupID)groupId;
- (MWMBookmarkGroup *)categoryForBookmarkId:(MWMMarkID)bookmarkId;
- (MWMBookmarkGroup *)categoryForTrackId:(MWMTrackID)trackId;
- (NSString *)descriptionForBookmarkId:(MWMMarkID)bookmarkId;
- (NSString *)descriptionForTrackId:(MWMTrackID)trackId;
- (void)updateBookmark:(MWMMarkID)bookmarkId
            setGroupId:(MWMMarkGroupID)groupId
                 title:(NSString *)title
                 color:(UIColor *)color
           description:(NSString *)description;

- (void)setCategory:(MWMMarkGroupID)groupId bookmarksColor:(UIColor *)color;
- (void)setCategory:(MWMMarkGroupID)groupId tracksColor:(UIColor *)color;

- (void)updateTrack:(MWMTrackID)trackId
         setGroupId:(MWMMarkGroupID)groupId
              color:(UIColor *)color
              title:(NSString *)title
        description:(NSString *)description;

/// Returns YES if any area fields changed.
- (BOOL)updateArea:(MWMAreaID)areaId
           groupId:(MWMMarkGroupID)groupId
              name:(NSString *)name
             notes:(NSString *)notes
             color:(UIColor *)color
           visible:(BOOL)visible NS_SWIFT_NAME(updateArea(_:groupId:name:notes:color:visible:));

- (BOOL)hasRecentlyDeletedBookmark;

- (instancetype)init __attribute__((unavailable("call +manager instead")));
- (instancetype)copy __attribute__((unavailable("call +manager instead")));
- (instancetype)copyWithZone:(NSZone *)zone __attribute__((unavailable("call +manager instead")));
+ (instancetype)allocWithZone:(struct _NSZone *)zone __attribute__((unavailable("call +manager instead")));
+ (instancetype)new __attribute__((unavailable("call +manager instead")));

- (void)setElevationActivePointDistance:(double)distance trackId:(uint64_t)trackId;
- (void)setElevationActivePointChanged:(uint64_t)trackId callback:(ElevationPointChangedBlock)callback;
- (void)resetElevationActivePointChanged;
- (void)setElevationMyPositionChanged:(uint64_t)trackId callback:(ElevationPointChangedBlock)callback;
- (void)resetElevationMyPositionChanged;

@end
NS_ASSUME_NONNULL_END
