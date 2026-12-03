#import <Foundation/Foundation.h>

#import "MWMTypes.h"
NS_ASSUME_NONNULL_BEGIN

NS_SWIFT_NAME(BookmarksObserver)
@protocol MWMBookmarksObserver <NSObject>
@optional
- (void)onBookmarksLoadFinished;
/// Includes category, bookmark, track and area edits, as well as intermediate file-loading changes.
/// Core calls it while still publishing these changes, so defer any bookmark edits.
- (void)onBookmarksChanged;
- (void)onBookmarksFileLoadSuccess;
- (void)onBookmarksFileLoadError;
- (void)onBookmarksCategoryDeleted:(MWMMarkGroupID)groupId;
- (void)onRecentlyDeletedBookmarksCategoriesChanged;
- (void)onBookmarksDeleted:(MWMMarkIDCollection)bookmarkIds;
- (void)onTracksDeleted:(MWMTrackIDCollection)trackIds;
- (void)onAreasDeleted:(MWMAreaIDCollection)areaIds;
@end

@protocol BookmarksObservable <NSObject>
- (void)addObserver:(id<MWMBookmarksObserver>)observer;
- (void)removeObserver:(id<MWMBookmarksObserver>)observer;
@end

NS_ASSUME_NONNULL_END
