#import "MWMOsmAuthAlert.h"
#import "MWMAlertViewController.h"

#include "editor/osm_auth.hpp"

static NSString * const kMap2OsmLoginSegue = @"Map2OsmLogin";

@implementation MWMOsmAuthAlert

+ (instancetype)alert
{
  MWMOsmAuthAlert * alert = [NSBundle.mainBundle loadNibNamed:[self className] owner:nil options:nil].firstObject;
  return alert;
}

- (IBAction)osmTap
{
  [self
      close:^{ [self.alertController.ownerViewController performSegueWithIdentifier:kMap2OsmLoginSegue sender:nil]; }];
}

- (IBAction)signUpTap
{
  [self close:^{
    [self.alertController.ownerViewController openUrl:@(osm::OsmOAuth::ServerAuth().GetRegistrationURL().c_str())];
  }];
}

- (IBAction)closeTap
{
  [self close:nil];
}

@end
