#import "MWMBookmarksSection.h"

@implementation MWMBookmarksSection

- (instancetype)initWithTitle:(NSString *)title
                    bookmarks:(NSArray<MWMBookmark *> *)bookmarks
                       tracks:(NSArray<MWMTrack *> *)tracks
                        areas:(NSArray<MWMArea *> *)areas
{
  self = [super init];
  if (self)
  {
    _sectionName = title;
    _bookmarks = bookmarks;
    _tracks = tracks;
    _areas = areas;
  }
  return self;
}

@end
