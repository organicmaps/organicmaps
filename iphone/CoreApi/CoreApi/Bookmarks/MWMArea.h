#import <UIKit/UIKit.h>

#import "MWMTypes.h"

NS_ASSUME_NONNULL_BEGIN

NS_SWIFT_NAME(Area)
@interface MWMArea : NSObject

- (instancetype)init NS_UNAVAILABLE;
- (instancetype)initWithAreaId:(MWMAreaID)areaId
                       groupId:(MWMMarkGroupID)groupId
                          name:(NSString *)name
                         notes:(NSString *)notes
                         color:(UIColor *)color
                       visible:(BOOL)visible NS_DESIGNATED_INITIALIZER;

@property(nonatomic, readonly) MWMAreaID areaId;
@property(nonatomic, readonly) MWMMarkGroupID groupId;
@property(nonatomic, readonly, copy) NSString * name;
@property(nonatomic, readonly, copy) NSString * notes;
@property(nonatomic, readonly) UIColor * color;
@property(nonatomic, readonly, getter=isVisible) BOOL visible;

@end

NS_ASSUME_NONNULL_END
