#import "MWMMyPositionMode.h"

@interface MWMSideButtons : NSObject

+ (MWMSideButtons *)buttons NS_SWIFT_NAME(buttons());

@property(nonatomic) BOOL zoomHidden;
@property(nonatomic) BOOL hidden;
@property(nonatomic, readonly) CGFloat visibleTrackRecordingButtonHeight;
// The bottom of the visible map compass drawn above the stack, or 0 when it is hidden.
@property(nonatomic) CGFloat compassMaxY;
@property(nonatomic, readonly) UIView * view;

- (instancetype)init __attribute__((unavailable("init is not available")));
- (instancetype)initWithParentView:(UIView *)view;

- (void)processMyPositionStateModeEvent:(MWMMyPositionMode)mode;
- (void)setTrackRecordingButtonVisible:(BOOL)visible;

+ (void)updateAvailableArea:(CGRect)frame;

@end
