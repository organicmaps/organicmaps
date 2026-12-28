#import "MWMAuthorizationLoginViewController.h"
#import "MWMAlertViewController.h"
#import "MWMAuthorizationCommon.h"
#import "MWMSettings.h"

#include <CoreApi/Framework.h>

namespace
{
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
@property(weak, nonatomic) IBOutlet UIButton * historyButton;
@property(weak, nonatomic) IBOutlet UILabel * changesCountLabel;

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
  if (AuthorizationHaveCredentials())
  {
    [self showCachedProfile:nil];
    RefreshOSMUserProfile();
  }
  else
  {
    self.title = L(@"profile");
    self.authView.hidden = NO;
    self.accountView.hidden = YES;
    self.navigationItem.rightBarButtonItem = nil;
  }

  AuthorizationSetNeedCheck(NO);
}

- (void)showCachedProfile:(NSNotification *)notification
{
  self.authView.hidden = YES;
  self.accountView.hidden = NO;

  if (!self.navigationItem.rightBarButtonItem)
    self.navigationItem.rightBarButtonItem = [[UIBarButtonItem alloc] initWithTitle:@"•••"
                                                                              style:UIBarButtonItemStylePlain
                                                                             target:self
                                                                             action:@selector(showActionSheet)];

  NSString * name = OSMUserName();
  self.title = name.length ? name : L(@"osm_account");
  self.historyButton.enabled = name.length > 0;
  self.changesCountLabel.text = OSMUserChangesetsCount().stringValue ?: @"—";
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
  [self performOnlineAction:^{ [self performSegueWithIdentifier:kOSMAuthSegue sender:nil]; }];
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
