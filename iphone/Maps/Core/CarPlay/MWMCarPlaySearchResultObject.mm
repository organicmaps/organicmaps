#import "MWMCarPlaySearchResultObject.h"
#import "MWMSearch.h"
#import "SearchResult.h"

#include "geometry/mercator.hpp"

@interface MWMCarPlaySearchResultObject ()
@property(strong, nonatomic, readwrite) NSString * title;
@property(strong, nonatomic, readwrite) NSString * address;
@property(assign, nonatomic, readwrite) CLLocationCoordinate2D coordinate;
@property(assign, nonatomic, readwrite) CGPoint mercatorPoint;
@end

@implementation MWMCarPlaySearchResultObject

- (instancetype)initForRow:(NSInteger)row
{
  if ([MWMSearch resultTypeWithRow:row] == SearchItemTypeSuggestion)
    return nil;

  self = [super init];
  if (self)
  {
    SearchResult * result = [MWMSearch resultAtIndex:row];
    self.title = result.titleText;
    self.address = result.addressText;
    self.coordinate = result.coordinate;
    auto const pivot = mercator::FromLatLon(result.coordinate.latitude, result.coordinate.longitude);
    self.mercatorPoint = CGPointMake(pivot.x, pivot.y);
  }
  return self;
}

@end
