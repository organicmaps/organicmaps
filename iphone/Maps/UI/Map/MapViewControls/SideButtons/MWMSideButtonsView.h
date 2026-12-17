@class TrackRecordingButton;

@interface MWMSideButtonsView : UIView

@property(nonatomic) BOOL zoomHidden;
@property(nonatomic, getter=areButtonsHidden) BOOL buttonsHidden;
@property(nonatomic, readonly) TrackRecordingButton * trackRecordingButton;
@property(nonatomic) CGFloat compassMaxY;

- (instancetype)initWithFrame:(CGRect)frame __attribute__((unavailable("initWithFrame is not available")));
- (instancetype)init __attribute__((unavailable("init is not available")));

- (void)updateAvailableArea:(CGRect)frame;

@end
