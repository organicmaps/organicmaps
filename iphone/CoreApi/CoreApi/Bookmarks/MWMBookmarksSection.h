#import <Foundation/Foundation.h>

@class MWMArea;
@class MWMBookmark;
@class MWMTrack;

NS_ASSUME_NONNULL_BEGIN

NS_SWIFT_NAME(BookmarksSection)
@interface MWMBookmarksSection : NSObject

@property(nonatomic, readonly) NSString * sectionName;
@property(nonatomic, readonly, nullable) NSArray<MWMBookmark *> * bookmarks;
@property(nonatomic, readonly, nullable) NSArray<MWMTrack *> * tracks;
@property(nonatomic, readonly, nullable) NSArray<MWMArea *> * areas;

- (instancetype)initWithTitle:(NSString *)title
                    bookmarks:(nullable NSArray<MWMBookmark *> *)bookmarks
                       tracks:(nullable NSArray<MWMTrack *> *)tracks
                        areas:(nullable NSArray<MWMArea *> *)areas;

@end

NS_ASSUME_NONNULL_END
