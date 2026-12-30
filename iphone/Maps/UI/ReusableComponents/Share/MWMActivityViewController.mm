#import "MWMActivityViewController.h"
#import <CoreApi/MWMBookmarksManager.h>
#import <LinkPresentation/LPLinkMetadata.h>
#import "MWMEditorViralActivityItem.h"
#import "MWMShareActivityItem.h"

#pragma mark - File Share Activity Item

@interface MWMFileShareActivityItem : NSObject <UIActivityItemSource>

// A canceled activity can leave the sheet open for another choice.
@property(nonatomic, readonly) MWMBookmarkExport * file;
@property(nonatomic, readonly, copy) NSString * displayName;

@end

@implementation MWMFileShareActivityItem

- (instancetype)initWithFile:(MWMBookmarkExport *)file displayName:(NSString *)displayName
{
  self = [super init];
  if (self)
  {
    _file = file;
    _displayName = [displayName copy];
  }
  return self;
}

- (id)activityViewControllerPlaceholderItem:(UIActivityViewController *)activityViewController
{
  return self.file.fileURL;
}

- (id)activityViewController:(UIActivityViewController *)activityViewController
         itemForActivityType:(NSString *)activityType
{
  // macOS Save to Files requires the sanitized filename. The display name may contain path separators.
  return self.file.fileURL;
}

- (NSString *)activityViewController:(UIActivityViewController *)activityViewController
              subjectForActivityType:(NSString *)activityType
{
  return self.displayName;
}

- (LPLinkMetadata *)activityViewControllerLinkMetadata:(UIActivityViewController *)activityViewController
{
  LPLinkMetadata * metadata = [[LPLinkMetadata alloc] init];
  metadata.originalURL = self.file.fileURL;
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

+ (instancetype)shareControllerForBookmarkExport:(MWMBookmarkExport *)file displayName:(nullable NSString *)displayName
{
  if (![displayName stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length)
    displayName = file.fileURL.lastPathComponent.stringByDeletingPathExtension;
  MWMFileShareActivityItem * item = [[MWMFileShareActivityItem alloc] initWithFile:file displayName:displayName];
  NSArray * items = file.isTrack ? @[item] : @[item, L(@"share_bookmarks_email_body")];
  MWMActivityViewController * shareVC = [[self alloc] initWithActivityItems:items];
  shareVC.excludedActivityTypes = [shareVC.excludedActivityTypes arrayByAddingObject:UIActivityTypePostToFacebook];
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
