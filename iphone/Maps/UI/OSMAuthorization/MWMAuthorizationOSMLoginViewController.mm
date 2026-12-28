#import "MWMAuthorizationOSMLoginViewController.h"
#import "MWMAlertViewController.h"
#import "MWMAuthorizationCommon.h"
#import "MWMCircularProgress.h"
#import "SwiftBridge.h"

#include "base/logging.hpp"
#include "editor/osm_auth.hpp"
#include "platform/platform.hpp"

using namespace osm;

@interface MWMAuthorizationOSMLoginViewController () <UITextFieldDelegate>

@property(weak, nonatomic) IBOutlet UITextField * loginTextField;
@property(weak, nonatomic) IBOutlet UITextField * passwordTextField;
@property(weak, nonatomic) IBOutlet UIButton * loginButton;
@property(weak, nonatomic) IBOutlet UIButton * forgotButton;
@property(weak, nonatomic) IBOutlet UIView * spinnerView;

@property(nonatomic) MWMCircularProgress * spinner;

@end

@implementation MWMAuthorizationOSMLoginViewController

- (void)viewDidLoad
{
  [super viewDidLoad];
  self.title = L(@"osm_account");
  [self stopSpinner];
}

- (void)viewDidAppear:(BOOL)animated
{
  [super viewDidAppear:animated];
  if (!self.loginTextField.text.length && !self.passwordTextField.text.length)
    [self.loginTextField becomeFirstResponder];
}

- (BOOL)shouldAutorotate
{
  return NO;
}

#pragma mark - UITextFieldDelegate

- (BOOL)textFieldShouldReturn:(UITextField *)textField
{
  if ([textField isEqual:self.loginTextField])
  {
    [self.passwordTextField becomeFirstResponder];
  }
  else if ([textField isEqual:self.passwordTextField])
  {
    [textField resignFirstResponder];
    [self login];
  }
  return YES;
}

- (void)startSpinner
{
  self.spinnerView.hidden = NO;
  self.spinner = [[MWMCircularProgress alloc] initWithParentView:self.spinnerView];
  [self.spinner setInvertColor:YES];
  self.spinner.state = MWMCircularProgressStateSpinner;
  self.loginTextField.enabled = NO;
  self.passwordTextField.enabled = NO;
  self.forgotButton.enabled = NO;
  [self.loginButton setTitle:@"" forState:UIControlStateNormal];
}

- (void)stopSpinner
{
  self.spinnerView.hidden = YES;
  self.spinner = nil;
  self.loginTextField.enabled = YES;
  self.passwordTextField.enabled = YES;
  self.forgotButton.enabled = YES;
  [self.loginButton setTitle:L(@"login") forState:UIControlStateNormal];
}

#pragma mark - Actions

- (IBAction)login
{
  if (!self.loginButton.enabled || self.spinner)
    return;
  if (!Platform::IsConnected())
  {
    [self.alertController presentNoConnectionAlert];
    return;
  }

  NSString * username = self.loginTextField.text;
  NSString * password = self.passwordTextField.text;
  [self startSpinner];
  dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
    OsmOAuth auth = OsmOAuth::ServerAuth();
    bool invalidCredentials = false;
    try
    {
      invalidCredentials = !auth.AuthorizePassword(username.UTF8String, password.UTF8String);
    }
    catch (std::exception const &)
    {
      // The exception can contain the server response.
      LOG(LWARNING, ("OpenStreetMap password sign-in failed"));
    }

    dispatch_async(dispatch_get_main_queue(), ^{
      [self stopSpinner];
      // Discard a late password reply after Back or a successful browser sign-in.
      if (self.navigationController.topViewController != self || osm_auth_ios::AuthorizationHaveCredentials())
        return;

      if (auth.IsAuthorized())
      {
        osm_auth_ios::AuthorizationStoreCredentials(auth.GetAuthToken());
        [self closeAfterLogin];
      }
      else if (invalidCredentials)
        [self.alertController presentInvalidUserNameOrPasswordAlert];
      else
        [self.alertController presentInfoAlert:L(@"osm_account") text:L(@"osm_login_failed")];
    });
  });
}

- (void)closeAfterLogin
{
  UINavigationController * navigation = self.navigationController;
  for (UIViewController * vc in navigation.viewControllers)
  {
    if ([vc isKindOfClass:[SettingsViewController class]])
    {
      [navigation popToViewController:vc animated:YES];
      return;
    }
  }
  [navigation popToRootViewControllerAnimated:YES];
}

- (IBAction)cancel
{
  [self.navigationController popViewControllerAnimated:YES];
}
- (IBAction)forgotPassword
{
  [self openUrl:@(OsmOAuth::ServerAuth().GetResetPasswordURL().c_str())];
}

@end
