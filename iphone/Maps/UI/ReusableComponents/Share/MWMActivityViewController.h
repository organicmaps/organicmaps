NS_ASSUME_NONNULL_BEGIN

typedef NS_ENUM(NSInteger, MWMFileShareType) {
  MWMFileShareTypeTrack,
  MWMFileShareTypeBookmarks
} NS_SWIFT_NAME(FileShareType);

NS_SWIFT_NAME(ActivityViewController)
@interface MWMActivityViewController : UIActivityViewController

+ (instancetype)shareControllerForEditorViral;

+ (instancetype)shareControllerForMyPosition:(CLLocationCoordinate2D)location;

+ (instancetype)shareControllerForCurrentPlacePage;

+ (instancetype)shareControllerForURL:(NSURL *)url
                                 type:(MWMFileShareType)type
                          displayName:(nullable NSString *)displayName
                    completionHandler:(nullable UIActivityViewControllerCompletionWithItemsHandler)completionHandler;

- (void)presentInParentViewController:(UIViewController *)parentVC anchorView:(nullable UIView *)anchorView;

@end

NS_ASSUME_NONNULL_END
