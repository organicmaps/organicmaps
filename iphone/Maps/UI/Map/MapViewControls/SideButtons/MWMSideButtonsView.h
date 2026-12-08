@class TrackRecordingButton;

@interface MWMSideButtonsView : UIView

@property(nonatomic) BOOL zoomHidden;
@property(nonatomic, readonly, getter=areButtonsHidden) BOOL buttonsHidden;
@property(nonatomic, readonly) TrackRecordingButton * trackRecordingButton;

- (instancetype)initWithFrame:(CGRect)frame __attribute__((unavailable("initWithFrame is not available")));
- (instancetype)init __attribute__((unavailable("init is not available")));

- (void)setButtonsHidden:(BOOL)hidden animated:(BOOL)animated;

- (void)updateAvailableArea:(CGRect)frame;

@end
