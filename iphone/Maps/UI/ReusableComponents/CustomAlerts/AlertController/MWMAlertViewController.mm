#import "MWMAlertViewController+CPP.h"
#import "MWMController.h"
#import "MWMDownloadTransitMapAlert.h"
#import "MWMLocationAlert.h"
#import "MapViewController.h"
#import "MapsAppDelegate.h"
#import "SwiftBridge.h"

static NSString * const kAlertControllerNibIdentifier = @"MWMAlertViewController";

namespace
{
UIViewController * FrontmostViewController(UIWindow * window)
{
  UIViewController * controller = window.rootViewController;
  while (controller)
  {
    UIViewController * presented = controller.presentedViewController;
    if (presented && !presented.isBeingDismissed)
    {
      controller = presented;
      continue;
    }
    if ([controller isKindOfClass:[UINavigationController class]])
    {
      if (UIViewController * top = static_cast<UINavigationController *>(controller).topViewController)
      {
        controller = top;
        continue;
      }
    }
    break;
  }
  return controller;
}

bool IsVisibleAccessibilityTarget(id target, UIWindow * window)
{
  if (!target || !window || ![target isAccessibilityElement])
    return false;

  id container = target;
  while ([container isKindOfClass:[UIAccessibilityElement class]])
  {
    if ([container accessibilityElementsHidden])
      return false;
    auto const element = static_cast<UIAccessibilityElement *>(container);
    container = element.accessibilityContainer;
    if ([container isKindOfClass:[UIView class]])
    {
      NSArray * elements = [container accessibilityElements];
      if (elements && ![elements containsObject:element])
        return false;
    }
  }

  if (![container isKindOfClass:[UIView class]])
    return false;

  UIView * view = static_cast<UIView *>(container);
  CGRect const frame = [target accessibilityFrame];
  if (view.window != window ||
      !CGRectIntersectsRect(frame, UIAccessibilityConvertFrameToScreenCoordinates(window.bounds, window)))
    return false;

  for (; view; view = view.superview)
  {
    if (view.hidden || view.alpha <= 0.01 || view.accessibilityElementsHidden)
      return false;
    if (view.clipsToBounds &&
        !CGRectIntersectsRect(frame, UIAccessibilityConvertFrameToScreenCoordinates(view.bounds, view)))
      return false;
  }
  return true;
}
}  // namespace

@interface MWMAlertViewController () <UIGestureRecognizerDelegate>

@property(weak, nonatomic, readwrite) UIViewController * ownerViewController;
@property(nonatomic) NSMapTable<MWMAlert *, id> * accessibilityReturnTargets;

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
  [self displayAlert:[MWMAlert point2PointAlertWithOkBlock:okBlock needToRebuild:needToRebuild]];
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
  [self displayAlert:[MWMAlert downloaderAlertWithAbsentCountries:countries
                                                             code:code
                                                      cancelBlock:cancelBlock
                                                    downloadBlock:downloadBlock
                                            downloadCompleteBlock:downloadCompleteBlock]];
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
                                                        handler:^(UIAlertAction * action) { block(); }];
  [alert addAction:acceptAction];
  alert.preferredAction = acceptAction;
  [self.ownerViewController presentViewController:alert animated:YES completion:nil];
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
  [self displayAlert:[MWMAlert alert:type]];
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

- (void)presentTrackWarningAlertWithCancelBlock:(nonnull MWMVoidBlock)block
{
  [self displayAlert:[MWMAlert trackWarningAlertWithCancelBlock:block]];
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
  if (UIAccessibilityIsVoiceOverRunning())
  {
    id target = UIAccessibilityFocusedElement(UIAccessibilityNotificationVoiceOverIdentifier);
    if (target)
    {
      if (!self.accessibilityReturnTargets)
        self.accessibilityReturnTargets = [NSMapTable weakToWeakObjectsMapTable];
      [self.accessibilityReturnTargets setObject:target forKey:alert];
    }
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

  self.view.accessibilityViewIsModal = YES;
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
      }
      completion:^(BOOL finished) {
        if (finished && alert == self.view.subviews.lastObject && alert.alpha > 0 &&
            UIApplication.sharedApplication.applicationState == UIApplicationStateActive &&
            UIAccessibilityIsVoiceOverRunning())
          UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification, nil);
      }];
  [ownerVC.view.window endEditing:YES];
}

- (void)closeAlert:(nullable MWMVoidBlock)completion
{
  NSArray * subviews = self.view.subviews;
  MWMAlert * closeAlert = subviews.lastObject;
  if (!closeAlert)
    return;

  UIWindow * window = self.view.window;
  UIViewController * contentController = FrontmostViewController(window);
  __weak id returnFocus = [self.accessibilityReturnTargets objectForKey:closeAlert];
  [self.accessibilityReturnTargets removeObjectForKey:closeAlert];
  MWMAlert * showAlert = (subviews.count >= 2 ? subviews[subviews.count - 2] : nil);
  [UIView animateWithDuration:AppConstants.defaultAnimationDuration
      delay:0
      options:UIViewAnimationOptionBeginFromCurrentState
      animations:^{
        closeAlert.alpha = 0.;
        if (showAlert)
          showAlert.alpha = 1.;
        else
          self.view.alpha = 0.;
      }
      completion:^(BOOL finished) {
        if (closeAlert.superview != self.view)
          return;

        [closeAlert removeFromSuperview];
        if (self.view.subviews.count == 0)
        {
          [self.view removeFromSuperview];
          [self removeFromParentViewController];
        }
        if (completion)
          completion();
        if ([self.ownerViewController isKindOfClass:[MapViewController class]])
          [(MapViewController *)self.ownerViewController refreshMapAccessibility];
        if (!finished || self.view.subviews.lastObject != showAlert || !window ||
            FrontmostViewController(window) != contentController ||
            UIApplication.sharedApplication.applicationState != UIApplicationStateActive ||
            !UIAccessibilityIsVoiceOverRunning())
          return;

        id target = returnFocus;
        UIAccessibilityPostNotification(UIAccessibilityScreenChangedNotification,
                                        IsVisibleAccessibilityTarget(target, window) ? target : nil);
      }];
}

- (BOOL)isAlertDisplayed
{
  return self.view.superview != nil;
}

@end
