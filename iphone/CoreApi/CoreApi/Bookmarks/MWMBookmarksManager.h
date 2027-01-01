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

NS_SWIFT_NAME(BookmarkFileUpdate)
@interface MWMBookmarkFileUpdate : NSObject
/// Runs off the Core thread, serialized with native saves and deletion. Returns NO if the category changed.
- (BOOL)performIfUnchanged:(NS_NOESCAPE void (^)(void))write;
- (instancetype)init NS_UNAVAILABLE;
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
/// Makes a preserved copy visible without discarding edits to an already loaded copy.
- (void)loadCategoryAtFilePathIfNeeded:(NSString *)filePath NS_SWIFT_NAME(loadCategoryIfNeeded(atFilePath:));
/// Returns nil while loading or saving. An unparsed or absent file can still be updated.
- (nullable MWMBookmarkFileUpdate *)beginFileUpdateAtPath:(NSString *)filePath;
/// Reloads the immutable incoming file only if the captured category has no newer local edits.
- (void)reloadCategoryWithUpdate:(MWMBookmarkFileUpdate *)update
                    fromFilePath:(NSString *)sourcePath
                      completion:(void (^)(BOOL applied))completion
    NS_SWIFT_NAME(reloadCategory(with:fromFilePath:completion:));
/// Trashes the file, including a file that could not be loaded as a category.
/// @return NO while bookmarks are loading or saving, or when the file could not be moved to the trash.
- (BOOL)deleteCategoryAtFilePath:(NSString *)filePath;
/// True while a loaded category has a queued or in-flight autosave for this file.
- (BOOL)isCategoryFileSavingAtPath:(NSString *)filePath NS_SWIFT_NAME(isCategoryFileSaving(atPath:));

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
/// @return NO when there is no such category or its file could not be moved to the trash.
- (BOOL)deleteCategory:(MWMMarkGroupID)groupId;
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
