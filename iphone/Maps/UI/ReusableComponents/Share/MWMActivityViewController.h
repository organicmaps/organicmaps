@class MWMBookmarkExport;

NS_ASSUME_NONNULL_BEGIN

NS_SWIFT_NAME(ActivityViewController)
@interface MWMActivityViewController : UIActivityViewController

+ (instancetype)shareControllerForEditorViral;

+ (instancetype)shareControllerForMyPosition:(CLLocationCoordinate2D)location;

+ (instancetype)shareControllerForCurrentPlacePage;

+ (instancetype)shareControllerForBookmarkExport:(MWMBookmarkExport *)file displayName:(nullable NSString *)displayName;

- (void)presentInParentViewController:(UIViewController *)parentVC anchorView:(nullable UIView *)anchorView;

@end

NS_ASSUME_NONNULL_END
