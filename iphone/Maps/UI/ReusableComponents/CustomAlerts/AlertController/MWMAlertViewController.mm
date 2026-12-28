#import "MWMAlertViewController+CPP.h"
#import "MWMController.h"
#import "MWMDownloadTransitMapAlert.h"
#import "MWMLocationAlert.h"
#import "MapViewController.h"
#import "MapsAppDelegate.h"
#import "SwiftBridge.h"

static NSString * const kAlertControllerNibIdentifier = @"MWMAlertViewController";

@interface MWMAlertViewController () <UIGestureRecognizerDelegate>

@property(weak, nonatomic, readwrite) UIViewController * ownerViewController;
@property(weak, nonatomic) UIAlertController * presentedRoutingAlert;
@property(nonatomic) UIAlertController * requestedRoutingAlert;
@property(nonatomic) BOOL routingAlertInTransition;
@property(weak, nonatomic) UIAlertController * routeSharingAlert;
@property(weak, nonatomic) MWMAlert * customRoutingAlert;

@end

@implementation MWMAlertViewController

+ (nonnull MWMAlertViewController *)activeAlertController
{
  UIViewController * tvc = [MapViewController sharedController];
  ASSERT([tvc conformsToProtocol:@protocol(MWMController)], ());
  UIViewController<MWMController> * mwmController = static_cast<UIViewController<MWMController> *>(tvc);
  return mwmController.alertController;
}

- (nonnull instancetype)initWithViewController:(nonnull UIViewController *)viewController
{
  self = [super initWithNibName:kAlertControllerNibIdentifier bundle:nil];
  if (self)
    _ownerViewController = viewController;
  return self;
}

- (void)viewWillTransitionToSize:(CGSize)size
       withTransitionCoordinator:(id<UIViewControllerTransitionCoordinator>)coordinator
{
  [super viewWillTransitionToSize:size withTransitionCoordinator:coordinator];
  auto const orient = size.width > size.height ? UIInterfaceOrientationLandscapeLeft : UIInterfaceOrientationPortrait;
  [coordinator
      animateAlongsideTransition:^(id<UIViewControllerTransitionCoordinatorContext> context) {
        for (MWMAlert * alert in self.view.subviews)
          [alert rotate:orient duration:context.transitionDuration];
      }
                      completion:^(id<UIViewControllerTransitionCoordinatorContext> context){}];
}

#pragma mark - Actions

- (void)presentLocationAlertWithCancelBlock:(MWMVoidBlock)cancelBlock
{
  [self displayAlert:[MWMAlert locationAlertWithCancelBlock:cancelBlock]];
}
- (void)presentPoint2PointAlertWithOkBlock:(nonnull MWMVoidBlock)okBlock needToRebuild:(BOOL)needToRebuild
{
  [self presentCustomRoutingAlert:[MWMAlert point2PointAlertWithOkBlock:okBlock needToRebuild:needToRebuild]];
}

- (void)presentLocationServiceNotSupportedAlert
{
  [self displayAlert:[MWMAlert locationServiceNotSupportedAlert]];
}
- (void)presentNoConnectionAlert
{
  [self displayAlert:[MWMAlert noConnectionAlert]];
}

- (void)presentDeleteMapProhibitedAlert
{
  [self displayAlert:[MWMAlert deleteMapProhibitedAlert]];
}
- (void)presentUnsavedEditsAlertWithOkBlock:(nonnull MWMVoidBlock)okBlock
{
  [self displayAlert:[MWMAlert unsavedEditsAlertWithOkBlock:okBlock]];
}

- (void)presentNoWiFiAlertWithOkBlock:(nullable MWMVoidBlock)okBlock andCancelBlock:(MWMVoidBlock)cancelBlock
{
  [self displayAlert:[MWMAlert noWiFiAlertWithOkBlock:okBlock andCancelBlock:cancelBlock]];
}

- (void)presentIncorrectFeaturePositionAlertWithOkBlock:(nullable MWMVoidBlock)okBlock
{
  [self displayAlert:[MWMAlert incorrectFeaturePositionAlertWithOkBlock:okBlock]];
}

- (void)presentNotEnoughSpaceAlert
{
  [self displayAlert:[MWMAlert notEnoughSpaceAlert]];
}
- (void)presentInvalidUserNameOrPasswordAlert
{
  [self displayAlert:[MWMAlert invalidUserNameOrPasswordAlert]];
}

- (void)presentDownloaderAlertWithCountries:(storage::CountriesSet const &)countries
                                       code:(routing::RouterResultCode)code
                                cancelBlock:(MWMVoidBlock)cancelBlock
                              downloadBlock:(MWMDownloadBlock)downloadBlock
                      downloadCompleteBlock:(MWMVoidBlock)downloadCompleteBlock
{
  MWMAlert * alert = [MWMAlert downloaderAlertWithAbsentCountries:countries
                                                             code:code
                                                      cancelBlock:cancelBlock
                                                    downloadBlock:downloadBlock
                                            downloadCompleteBlock:downloadCompleteBlock];
  [self presentCustomRoutingAlert:alert];
}

- (void)presentCustomRoutingAlert:(MWMAlert *)alert
{
  [self.customRoutingAlert close:nil];
  self.customRoutingAlert = alert;
  [self displayAlert:alert];
}

- (void)presentRoutingDisclaimerAlertWithOkBlock:(MWMVoidBlock)block
{
  NSString * message = [@[
    L(@"dialog_routing_disclaimer_priority"), L(@"dialog_routing_disclaimer_precision"),
    L(@"dialog_routing_disclaimer_recommendations"), L(@"dialog_routing_disclaimer_borders"),
    L(@"dialog_routing_disclaimer_beware")
  ] componentsJoinedByString:@"\n\n"];
  UIAlertController * alert = [UIAlertController alertControllerWithTitle:L(@"dialog_routing_disclaimer_title")
                                                                  message:message
                                                           preferredStyle:UIAlertControllerStyleAlert];
  [alert addAction:[UIAlertAction actionWithTitle:L(@"decline") style:UIAlertActionStyleCancel handler:nil]];
  UIAlertAction * acceptAction = [UIAlertAction actionWithTitle:L(@"accept")
                                                          style:UIAlertActionStyleDefault
                                                        handler:^(UIAlertAction *) { block(); }];
  [alert addAction:acceptAction];
  alert.preferredAction = acceptAction;
  [self presentRoutingAlert:alert];
}

- (void)presentRouteSharingAlertWithRecipients:(NSString *)recipients completion:(void (^)(BOOL))completion
{
  NSString * message = [NSString stringWithFormat:@"%@\n\n%@", L(@"dialog_route_share_arrivals_message"), recipients];
  UIAlertController * alert = [UIAlertController alertControllerWithTitle:L(@"dialog_route_share_arrivals_title")
                                                                  message:message
                                                           preferredStyle:UIAlertControllerStyleAlert];
  [alert addAction:[UIAlertAction actionWithTitle:L(@"no")
                                            style:UIAlertActionStyleCancel
                                          handler:^(UIAlertAction *) { completion(NO); }]];
  [alert addAction:[UIAlertAction actionWithTitle:L(@"yes")
                                            style:UIAlertActionStyleDefault
                                          handler:^(UIAlertAction *) { completion(YES); }]];
  self.routeSharingAlert = alert;
  [self presentRoutingAlert:alert];
}

- (BOOL)hasPendingRoutingDecision
{
  UIAlertController * alert = self.requestedRoutingAlert;
  return alert && (alert != self.presentedRoutingAlert || alert.presentingViewController);
}

- (void)retireRouteSharingAlert
{
  if (self.routeSharingAlert && self.requestedRoutingAlert == self.routeSharingAlert)
  {
    self.requestedRoutingAlert = nil;
    [self updateRoutingAlert];
  }
}

- (void)presentRoutingAlert:(UIAlertController *)alert
{
  self.requestedRoutingAlert = alert;
  [self updateRoutingAlert];
}

- (void)retireRoutingAlerts
{
  [self.customRoutingAlert close:nil];
  self.customRoutingAlert = nil;
  self.requestedRoutingAlert = nil;
  [self updateRoutingAlert];
}

- (void)updateRoutingAlert
{
  if (self.routingAlertInTransition)
    return;
  UIAlertController * current = self.presentedRoutingAlert;
  UIAlertController * requested = self.requestedRoutingAlert;
  if (current == requested)
    return;

  if (current.presentingViewController)
  {
    self.routingAlertInTransition = YES;
    MWMVoidBlock dismissed = ^{
      self.presentedRoutingAlert = nil;
      self.routingAlertInTransition = NO;
      [self updateRoutingAlert];
    };
    // A button on the owned alert can start UIKit's own dismissal before the next request.
    if (current.isBeingDismissed &&
        [current.transitionCoordinator
            animateAlongsideTransition:nil
                            completion:^(id<UIViewControllerTransitionCoordinatorContext>) { dismissed(); }])
      return;
    [current dismissViewControllerAnimated:YES completion:dismissed];
    return;
  }

  if (!requested)
    return;
  // A route link may arrive over another modal. Keep that presentation intact.
  UIViewController * owner = self.ownerViewController;
  while (owner.presentedViewController)
    owner = owner.presentedViewController;
  // UIKit exposes the incoming modal before its view is attached to the window.
  if ((owner.isBeingPresented || owner.isBeingDismissed) &&
      [owner.transitionCoordinator animateAlongsideTransition:nil
                                                   completion:^(id<UIViewControllerTransitionCoordinatorContext>) {
                                                     self.routingAlertInTransition = NO;
                                                     [self updateRoutingAlert];
                                                   }])
  {
    self.routingAlertInTransition = YES;
    return;
  }
  if (!owner.viewIfLoaded.window)
    return;
  self.presentedRoutingAlert = requested;
  self.routingAlertInTransition = YES;
  [owner presentViewController:requested
                      animated:YES
                    completion:^{
                      self.routingAlertInTransition = NO;
                      [self updateRoutingAlert];
                    }];
}

- (void)presentDisabledLocationAlert
{
  [self displayAlert:[MWMAlert disabledLocationAlert]];
}

- (void)presentLocationServicesDisabledAlert;
{
  [self displayAlert:[MWMAlert locationServicesDisabledAlert]];
}

- (void)presentAlert:(routing::RouterResultCode)type
{
  [self presentCustomRoutingAlert:[MWMAlert alert:type]];
}

- (void)presentDownloaderNoConnectionAlertWithOkBlock:(nonnull MWMVoidBlock)okBlock
                                          cancelBlock:(nonnull MWMVoidBlock)cancelBlock
{
  [self displayAlert:[MWMAlert downloaderNoConnectionAlertWithOkBlock:okBlock cancelBlock:cancelBlock]];
}

- (void)presentDownloaderNotEnoughSpaceAlert
{
  [self displayAlert:[MWMAlert downloaderNotEnoughSpaceAlert]];
}

- (void)presentDownloaderInternalErrorAlertWithOkBlock:(nonnull MWMVoidBlock)okBlock
                                           cancelBlock:(nonnull MWMVoidBlock)cancelBlock
{
  [self displayAlert:[MWMAlert downloaderInternalErrorAlertWithOkBlock:okBlock cancelBlock:cancelBlock]];
}

- (void)presentPlaceDoesntExistAlertWithBlock:(MWMStringBlock)block
{
  [self displayAlert:[MWMAlert placeDoesntExistAlertWithBlock:block]];
}

- (void)presentResetChangesAlertWithBlock:(MWMVoidBlock)block
{
  [self displayAlert:[MWMAlert resetChangesAlertWithBlock:block]];
}

- (void)presentDeleteFeatureAlertWithBlock:(MWMVoidBlock)block
{
  [self displayAlert:[MWMAlert deleteFeatureAlertWithBlock:block]];
}

- (void)presentPersonalInfoWarningAlertWithBlock:(nonnull MWMVoidBlock)block
{
  [self displayAlert:[MWMAlert personalInfoWarningAlertWithBlock:block]];
}

- (void)presentMobileInternetAlertWithBlock:(nonnull MWMMobileInternetAlertCompletionBlock)block
{
  [self displayAlert:[MWMMobileInternetAlert alertWithBlock:block]];
}

- (void)presentInfoAlert:(nonnull NSString *)title text:(nonnull NSString *)text
{
  [self displayAlert:[MWMAlert infoAlert:title text:text]];
}

- (void)presentInfoAlert:(nonnull NSString *)title
{
  [self displayAlert:[MWMAlert infoAlert:title text:nil]];
}

- (void)presentEditorViralAlert
{
  [self displayAlert:[MWMAlert editorViralAlert]];
}
- (void)presentOsmAuthAlert
{
  [self displayAlert:[MWMAlert osmAuthAlert]];
}

- (void)presentOsmReauthAlert
{
  [self displayAlert:[MWMAlert osmReauthAlert]];
}

- (void)presentCreateBookmarkCategoryAlertWithMaxCharacterNum:(NSUInteger)max
                                              minCharacterNum:(NSUInteger)min
                                                     callback:(nonnull MWMCheckStringBlock)callback
{
  auto alert =
      static_cast<MWMBCCreateCategoryAlert *>([MWMAlert createBookmarkCategoryAlertWithMaxCharacterNum:max
                                                                                       minCharacterNum:min
                                                                                              callback:callback]);
  [self displayAlert:alert];
  dispatch_async(dispatch_get_main_queue(), ^{ [alert.textField becomeFirstResponder]; });
}

- (void)presentSpinnerAlertWithTitle:(nonnull NSString *)title cancel:(nullable MWMVoidBlock)cancel
{
  [self displayAlert:[MWMAlert spinnerAlertWithTitle:title cancel:cancel]];
}

- (void)presentBookmarkConversionErrorAlert
{
  [self displayAlert:[MWMAlert bookmarkConversionErrorAlert]];
}

- (void)presentTagsLoadingErrorAlertWithOkBlock:(nonnull MWMVoidBlock)okBlock
                                    cancelBlock:(nonnull MWMVoidBlock)cancelBlock
{
  [self displayAlert:[MWMAlert tagsLoadingErrorAlertWithOkBlock:okBlock cancelBlock:cancelBlock]];
}

- (void)presentBugReportAlertWithTitle:(nonnull NSString *)title
{
  [self displayAlert:[MWMAlert bugReportAlertWithTitle:title]];
}

- (void)presentDefaultAlertWithTitle:(nonnull NSString *)title
                             message:(nullable NSString *)message
                    rightButtonTitle:(nonnull NSString *)rightButtonTitle
                     leftButtonTitle:(nullable NSString *)leftButtonTitle
                   rightButtonAction:(nullable MWMVoidBlock)action
{
  [self displayAlert:[MWMAlert defaultAlertWithTitle:title
                                             message:message
                                    rightButtonTitle:rightButtonTitle
                                     leftButtonTitle:leftButtonTitle
                                   rightButtonAction:action]];
}

- (void)displayAlert:(MWMAlert *)alert
{
  UIViewController * ownerVC = self.ownerViewController;
  BOOL isOwnerLoaded = ownerVC.isViewLoaded;
  if (!isOwnerLoaded)
    return;

  // TODO(igrechuhin): Remove this check on location manager refactoring.
  // Workaround for current location manager duplicate error alerts.
  if ([alert isKindOfClass:[MWMLocationAlert class]])
  {
    for (MWMAlert * view in self.view.subviews)
      if ([view isKindOfClass:[MWMLocationAlert class]])
        return;
  }
  [UIView animateWithDuration:AppConstants.defaultAnimationDuration
                        delay:0
                      options:UIViewAnimationOptionBeginFromCurrentState
                   animations:^{
                     for (MWMAlert * view in self.view.subviews)
                       if (view != alert)
                         view.alpha = 0.0;
                   }
                   completion:nil];

  [self removeFromParentViewController];
  alert.alertController = self;
  [ownerVC addChildViewController:self];
  alert.alpha = 0.;
  CGFloat const scale = 1.1;
  alert.transform = CGAffineTransformMakeScale(scale, scale);
  [UIView animateWithDuration:AppConstants.defaultAnimationDuration
                   animations:^{
                     self.view.alpha = 1.;
                     alert.alpha = 1.;
                     alert.transform = CGAffineTransformIdentity;
                   }];
  [ownerVC.view.window endEditing:YES];
}

- (void)closeAlert:(nullable MWMVoidBlock)completion
{
  MWMAlert * alert = self.view.subviews.lastObject;
  if (alert)
    [self closeAlert:alert completion:completion];
  else if (completion)
    completion();
}

- (void)closeAlert:(MWMAlert *)alert completion:(nullable MWMVoidBlock)completion
{
  if (alert.superview != self.view)
    return;
  NSArray<UIView *> * subviews = self.view.subviews;
  if (alert != subviews.lastObject)
  {
    [self removeCustomAlert:alert];
    if (completion)
      completion();
    return;
  }
  UIView * showAlert = subviews.count >= 2 ? subviews[subviews.count - 2] : nil;
  [UIView animateWithDuration:AppConstants.defaultAnimationDuration
      delay:0
      options:UIViewAnimationOptionBeginFromCurrentState
      animations:^{
        alert.alpha = 0.;
        if (showAlert)
          showAlert.alpha = 1.;
        else
          self.view.alpha = 0.;
      }
      completion:^(BOOL finished) {
        [self removeCustomAlert:alert];
        if (completion)
          completion();
      }];
}

- (void)removeCustomAlert:(MWMAlert *)alert
{
  if (!alert || alert.superview != self.view)
    return;
  BOOL const wasTop = alert == self.view.subviews.lastObject;
  [alert removeFromSuperview];
  if (!wasTop)
    return;
  UIView * next = self.view.subviews.lastObject;
  if (next)
    next.alpha = 1.;
  else
  {
    [self.view removeFromSuperview];
    [self removeFromParentViewController];
  }
}

- (BOOL)isAlertDisplayed
{
  return self.view.superview != nil;
}

@end
