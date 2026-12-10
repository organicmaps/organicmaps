#import "MWMArea.h"

@implementation MWMArea

- (instancetype)initWithAreaId:(MWMAreaID)areaId
                       groupId:(MWMMarkGroupID)groupId
                          name:(NSString *)name
                         notes:(NSString *)notes
                         color:(UIColor *)color
                       visible:(BOOL)visible
{
  self = [super init];
  if (self)
  {
    _areaId = areaId;
    _groupId = groupId;
    _name = [name copy];
    _notes = [notes copy];
    _color = color;
    _visible = visible;
  }
  return self;
}

@end
