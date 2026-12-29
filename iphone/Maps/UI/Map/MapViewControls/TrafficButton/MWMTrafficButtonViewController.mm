#import "MWMTrafficButtonViewController.h"

#import <CoreApi/AltitudeFormatter.h>
#import <CoreApi/MWMMapOverlayManager.h>

#import "MWMAlertViewController.h"
#import "MWMButton.h"
#import "MWMLocationManager.h"
#import "MWMMapViewControlsCommon.h"
#import "MWMMapViewControlsManager.h"
#import "MapViewController.h"
#import "SwiftBridge.h"
#import "base/assert.hpp"

#include <cmath>

namespace
{
CGFloat const kTopOffset = 6;
CGFloat const kBadgeSpacing = 4;
CGFloat const kTrailingControlsWidth = 68;  // Compass and the recording button share the opposite edge.
NSTimeInterval const kMaxFixAge = 5;

// Match CarPlayLocation's freshness and accuracy limits. The simulator injects synthetic mountain elevations.
BOOL HasCurrentAltitude(CLLocation * location, NSTimeInterval age)
{
#if TARGET_OS_SIMULATOR
  return NO;
#else
  return location && !location.sourceInformation.isSimulatedBySoftware && age >= 0 && age < kMaxFixAge &&
         CLLocationCoordinate2DIsValid(location.coordinate) && std::isfinite(location.altitude) &&
         location.horizontalAccuracy >= 0 && location.horizontalAccuracy <= 30 &&
         location.verticalAccuracy >= 0 && location.verticalAccuracy <= 30;
#endif
}

UIVisualEffectView * ControlMaterial(CGFloat radius)
{
  UIVisualEffect * effect;
  if (@available(iOS 26.0, *))
    effect = [UIGlassEffect effectWithStyle:UIGlassEffectStyleRegular];
  else
    effect = [UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemChromeMaterial];
  UIVisualEffectView * material = [[UIVisualEffectView alloc] initWithEffect:effect];
  material.userInteractionEnabled = NO;
  material.translatesAutoresizingMaskIntoConstraints = NO;
  material.layer.cornerCurve = kCACornerCurveContinuous;
  material.layer.cornerRadius = radius;
  material.clipsToBounds = YES;
  if (@available(iOS 26.0, *))
    material.cornerConfiguration = [UICornerConfiguration configurationWithUniformRadius:[UICornerRadius fixedRadius:radius]];
  material.contentView.backgroundColor = [UIColor.systemBackgroundColor colorWithAlphaComponent:0.28];
  return material;
}
}  // namespace

@interface MWMMapViewControlsManager ()

@property(nonatomic) MWMTrafficButtonViewController * trafficButton;

@end

@interface MWMTrafficButtonViewController () <MWMMapOverlayManagerObserver, ThemeListener, MWMLocationObserver,
                                             SearchOnMapManagerObserver>

@property(nonatomic) NSLayoutConstraint * topOffset;
@property(nonatomic) NSLayoutConstraint * leftOffset;
@property(nonatomic) CGRect availableArea;
@property(nonatomic) MWMMapOverlayIsolinesState lastHandledIsolinesState;
@property(nonatomic) UIVisualEffectView * altitudeBadge;
@property(nonatomic) UILabel * altitudeLabel;
@property(nonatomic) NSTimer * altitudeExpiry;

@end

@implementation MWMTrafficButtonViewController

+ (MWMTrafficButtonViewController *)controller
{
  return [MWMMapViewControlsManager manager].trafficButton;
}

- (instancetype)init
{
  self = [super init];
  if (self)
  {
    MapViewController * ovc = [MapViewController sharedController];
    [ovc addChildViewController:self];
    [ovc.controlsView addSubview:self.view];
    [self configLayout];
    [self applyTheme];
    [StyleManager.shared addListener:self];
    [MWMMapOverlayManager addObserver:self];
    [MWMLocationManager addObserver:self];
    [ovc.searchManager addObserver:self];
  }
  return self;
}

- (void)dealloc
{
  [self.altitudeExpiry invalidate];
  [StyleManager.shared removeListener:self];
}

- (void)viewDidAppear:(BOOL)animated
{
  [super viewDidAppear:animated];
  [self updateAltitude];
  if ([MWMMapOverlayManager isoLinesEnabled])
    [self handleIsolinesState:[MWMMapOverlayManager isolinesState]];
}

- (void)viewWillDisappear:(BOOL)animated
{
  [super viewWillDisappear:animated];
  [self.altitudeExpiry invalidate];
  self.altitudeBadge.hidden = YES;
  [Toast hideAll];
}

- (void)configLayout
{
  UIView * sv = self.view;
  UIView * ov = sv.superview;

  self.topOffset = [sv.topAnchor constraintEqualToAnchor:ov.topAnchor constant:kTopOffset];
  self.topOffset.active = YES;
  self.leftOffset = [sv.leadingAnchor constraintEqualToAnchor:ov.leadingAnchor constant:kViewControlsOffsetToBounds];
  self.leftOffset.active = YES;
  MWMButton * button = static_cast<MWMButton *>(sv);
  button.accessibilityLabel = L(@"layers_title");
  button.coloring = MWMButtonColoringOther;
  button.tintColor = UIColor.labelColor;
  UIVisualEffectView * material = ControlMaterial(24);
  [button insertSubview:material atIndex:0];
  [NSLayoutConstraint activateConstraints:@[
    [material.centerXAnchor constraintEqualToAnchor:button.centerXAnchor],
    [material.centerYAnchor constraintEqualToAnchor:button.centerYAnchor],
    [material.widthAnchor constraintEqualToConstant:48],
    [material.heightAnchor constraintEqualToConstant:48]
  ]];
  [self setupAltitudeBadge];
}

- (void)setupAltitudeBadge
{
  UIImage * symbol = [UIImage systemImageNamed:@"mountain.2.fill"] ?: [UIImage imageNamed:@"ic_em_max_attitude_24"];
  UIImageView * mountain =
      [[UIImageView alloc] initWithImage:[symbol imageWithRenderingMode:UIImageRenderingModeAlwaysTemplate]];
  mountain.contentMode = UIViewContentModeScaleAspectFit;
  mountain.tintColor = UIColor.labelColor;
  self.altitudeLabel = [[UILabel alloc] init];
  self.altitudeLabel.textColor = UIColor.labelColor;
  self.altitudeLabel.font = [UIFont monospacedDigitSystemFontOfSize:14 weight:UIFontWeightSemibold];

  UIVisualEffectView * badge = ControlMaterial(16);
  self.altitudeBadge = badge;
  badge.hidden = YES;
  badge.isAccessibilityElement = YES;
  badge.accessibilityTraits = UIAccessibilityTraitStaticText;
  badge.accessibilityIdentifier = @"dirtroam_map_altitude";
  badge.accessibilityLabel = L(@"dirtroam_altitude");
  UIStackView * row = [[UIStackView alloc] initWithArrangedSubviews:@[mountain, self.altitudeLabel]];
  row.translatesAutoresizingMaskIntoConstraints = NO;
  row.alignment = UIStackViewAlignmentCenter;
  row.spacing = 6;
  [badge.contentView addSubview:row];
  [self.view.superview addSubview:badge];
  [NSLayoutConstraint activateConstraints:@[
    [badge.leadingAnchor constraintEqualToAnchor:self.view.trailingAnchor constant:kBadgeSpacing],
    [badge.centerYAnchor constraintEqualToAnchor:self.view.centerYAnchor],
    [badge.heightAnchor constraintEqualToConstant:36],
    [row.leadingAnchor constraintEqualToAnchor:badge.contentView.leadingAnchor constant:11],
    [row.trailingAnchor constraintEqualToAnchor:badge.contentView.trailingAnchor constant:-11],
    [row.centerYAnchor constraintEqualToAnchor:badge.contentView.centerYAnchor],
    [mountain.widthAnchor constraintEqualToConstant:17],
    [mountain.heightAnchor constraintEqualToConstant:17]
  ]];
}

- (void)updateAltitude
{
  [self.altitudeExpiry invalidate];
  self.altitudeExpiry = nil;
  if (self.hidden || !self.view.window || self.view.alpha == 0 || [MWMCarPlayService shared].isCarplayActivated ||
      [MapViewController sharedController].searchManager.isSearching)
  {
    self.altitudeBadge.hidden = YES;
    return;
  }

  CLLocation * location = MWMLocationManager.lastLocation;
  NSTimeInterval const age = -location.timestamp.timeIntervalSinceNow;
  NSString * value = nil;
  if (HasCurrentAltitude(location, age))
  {
    value = [AltitudeFormatter altitudeStringFromMeters:location.altitude];
    // A lost GPS fix may never deliver another callback. Expire the last reading independently.
    __weak auto weakSelf = self;
    self.altitudeExpiry = [NSTimer timerWithTimeInterval:kMaxFixAge - age repeats:NO block:^(NSTimer * timer) {
      [weakSelf updateAltitude];
    }];
    [NSRunLoop.mainRunLoop addTimer:self.altitudeExpiry forMode:NSRunLoopCommonModes];
  }

  self.altitudeLabel.text = value;
  self.altitudeBadge.accessibilityValue = value;
  if (!value.length)
  {
    self.altitudeBadge.hidden = YES;
    return;
  }
  CGFloat const available = CGRectGetWidth(self.availableArea) - kViewControlsOffsetToBounds - self.view.width -
                            kBadgeSpacing - kTrailingControlsWidth;
  CGFloat const required = [self.altitudeBadge systemLayoutSizeFittingSize:UILayoutFittingCompressedSize].width;
  self.altitudeBadge.hidden = required > available;
}

- (void)onLocationUpdate:(CLLocation *)location
{
  [self updateAltitude];
}

- (void)onLocationError:(MWMLocationStatus)locationError
{
  [self updateAltitude];
}

- (void)searchManagerWithDidChangeState:(SearchOnMapState)state
{
  // On opening, the search controller is assigned after the initial state notification.
  dispatch_async(dispatch_get_main_queue(), ^{ [self updateAltitude]; });
}

- (void)setHidden:(BOOL)hidden
{
  _hidden = hidden;
  [self refreshLayout];
}

- (void)refreshLayout
{
  dispatch_async(dispatch_get_main_queue(), ^{
    auto const availableArea = self.availableArea;
    auto const fitInAvailableArea = CGRectGetMaxY(self.view.frame) < CGRectGetMaxY(availableArea) + kTopOffset;
    auto const shouldHide = self.hidden || !fitInAvailableArea;
    auto const leftOffset = shouldHide ? -self.view.width : availableArea.origin.x + kViewControlsOffsetToBounds;
    [self.view.superview animateConstraintsWithAnimations:^{
      self.topOffset.constant = availableArea.origin.y + kTopOffset;
      self.leftOffset.constant = leftOffset;
      self.view.alpha = shouldHide ? 0 : 1;
      [self updateAltitude];
    }];
  });
}

- (void)handleTrafficState:(MWMMapOverlayTrafficState)state
{
  switch (state)
  {
  case MWMMapOverlayTrafficStateDisabled: CHECK(false, ("Incorrect traffic manager state.")); break;
  case MWMMapOverlayTrafficStateEnabled:
  case MWMMapOverlayTrafficStateWaitingData:
  case MWMMapOverlayTrafficStateOutdated: break;
  case MWMMapOverlayTrafficStateNoData:
    [Toast showWithText:L(@"traffic_data_unavailable")];
    break;
  case MWMMapOverlayTrafficStateNetworkError:
    [MWMMapOverlayManager setTrafficEnabled:NO];
    [[MWMAlertViewController activeAlertController] presentNoConnectionAlert];
    break;
  case MWMMapOverlayTrafficStateExpiredData:
    [Toast showWithText:L(@"traffic_update_maps_text")];
    break;
  case MWMMapOverlayTrafficStateExpiredApp:
    [Toast showWithText:L(@"traffic_update_app_message")];
    break;
  }
}

- (void)handleIsolinesState:(MWMMapOverlayIsolinesState)state
{
  MapViewController * mapController = [MapViewController sharedController];
  // Overlay notifications continue while the Downloader covers the map. Leave
  // those transitions pending until the map appears again.
  if (!self.view.window || mapController.navigationController.topViewController != mapController)
    return;

  // applyTheme re-derives the state on every theme/overlay poke: the hints must fire
  // on the actual transitions only, or they would stack over an unchanged NoData.
  if (state == self.lastHandledIsolinesState)
    return;
  self.lastHandledIsolinesState = state;
  switch (state)
  {
  case MWMMapOverlayIsolinesStateDisabled: break;
  case MWMMapOverlayIsolinesStateEnabled:
    if (![MWMMapOverlayManager isolinesVisible])
      [Toast showWithText:L(@"isolines_toast_zooms_1_10")];
    break;
  case MWMMapOverlayIsolinesStateNoData:
    // The layer recovers once the viewport gets terrain coverage.
    [Toast showWithText:L(@"isolines_location_error_dialog")];
    break;
  }
}

- (void)applyTheme
{
  [self updateAltitude];
  MWMButton * button = static_cast<MWMButton *>(self.view);
  BOOL const hasLayer = [self hasActiveLayer];
  UIImageSymbolConfiguration * config =
      [UIImageSymbolConfiguration configurationWithPointSize:20 weight:UIImageSymbolWeightSemibold];
  UIImage * symbol = [UIImage systemImageNamed:@"square.3.layers.3d" withConfiguration:config];
  [button setImage:symbol forState:UIControlStateNormal];
  button.accessibilityTraits = UIAccessibilityTraitButton | (hasLayer ? UIAccessibilityTraitSelected : 0);

  // The transition gate must see the layer going off, or the next NoData after a
  // re-enable would read as a repeat and the hints would stay silent.
  if (![MWMMapOverlayManager isoLinesEnabled])
    self.lastHandledIsolinesState = MWMMapOverlayIsolinesStateDisabled;
  if ([MWMMapOverlayManager trafficEnabled])
  {
    [self handleTrafficState:[MWMMapOverlayManager trafficState]];
  }
  else if ([MWMMapOverlayManager transitEnabled])
  {
    if ([MWMMapOverlayManager transitState] == MWMMapOverlayTransitStateNoData)
      [Toast showWithText:L(@"subway_data_unavailable")];
  }
  else if ([MWMMapOverlayManager isoLinesEnabled])
  {
    [self handleIsolinesState:[MWMMapOverlayManager isolinesState]];
  }
}

- (BOOL)hasActiveLayer
{
  return [MWMMapOverlayManager trafficEnabled] || [MWMMapOverlayManager transitEnabled] ||
         [MWMMapOverlayManager isoLinesEnabled] || [MWMMapOverlayManager outdoorEnabled] ||
         [MWMMapOverlayManager hikingEnabled] || [MWMMapOverlayManager cyclingEnabled];
}

- (IBAction)buttonTouchUpInside
{
  if ([self hasActiveLayer])
  {
    [MWMMapOverlayManager setTrafficEnabled:NO];
    [MWMMapOverlayManager setTransitEnabled:NO];
    [MWMMapOverlayManager setIsoLinesEnabled:NO];
    [MWMMapOverlayManager setOutdoorEnabled:NO];
    [MWMMapOverlayManager setHikingEnabled:NO];
    [MWMMapOverlayManager setCyclingEnabled:NO];
  }
  else
  {
    MWMMapViewControlsManager.manager.menuState = MWMBottomMenuStateLayers;
  }
}

+ (void)updateAvailableArea:(CGRect)frame
{
  auto controller = [self controller];
  if (CGRectEqualToRect(controller.availableArea, frame))
    return;
  controller.availableArea = frame;
  [controller refreshLayout];
}

#pragma mark - MWMMapOverlayManagerObserver

- (void)onMapOverlayUpdated
{
  [self applyTheme];
}

@end
