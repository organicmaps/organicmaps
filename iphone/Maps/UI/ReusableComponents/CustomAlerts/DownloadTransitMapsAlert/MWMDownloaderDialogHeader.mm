#import "MWMDownloaderDialogHeader.h"
#import "MWMDownloadTransitMapAlert.h"
#import "SwiftBridge.h"

static NSString * const kDownloaderDialogHeaderNibName = @"MWMDownloaderDialogHeader";

@interface MWMDownloaderDialogHeader ()

@property(weak, nonatomic) IBOutlet UILabel * title;
@property(weak, nonatomic) IBOutlet UILabel * size;
@property(weak, nonatomic) IBOutlet UIView * dividerView;
@property(weak, nonatomic) MWMDownloadTransitMapAlert * ownerAlert;
@property(weak, nonatomic) IBOutlet NSLayoutConstraint * sizeTrailing;
@property(weak, nonatomic) IBOutlet NSLayoutConstraint * titleLeading;

@end

@implementation MWMDownloaderDialogHeader

+ (instancetype)headerForOwnerAlert:(MWMDownloadTransitMapAlert *)alert
{
  MWMDownloaderDialogHeader * header =
      [NSBundle.mainBundle loadNibNamed:kDownloaderDialogHeaderNibName owner:nil options:nil].firstObject;
  header.ownerAlert = alert;
  return header;
}

- (IBAction)headerButtonTap:(UIButton *)sender
{
  BOOL const currentState = sender.selected;
  sender.selected = !currentState;
  sender.accessibilityTraits = UIAccessibilityTraitButton | (sender.selected ? UIAccessibilityTraitSelected : 0);
  self.dividerView.hidden = currentState;
  [UIView animateWithDuration:AppConstants.defaultAnimationDuration
                   animations:^{
                     self.expandImage.transform =
                         sender.selected ? CGAffineTransformMakeRotation(M_PI) : CGAffineTransformIdentity;
                   }];
  [self.ownerAlert showDownloadDetail:sender];
  if (UIAccessibilityIsVoiceOverRunning())
    UIAccessibilityPostNotification(UIAccessibilityLayoutChangedNotification, sender);
}

- (void)layoutSizeLabel
{
  if (self.expandImage.hidden)
    self.sizeTrailing.constant = self.titleLeading.constant;
  [self layoutIfNeeded];
}

- (void)setTitle:(NSString *)title size:(NSString *)size
{
  self.title.text = title;
  self.size.text = size;
  self.title.isAccessibilityElement = NO;
  self.size.isAccessibilityElement = NO;
  self.expandImage.isAccessibilityElement = NO;
  self.headerButton.accessibilityLabel = title;
  self.headerButton.accessibilityValue = size;
  self.headerButton.accessibilityTraits =
      UIAccessibilityTraitButton | (self.headerButton.selected ? UIAccessibilityTraitSelected : 0);
}

@end
