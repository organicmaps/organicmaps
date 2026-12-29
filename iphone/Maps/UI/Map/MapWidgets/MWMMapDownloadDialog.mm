#import "MWMMapDownloadDialog.h"
#import <SafariServices/SafariServices.h>
#import "CLLocation+Mercator.h"
#import "MWMCircularProgress.h"
#import "MWMStorage+UI.h"
#import "MapViewController.h"
#import "SwiftBridge.h"

#include <CoreApi/Framework.h>

#include "storage/country_info_getter.hpp"

#include "platform/downloader_defines.hpp"
#include "platform/local_country_file_utils.hpp"
#include "platform/network_policy.hpp"
#include "platform/preferred_languages.hpp"

#include "base/assert.hpp"

namespace
{

BOOL canAutoDownload(storage::CountryId const & countryId)
{
  if (![MWMSettings autoDownloadEnabled])
    return NO;
  if (GetPlatform().ConnectionStatus() != Platform::EConnectionType::CONNECTION_WIFI)
    return NO;
  CLLocation * lastLocation = [MWMLocationManager lastLocation];
  if (!lastLocation)
    return NO;
  auto const & countryInfoGetter = GetFramework().GetCountryInfoGetter();
  if (countryId != countryInfoGetter.GetRegionCountryId(lastLocation.mercator))
    return NO;
  return YES;
}
}  // namespace

using namespace storage;

@interface MWMMapDownloadDialog () <MWMStorageObserver, MWMCircularProgressProtocol>
@property(nonatomic) BOOL onlineBaseActive;
@property(nonatomic) UIButton * credit;
@property(nonatomic) NSLayoutConstraint * creditBottom;
@property(nonatomic) NSLayoutConstraint * downloadBottom;
@property(nonatomic) UIProgressView * bar;
@property(nonatomic) BOOL carDisplay;
@property(nonatomic, copy) NSString * packageSize;
@property(strong, nonatomic) UILabel * node;
@property(strong, nonatomic) UILabel * nodeSize;
@property(strong, nonatomic) UIButton * downloadButton;
@property(strong, nonatomic) UIView * progressWrapper;

@property(weak, nonatomic) MapViewController * controller;
@property(nonatomic) MWMCircularProgress * progress;
@property(nonatomic) NSMutableArray<NSDate *> * skipDownloadTimes;
@property(nonatomic) BOOL isAutoDownloadCancelled;

@end

@implementation MWMMapDownloadDialog
{
  CountryId m_countryId;
  CountryId m_autoDownloadCountryId;
  // The country whose download failure alert is already shown.
  CountryId m_errorAlertCountryId;
}

+ (instancetype)dialogForController:(MapViewController *)controller
{
  MWMMapDownloadDialog * dialog = [[self alloc] initWithFrame:CGRectZero];
  dialog.controller = controller;
  [dialog setupControls];
  return dialog;
}

- (void)setupControls
{
  self.translatesAutoresizingMaskIntoConstraints = NO;
  self.layer.cornerCurve = kCACornerCurveContinuous;
  self.layer.cornerRadius = 20;
  self.layer.borderColor = [UIColor.whiteColor colorWithAlphaComponent:0.18].CGColor;
  self.layer.borderWidth = 1;
  self.clipsToBounds = YES;
  UIVisualEffectView * material =
      [[UIVisualEffectView alloc] initWithEffect:[UIBlurEffect effectWithStyle:UIBlurEffectStyleSystemMaterialDark]];
  material.translatesAutoresizingMaskIntoConstraints = NO;
  material.contentView.backgroundColor = [[UIColor colorFromHexString:@"102E29"] colorWithAlphaComponent:0.62];
  [self addSubview:material];

  self.node = [[UILabel alloc] init];
  self.node.font = [UIFont systemFontOfSize:16 weight:UIFontWeightSemibold];
  self.node.textColor = UIColor.whiteColor;
  self.nodeSize = [[UILabel alloc] init];
  self.nodeSize.font = [UIFont monospacedDigitSystemFontOfSize:12 weight:UIFontWeightMedium];
  self.nodeSize.textColor = [UIColor colorFromHexString:@"DFE9DF"];
  for (UILabel * label in @[self.node, self.nodeSize])
  {
    label.adjustsFontSizeToFitWidth = YES;
    label.minimumScaleFactor = 0.8;
    [label setContentCompressionResistancePriority:UILayoutPriorityDefaultLow forAxis:UILayoutConstraintAxisHorizontal];
  }
  self.bar = [[UIProgressView alloc] initWithProgressViewStyle:UIProgressViewStyleDefault];
  self.bar.progressTintColor = [UIColor colorFromHexString:@"FF772D"];
  self.bar.trackTintColor = [UIColor.whiteColor colorWithAlphaComponent:0.22];
  self.bar.hidden = YES;
  UIStackView * description = [[UIStackView alloc] initWithArrangedSubviews:@[self.node, self.nodeSize, self.bar]];
  description.axis = UILayoutConstraintAxisVertical;
  description.spacing = 3;

  self.downloadButton = [UIButton buttonWithType:UIButtonTypeSystem];
  self.downloadButton.backgroundColor = [UIColor colorFromHexString:@"FF802F"];
  self.downloadButton.tintColor = [UIColor colorFromHexString:@"102E29"];
  self.downloadButton.layer.cornerCurve = kCACornerCurveContinuous;
  self.downloadButton.layer.cornerRadius = 14;
  [self.downloadButton setImage:[UIImage systemImageNamed:@"arrow.down.to.line"] forState:UIControlStateNormal];
  self.downloadButton.accessibilityLabel = L(@"country_status_download_without_size");
  [self.downloadButton addTarget:self action:@selector(downloadAction) forControlEvents:UIControlEventTouchUpInside];
  self.progressWrapper = [[UIView alloc] init];
  UIView * action = [[UIView alloc] init];
  for (UIView * item in @[self.progressWrapper, self.downloadButton])
  {
    item.translatesAutoresizingMaskIntoConstraints = NO;
    [action addSubview:item];
    [NSLayoutConstraint activateConstraints:@[
      [item.leadingAnchor constraintEqualToAnchor:action.leadingAnchor],
      [item.trailingAnchor constraintEqualToAnchor:action.trailingAnchor],
      [item.topAnchor constraintEqualToAnchor:action.topAnchor],
      [item.bottomAnchor constraintEqualToAnchor:action.bottomAnchor]
    ]];
  }
  UIStackView * row = [[UIStackView alloc] initWithArrangedSubviews:@[description, action]];
  row.alignment = UIStackViewAlignmentCenter;
  row.translatesAutoresizingMaskIntoConstraints = NO;
  row.spacing = 10;
  [self addSubview:row];
  [NSLayoutConstraint activateConstraints:@[
    [material.topAnchor constraintEqualToAnchor:self.topAnchor],
    [material.leadingAnchor constraintEqualToAnchor:self.leadingAnchor],
    [material.trailingAnchor constraintEqualToAnchor:self.trailingAnchor],
    [material.bottomAnchor constraintEqualToAnchor:self.bottomAnchor],
    [action.widthAnchor constraintEqualToConstant:44],
    [action.heightAnchor constraintEqualToConstant:44],
    [row.topAnchor constraintEqualToAnchor:self.topAnchor constant:10],
    [row.bottomAnchor constraintEqualToAnchor:self.bottomAnchor constant:-10],
    [row.leadingAnchor constraintEqualToAnchor:self.leadingAnchor constant:16],
    [row.trailingAnchor constraintEqualToAnchor:self.trailingAnchor constant:-10]
  ]];
  self.credit = [UIButton buttonWithType:UIButtonTypeSystem];
  self.credit.translatesAutoresizingMaskIntoConstraints = NO;
  self.credit.backgroundColor = [UIColor.whiteColor colorWithAlphaComponent:0.92];
  self.credit.layer.cornerRadius = 5;
  self.credit.titleLabel.font = [UIFont systemFontOfSize:11 weight:UIFontWeightMedium];
  [self.credit setTitle:@"  © OpenStreetMap contributors  " forState:UIControlStateNormal];
  [self.credit setTitleColor:[UIColor colorFromHexString:@"102E29"] forState:UIControlStateNormal];
  [self.credit addTarget:self action:@selector(showLicense) forControlEvents:UIControlEventTouchUpInside];
}

- (void)showLicense
{
  NSURL * url = [NSURL URLWithString:@"https://www.openstreetmap.org/copyright"];
  [self.controller presentViewController:[[SFSafariViewController alloc] initWithURL:url] animated:YES completion:nil];
}

- (void)updateTrailInsets
{
  UIView * host = self.controller.viewIfLoaded;
  BOOL const phone = UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPhone;
  BOOL const landscape = host.bounds.size.width > host.bounds.size.height;
  self.creditBottom.constant = phone ? (landscape ? -162 : -226) : -107;
  self.downloadBottom.constant = phone ? (landscape ? -91 : -258) : -137;
}

- (void)setOnlineBase:(BOOL)enabled
{
  BOOL const active = GetFramework().SetDirtRoamOnlineMap(enabled && !self.carDisplay);
  self.onlineBaseActive = active;
  // The iPhone HUD owns a single link for both the online and offline base maps.
  if (UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPhone)
  {
    [self.controller setDirtRoamOnlineActive:active];
    if (active)
      [[MWMStorage sharedStorage] addObserver:self];
    return;
  }
  if (!active)
  {
    [self.credit removeFromSuperview];
    return;
  }
  if (self.credit.superview)
    return;
  UIView * host = self.controller.view;
  if (!host)
    return;
  [[MWMStorage sharedStorage] addObserver:self];
  [host insertSubview:self.credit aboveSubview:self.controller.controlsView];
  UILayoutGuide * safe = host.safeAreaLayoutGuide;
  self.creditBottom = [self.credit.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor];
  [self updateTrailInsets];
  [NSLayoutConstraint activateConstraints:@[
    [self.credit.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:18],
    self.creditBottom,
    [self.credit.heightAnchor constraintEqualToConstant:22]
  ]];
}

- (void)setCarDisplayActive:(BOOL)active
{
  self.carDisplay = active;
  if (active)
  {
    [self setOnlineBase:NO];
    [self removeFromSuperview];
  }
  if (m_countryId != kInvalidCountryId)
    [self configDialog];
}

- (void)configDialog
{
  auto & f = GetFramework();
  auto const & s = f.GetStorage();
  auto const & p = f.GetDownloadingPolicy();

  NodeAttrs nodeAttrs;
  s.GetNodeAttrs(m_countryId, nodeAttrs);

  BOOL const needsRegion = !nodeAttrs.m_present && nodeAttrs.m_status != NodeStatus::OnDisk &&
                           nodeAttrs.m_status != NodeStatus::OnDiskOutOfDate;
  [self setOnlineBase:needsRegion];
  if (self.carDisplay)
  {
    [[MWMStorage sharedStorage] addObserver:self];
    if (needsRegion)
      [[MWMCarPlayService shared] showNoMapAlert];
    else
      [[MWMCarPlayService shared] hideNoMapAlert];
    return;
  }

  // The next failure alerts again.
  if (nodeAttrs.m_status != NodeStatus::Error || !p.IsAutoRetryDownloadFailed())
    m_errorAlertCountryId = kInvalidCountryId;

  if (needsRegion && ![MWMRouter isRoutingActive])
  {
    self.node.text = @(nodeAttrs.m_nodeLocalName.c_str());
    self.packageSize = formattedSize(nodeAttrs.m_downloadSize);
    self.nodeSize.textColor = [UIColor colorFromHexString:@"DFE9DF"];
    self.bar.hidden = YES;
    NSString * label = !GetPlatform().IsConnected() ? L(@"dirtroam_no_signal") :
                        self.onlineBaseActive ? L(@"dirtroam_online_map") : L(@"download");
    self.nodeSize.text = [NSString stringWithFormat:@"%@ · %@", label, self.packageSize];

    switch (nodeAttrs.m_status)
    {
    case NodeStatus::NotDownloaded:
    case NodeStatus::Partly:
    {
      MapViewController * controller = self.controller;
      BOOL const isMapVisible = [controller.navigationController.topViewController isEqual:controller];
      if (isMapVisible && !self.isAutoDownloadCancelled && canAutoDownload(m_countryId))
      {
        m_autoDownloadCountryId = m_countryId;
        [[MWMStorage sharedStorage] downloadNode:@(m_countryId.c_str()) onSuccess:^{ [self showInQueue]; }];
      }
      else
      {
        m_autoDownloadCountryId = kInvalidCountryId;
        [self showDownloadRequest];
      }
      break;
    }
    case NodeStatus::Downloading:
    {
      auto const progress = s.GetDownloadingProgress(m_countryId);
      if (progress.m_mwmTotal > 0)
        [self showDownloading:(CGFloat)progress.m_mwmDownloaded / progress.m_mwmTotal];
      else
        [self showInQueue];
      break;
    }
    case NodeStatus::Applying:
    case NodeStatus::InQueue: [self showInQueue]; break;
    case NodeStatus::Undefined:
    case NodeStatus::Error:
      if (p.IsAutoRetryDownloadFailed())
        [self showError:nodeAttrs.m_error];
      else
        [self showInQueue];
      break;
    case NodeStatus::OnDisk:
    case NodeStatus::OnDiskOutOfDate: [self removeFromSuperview]; break;
    }
  }
  else
  {
    [self removeFromSuperview];
  }

  if (self.superview)
    [self setNeedsLayout];
}

- (void)addToSuperview
{
  if (self.superview)
    return;
  MapViewController * controller = self.controller;
  [controller.view insertSubview:self aboveSubview:controller.controlsView];
  [[MWMStorage sharedStorage] addObserver:self];

  UILayoutGuide * safe = controller.view.safeAreaLayoutGuide;
  NSLayoutConstraint * width = [self.widthAnchor constraintEqualToConstant:274];
  width.priority = UILayoutPriorityDefaultHigh;
  self.downloadBottom = [self.bottomAnchor constraintEqualToAnchor:safe.bottomAnchor];
  [self updateTrailInsets];
  [NSLayoutConstraint activateConstraints:@[
    [self.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:18],
    [self.trailingAnchor constraintLessThanOrEqualToAnchor:safe.trailingAnchor constant:-74],
    self.downloadBottom,
    width
  ]];
}

- (void)removeFromSuperview
{
  [[MWMCarPlayService shared] hideNoMapAlert];
  _progress.state = MWMCircularProgressStateNormal;
  // While routing, the download card may be hidden before the offline region finishes.
  if (!self.onlineBaseActive)
    [[MWMStorage sharedStorage] removeObserver:self];
  [super removeFromSuperview];
}

- (void)showError:(NodeErrorCode)errorCode
{
  if (errorCode == NodeErrorCode::NoError)
    return;
  self.bar.hidden = YES;
  self.nodeSize.textColor = [UIColor colorFromHexString:@"FFAD94"];
  self.nodeSize.text = L(@"country_status_download_failed");
  self.downloadButton.hidden = YES;
  self.progressWrapper.hidden = NO;
  self.progress.state = MWMCircularProgressStateFailed;
  MWMAlertViewController * avc = self.controller.alertController;
  [self addToSuperview];
  // Every storage event of the failed map (e.g. of each terrain block) comes here: alert only once.
  if (m_errorAlertCountryId == m_countryId)
    return;
  m_errorAlertCountryId = m_countryId;
  // The viewport, and m_countryId with it, can change while the alert is open.
  NSString * countryId = @(m_countryId.c_str());
  auto const retryBlock = ^{ [[MWMStorage sharedStorage] retryDownloadNodeWithAlerts:countryId]; };
  auto const cancelBlock = ^{ [[MWMStorage sharedStorage] cancelDownloadNode:countryId]; };
  switch (errorCode)
  {
  case NodeErrorCode::NoError: break;
  case NodeErrorCode::UnknownError:
    [avc presentDownloaderInternalErrorAlertWithOkBlock:retryBlock cancelBlock:cancelBlock];
    break;
  case NodeErrorCode::OutOfMemFailed: [avc presentDownloaderNotEnoughSpaceAlert]; break;
  case NodeErrorCode::NoInetConnection:
    [avc presentDownloaderNoConnectionAlertWithOkBlock:retryBlock cancelBlock:cancelBlock];
    break;
  }
}

- (void)showDownloadRequest
{
  if (self.onlineBaseActive && UIDevice.currentDevice.userInterfaceIdiom == UIUserInterfaceIdiomPhone &&
      GetPlatform().IsConnected())
  {
    // The immersive map keeps attribution. Downloads are available from Layers and Settings.
    [self removeFromSuperview];
    return;
  }
  self.downloadButton.hidden = NO;
  self.progressWrapper.hidden = YES;
  [self addToSuperview];
}

- (void)showDownloading:(CGFloat)progress
{
  progress *= AppConstants.maxProgress;
  self.nodeSize.textColor = [UIColor colorFromHexString:@"DFE9DF"];
  self.nodeSize.text = [NSString stringWithFormat:@"%.1f%%  ·  %@", progress * 100.f, self.packageSize ?: @""];
  self.bar.hidden = NO;
  self.bar.progress = progress;
  self.bar.accessibilityLabel = L(@"downloader_downloading");
  self.downloadButton.hidden = YES;
  self.progressWrapper.hidden = NO;
  self.progress.progress = progress;
  [self addToSuperview];
}

- (void)showInQueue
{
  self.nodeSize.textColor = [UIColor colorFromHexString:@"DFE9DF"];
  self.bar.hidden = YES;
  self.nodeSize.text = L(@"downloader_queued");
  self.downloadButton.hidden = YES;
  self.progressWrapper.hidden = NO;
  self.progress.state = MWMCircularProgressStateSpinner;
  [self addToSuperview];
}

- (void)processViewportCountryEvent:(CountryId const &)countryId
{
  m_countryId = countryId;
  if (countryId == kInvalidCountryId)
  {
    [self setOnlineBase:NO];
    [self removeFromSuperview];
  }
  else
    [self configDialog];
}

#pragma mark - MWMStorageObserver

- (void)processCountryEvent:(NSString *)countryId
{
  if (m_countryId != countryId.UTF8String)
    return;
  if (m_countryId != kInvalidCountryId)
    [self configDialog];
}

- (void)processCountry:(NSString *)countryId progress:(MWMStorageProgress)progress
{
  if (self.superview && m_countryId == countryId.UTF8String && progress.mwmTotal > 0)
    [self showDownloading:(CGFloat)progress.mwmDownloaded / progress.mwmTotal];
}

#pragma mark - MWMCircularProgressDelegate

- (void)progressButtonPressed:(nonnull MWMCircularProgress *)progress
{
  if (progress.state == MWMCircularProgressStateFailed)
    [[MWMStorage sharedStorage] retryDownloadNodeWithAlerts:@(m_countryId.c_str())];
  else
  {
    if (m_autoDownloadCountryId == m_countryId)
      self.isAutoDownloadCancelled = YES;
    [[MWMStorage sharedStorage] cancelDownloadNode:@(m_countryId.c_str())];
  }
}

#pragma mark - Actions

- (void)downloadAction
{
  [[MWMStorage sharedStorage] downloadNode:@(m_countryId.c_str()) onSuccess:^{ [self showInQueue]; }];
}

#pragma mark - Properties

- (MWMCircularProgress *)progress
{
  if (!_progress)
  {
    _progress = [MWMCircularProgress downloaderProgressForParentView:self.progressWrapper];
    _progress.delegate = self;
  }
  return _progress;
}

- (NSMutableArray<NSDate *> *)skipDownloadTimes
{
  if (!_skipDownloadTimes)
    _skipDownloadTimes = [@[] mutableCopy];
  return _skipDownloadTimes;
}

@end
