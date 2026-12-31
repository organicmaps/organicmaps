#import "MWMCarPlaySearchResultObject.h"
#import "MWMSearch.h"
#import "SearchResult.h"

@implementation MWMCarPlaySearchResultObject

- (instancetype)initForRow:(NSInteger)row
{
  self = [super init];
  if (self)
  {
    SearchResult * result = [MWMSearch regularResultAtIndex:row];
    if (!result)
      return nil;

    _title = result.titleText;
    _subtitle = result.subtitleText;
    _address = result.addressText;
    _coordinate = result.coordinate;
    _mercatorPoint = result.point;
  }
  return self;
}

@end
