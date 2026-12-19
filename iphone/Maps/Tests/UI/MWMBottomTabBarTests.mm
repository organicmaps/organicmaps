#import <XCTest/XCTest.h>

#import "MWMMapViewControlsManager.h"
#import "MapViewController.h"

#include <CoreApi/Framework.h>

#include "platform/settings.hpp"

@interface MWMBottomTabBarTests : XCTestCase
@end

@implementation MWMBottomTabBarTests

- (void)testChristmasTreeRequiresDonationUrl
{
  [MapViewController.sharedController loadViewIfNeeded];
  auto * tabBar = (UIViewController *)MWMMapViewControlsManager.manager.tabBarController;
  UIButton * helpButton = [tabBar valueForKey:@"helpButton"];
  auto const showTabBar = ^{
    [tabBar beginAppearanceTransition:YES animated:NO];
    [tabBar endAppearanceTransition];
  };

  std::string donateUrl, ny;
  settings::TryGet(settings::kDonateUrl, donateUrl);
  settings::TryGet(settings::kNY, ny);
  [self addTeardownBlock:^{
    settings::Update({{"DonateUrl", donateUrl}, {"NY", ny}});
    showTabBar();
  }];

  settings::Update({{"DonateUrl", "https://example.org/donate/"}, {"NY", "true"}});
  showTabBar();
  NSString * icon = GetFramework().CanShowCrowdfundingPromo() ? @"ic_crowdfunding" : @"ic_christmas_tree";
  XCTAssertEqualObjects([helpButton imageForState:UIControlStateNormal], [UIImage imageNamed:icon]);

  settings::Delete(settings::kDonateUrl);
  showTabBar();
  XCTAssertEqualObjects([helpButton imageForState:UIControlStateNormal], [UIImage imageNamed:@"logo"]);
}

@end
