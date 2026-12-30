#import "MWMActivityViewController.h"
#import <LinkPresentation/LPLinkMetadata.h>
#import "MWMEditorViralActivityItem.h"
#import "MWMShareActivityItem.h"

#pragma mark - File Share Activity Item

@interface MWMFileShareActivityItem : NSObject <UIActivityItemSource>

@property(nonatomic) NSURL * fileURL;
@property(nonatomic, copy) NSString * displayName;

@end

@implementation MWMFileShareActivityItem

- (instancetype)initWithFileURL:(NSURL *)url displayName:(NSString *)displayName
{
  self = [super init];
  if (self)
  {
    _fileURL = url;
    _displayName = [displayName copy];
  }
  return self;
}

- (id)activityViewControllerPlaceholderItem:(UIActivityViewController *)activityViewController
{
  return self.fileURL;
}

- (id)activityViewController:(UIActivityViewController *)activityViewController
         itemForActivityType:(NSString *)activityType
{
  // macOS Save to Files requires the sanitized filename. The display name may contain path separators.
  return self.fileURL;
}

- (NSString *)activityViewController:(UIActivityViewController *)activityViewController
              subjectForActivityType:(NSString *)activityType
{
  return self.displayName;
}

- (LPLinkMetadata *)activityViewControllerLinkMetadata:(UIActivityViewController *)activityViewController
{
  LPLinkMetadata * metadata = [[LPLinkMetadata alloc] init];
  metadata.originalURL = self.fileURL;
  metadata.title = self.displayName;
  metadata.iconProvider = [[NSItemProvider alloc] initWithObject:[UIImage imageNamed:@"imgLogo"]];
  return metadata;
}

@end

#pragma mark - Activity View Controller

@implementation MWMActivityViewController

- (instancetype)initWithActivityItems:(NSArray *)activityItems
{
  self = [self initWithActivityItems:activityItems applicationActivities:nil];
  if (self)
    self.excludedActivityTypes = @[
      UIActivityTypePrint, UIActivityTypeAssignToContact, UIActivityTypeSaveToCameraRoll,
      UIActivityTypeAddToReadingList, UIActivityTypePostToFlickr, UIActivityTypePostToVimeo
    ];
  return self;
}

+ (instancetype)shareControllerForMyPosition:(CLLocationCoordinate2D)location
{
  MWMShareActivityItem * item = [[MWMShareActivityItem alloc] initForMyPositionAtLocation:location];
  return [[self alloc] initWithActivityItems:item.activityItems];
}

+ (instancetype)shareControllerForCurrentPlacePage
{
  MWMShareActivityItem * item = [[MWMShareActivityItem alloc] initForCurrentPlacePage];
  return [[self alloc] initWithActivityItems:item.activityItems];
}

+ (instancetype)shareControllerForURL:(NSURL *)url
                                 type:(MWMFileShareType)type
                          displayName:(nullable NSString *)displayName
                    completionHandler:(UIActivityViewControllerCompletionWithItemsHandler)completionHandler
{
  NSParameterAssert(url.isFileURL);
  if (![displayName stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length)
    displayName = url.lastPathComponent.stringByDeletingPathExtension;
  MWMFileShareActivityItem * item = [[MWMFileShareActivityItem alloc] initWithFileURL:url displayName:displayName];
  NSArray * items = type == MWMFileShareTypeTrack ? @[item] : @[item, L(@"share_bookmarks_email_body")];
  MWMActivityViewController * shareVC = [[self alloc] initWithActivityItems:items];
  shareVC.excludedActivityTypes = [shareVC.excludedActivityTypes arrayByAddingObject:UIActivityTypePostToFacebook];
  shareVC.completionWithItemsHandler = completionHandler;
  return shareVC;
}

+ (instancetype)shareControllerForEditorViral
{
  MWMEditorViralActivityItem * item = [[MWMEditorViralActivityItem alloc] init];
  UIImage * image = [UIImage imageNamed:@"img_sharing_editor"];
  MWMActivityViewController * vc = [[self alloc] initWithActivityItems:@[item, image]];
  vc.popoverPresentationController.permittedArrowDirections = UIPopoverArrowDirectionDown;
  return vc;
}

- (void)presentInParentViewController:(UIViewController *)parentVC anchorView:(UIView *)anchorView
{
  self.popoverPresentationController.sourceView = anchorView;
  self.popoverPresentationController.sourceRect = anchorView.bounds;
  [parentVC presentViewController:self animated:YES completion:nil];
}

@end
