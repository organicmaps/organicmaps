#import "MWMAuthorizationLoginViewController.h"
#import "MWMAlertViewController.h"
#import "MWMAuthorizationCommon.h"
#import "MWMSettings.h"

#include <CoreApi/Framework.h>

namespace
{
NSString * const kWebViewAuthSegue = @"Authorization2WebViewAuthorizationSegue";
NSString * const kOSMAuthSegue = @"Authorization2OSMAuthorizationSegue";

NSString * const kCancel = L(@"cancel");
NSString * const kLogout = L(@"logout");
NSString * const kRefresh = L(@"refresh");
}  // namespace

using namespace osm;
using namespace osm_auth_ios;

@interface MWMAuthorizationLoginViewController ()

@property(weak, nonatomic) IBOutlet UIView * authView;
@property(weak, nonatomic) IBOutlet UIView * accountView;

@property(weak, nonatomic) IBOutlet UIButton * loginWithBrowserOSMButton;
@property(weak, nonatomic) IBOutlet UIButton * loginWithPasswordOSMButton;
@property(weak, nonatomic) IBOutlet UIButton * signupButton;

@property(weak, nonatomic) IBOutlet UILabel * changesCountLabel;
@property(weak, nonatomic) IBOutlet UILabel * lastUpdateLabel;

@end

@implementation MWMAuthorizationLoginViewController

- (void)viewDidLoad
{
  [super viewDidLoad];
  [NSNotificationCenter.defaultCenter addObserver:self
                                         selector:@selector(showCachedProfile:)
                                             name:MWMOSMUserProfileDidChangeNotification
                                           object:NSUserDefaults.standardUserDefaults];
}

- (void)viewWillAppear:(BOOL)animated
{
  [super viewWillAppear:animated];
  [self checkConnection];
  if (AuthorizationHaveCredentials())
    [self configHaveAuth];
  else
    [self configNoAuth];

  AuthorizationSetNeedCheck(NO);
}

- (void)checkConnection
{
  self.signupButton.enabled = Platform::IsConnected();
}

- (void)configHaveAuth
{
  self.authView.hidden = YES;
  self.accountView.hidden = NO;

  self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"•••"
                                                                            style:UIBarButtonItemStylePlain
                                                                           target:self
                                                                           action:@selector(showActionSheet)];
  [self showCachedProfile:nil];
  RefreshOSMUserProfile();
}

- (void)configNoAuth
{
  self.title = L(@"profile");
  self.authView.hidden = NO;
  self.accountView.hidden = YES;
}

#pragma mark - Actions

- (void)performOnlineAction:(MWMVoidBlock)block
{
  if (Platform::IsConnected())
    block();
  else
    [self.alertController presentNoConnectionAlert];
}

- (IBAction)loginWithBrowser
{
  [self performOnlineAction:^{ [self openUrl:@(OsmOAuth::ServerAuth().BuildOAuth2Url().c_str()) externally:YES]; }];
}

- (IBAction)loginWithPassword
{
  [self
      performOnlineAction:^{ [self performSegueWithIdentifier:kOSMAuthSegue sender:self.loginWithPasswordOSMButton]; }];
}

- (IBAction)signup
{
  [self performOnlineAction:^{ [self openUrl:@(OsmOAuth::ServerAuth().GetRegistrationURL().c_str())]; }];
}

- (IBAction)osmTap
{
  [self openUrl:L(@"osm_wiki_about_url")];
}

- (IBAction)historyTap
{
  NSString * name = OSMUserName();
  if (name.length)
    [self openUrl:@(OsmOAuth::ServerAuth().GetHistoryURL(name.UTF8String).c_str())];
}

- (void)logout
{
  AuthorizationClearCredentials();
  [self.navigationController popViewControllerAnimated:YES];
}

- (void)showCachedProfile:(NSNotification *)notification
{
  NSString * name = OSMUserName();
  self.title = name.length ? name : L(@"osm_account");
  self.changesCountLabel.text = @(OSMUserChangesetsCount()).stringValue;
}

#pragma mark - ActionSheet

- (void)showActionSheet
{
  UIAlertController * alertController = [UIAlertController alertControllerWithTitle:nil
                                                                            message:nil
                                                                     preferredStyle:UIAlertControllerStyleActionSheet];
  alertController.popoverPresentationController.barButtonItem = self.navigationItem.rightBarButtonItem;
  [alertController addAction:[UIAlertAction actionWithTitle:kRefresh
                                                      style:UIAlertActionStyleDefault
                                                    handler:^(UIAlertAction * action) { RefreshOSMUserProfile(); }]];
  [alertController addAction:[UIAlertAction actionWithTitle:kLogout
                                                      style:UIAlertActionStyleDestructive
                                                    handler:^(UIAlertAction * action) { [self logout]; }]];
  [alertController addAction:[UIAlertAction actionWithTitle:kCancel style:UIAlertActionStyleCancel handler:nil]];

  [self presentViewController:alertController animated:YES completion:nil];
}

@end
