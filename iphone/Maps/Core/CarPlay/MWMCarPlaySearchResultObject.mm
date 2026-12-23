#import "MWMCarPlaySearchResultObject.h"
#import "MWMSearch.h"
#import "SearchResult.h"

@interface MWMCarPlaySearchResultObject ()
@property(strong, nonatomic, readwrite) NSString * title;
@property(strong, nonatomic, readwrite) NSString * address;
@property(assign, nonatomic, readwrite) CLLocationCoordinate2D coordinate;
@property(assign, nonatomic, readwrite) CGPoint mercatorPoint;
@end

@implementation MWMCarPlaySearchResultObject

- (instancetype)initForRow:(NSInteger)row
{
  self = [super init];
  if (self)
  {
    SearchResult * result = [MWMSearch regularResultAtIndex:row];
    if (!result)
      return nil;

    self.title = result.titleText;
    self.address = result.addressText;
    self.coordinate = result.coordinate;
    self.mercatorPoint = result.point;
  }
  return self;
}

@end
