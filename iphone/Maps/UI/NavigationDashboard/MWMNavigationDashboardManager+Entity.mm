#import "LocaleTranslator.h"
#import "MWMLocationManager.h"
#import "MWMNavigationDashboardEntity.h"
#import "MWMNavigationDashboardManager+Entity.h"
#import "MWMRouter.h"
#import "MWMRouterTransitStepInfo+Core.h"
#import "SwiftBridge.h"

#import <AudioToolbox/AudioServices.h>
#import <CoreApi/DurationFormatter.h>
#import <CoreApi/Framework.h>

#include "routing/following_info.hpp"
#include "routing/turns.hpp"
#include "routing/turns_sound_settings.hpp"
#include "routing/turns_tts_text.hpp"

#include "map/routing_manager.hpp"

#include "platform/location.hpp"

#include "geometry/distance_on_sphere.hpp"

#include "base/assert.hpp"

namespace navigation_dashboard
{
NSString * TurnInstruction(routing::turns::CarDirection carTurn, routing::turns::PedestrianDirection pedestrianTurn,
                           uint8_t exitNumber, NSString * languageTag)
{
  using namespace routing::turns;
  using namespace routing::turns::sound;

  if (pedestrianTurn == PedestrianDirection::None && carTurn == CarDirection::ExitHighwayToLeft)
    return L(@"navigation_accessibility_exit_highway_left");
  if (pedestrianTurn == PedestrianDirection::None && carTurn == CarDirection::ExitHighwayToRight)
    return L(@"navigation_accessibility_exit_highway_right");

  ASSERT(NSThread.isMainThread, ());
  static GetTtsText text;
  static std::string configuredLocale;
  auto locale = locale_translator::bcp47ToTwineLanguage(languageTag);
  if (locale.empty())
    locale = "en";
  if (configuredLocale != locale)
  {
    text.SetLocale(locale);
    configuredLocale = locale;
  }

  if (carTurn == CarDirection::ReachedYourDestination || pedestrianTurn == PedestrianDirection::ReachedYourDestination)
    return @(text.GetUpcomingDestinationNotification().c_str());

  bool const isRoundabout = carTurn == CarDirection::EnterRoundAbout || carTurn == CarDirection::StayOnRoundAbout ||
                            carTurn == CarDirection::LeaveRoundAbout;
  if (carTurn == CarDirection::None || carTurn == CarDirection::StartAtEndOfStreet ||
      carTurn == CarDirection::StayOnRoundAbout)
    carTurn = CarDirection::GoStraight;
  Notification notification(0, exitNumber, false, carTurn, measurement_utils::Units::Metric);
  notification.m_turnDirPedestrian = pedestrianTurn;
  NSString * instruction = @(text.GetTurnNotification(notification).c_str());
  if (isRoundabout && exitNumber > 0)
  {
    NSString * ordinal = [NSNumberFormatter localizedStringFromNumber:@(exitNumber)
                                                          numberStyle:NSNumberFormatterOrdinalStyle];
    NSString * exit = [NSString stringWithFormat:L(@"carplay_roundabout_exit"), ordinal];
    auto const period =
        [instruction rangeOfCharacterFromSet:[NSCharacterSet characterSetWithCharactersInString:@".。।։"]
                                     options:NSBackwardsSearch | NSAnchoredSearch];
    if (period.location != NSNotFound)
      instruction = [instruction substringToIndex:period.location];
    instruction = [NSString stringWithFormat:@"%@, %@", instruction, exit];
  }
  return instruction;
}
}  // namespace navigation_dashboard

namespace
{
UIImage * image(routing::turns::CarDirection t, bool isNextTurn)
{
  if (![MWMLocationManager lastLocation])
    return nil;

  using namespace routing::turns;
  NSString * imageName;
  switch (t)
  {
  case CarDirection::ExitHighwayToRight: imageName = @"ic_exit_highway_to_right"; break;
  case CarDirection::TurnSlightRight: imageName = @"slight_right"; break;
  case CarDirection::TurnRight: imageName = @"simple_right"; break;
  case CarDirection::TurnSharpRight: imageName = @"sharp_right"; break;
  case CarDirection::ExitHighwayToLeft: imageName = @"ic_exit_highway_to_left"; break;
  case CarDirection::TurnSlightLeft: imageName = @"slight_left"; break;
  case CarDirection::TurnLeft: imageName = @"simple_left"; break;
  case CarDirection::TurnSharpLeft: imageName = @"sharp_left"; break;
  case CarDirection::UTurnLeft: imageName = @"uturn_left"; break;
  case CarDirection::UTurnRight: imageName = @"uturn_right"; break;
  case CarDirection::ReachedYourDestination: imageName = @"finish_point"; break;
  case CarDirection::LeaveRoundAbout:
  case CarDirection::EnterRoundAbout: imageName = @"round"; break;
  case CarDirection::GoStraight: imageName = @"straight"; break;
  case CarDirection::StartAtEndOfStreet:
  case CarDirection::StayOnRoundAbout:
  case CarDirection::Count:
  case CarDirection::None: imageName = isNextTurn ? nil : @"straight"; break;
  }
  if (!imageName)
    return nil;
  return [UIImage imageNamed:isNextTurn ? [imageName stringByAppendingString:@"_then"] : imageName];
}

UIImage * image(routing::turns::PedestrianDirection t)
{
  if (![MWMLocationManager lastLocation])
    return nil;

  using namespace routing::turns;
  NSString * imageName;
  switch (t)
  {
  case PedestrianDirection::TurnRight: imageName = @"simple_right"; break;
  case PedestrianDirection::TurnLeft: imageName = @"simple_left"; break;
  case PedestrianDirection::ReachedYourDestination: imageName = @"finish_point"; break;
  case PedestrianDirection::GoStraight:
  case PedestrianDirection::Count:
  case PedestrianDirection::None: imageName = @"straight"; break;
  }
  if (!imageName)
    return nil;
  return [UIImage imageNamed:imageName];
}

NSArray<MWMRouterTransitStepInfo *> * buildRouteTransitSteps(NSArray<MWMRoutePoint *> * points)
{
  // Generate step info in format: (Segment 1 distance) (1) (Segment 2 distance) (2) ... (n-1) (Segment N distance).
  NSMutableArray<MWMRouterTransitStepInfo *> * steps = [NSMutableArray arrayWithCapacity:[points count] * 2 - 1];
  auto const numPoints = [points count];
  for (int i = 0; i < numPoints - 1; i++)
  {
    MWMRoutePoint * segmentStart = points[i];
    MWMRoutePoint * segmentEnd = points[i + 1];
    auto const distance = platform::Distance::CreateFormatted(
        ms::DistanceOnEarth(segmentStart.latitude, segmentStart.longitude, segmentEnd.latitude, segmentEnd.longitude));

    MWMRouterTransitStepInfo * segmentInfo = [[MWMRouterTransitStepInfo alloc] init];
    segmentInfo.type = MWMRouterTransitTypeRuler;
    segmentInfo.distance = @(distance.GetDistanceString().c_str());
    segmentInfo.distanceUnits = @(distance.GetUnitsString().c_str());
    steps[i * 2] = segmentInfo;

    if (i < numPoints - 2)
    {
      MWMRouterTransitStepInfo * stopInfo = [[MWMRouterTransitStepInfo alloc] init];
      stopInfo.type = MWMRouterTransitTypeIntermediatePoint;
      stopInfo.intermediateIndex = i;
      steps[i * 2 + 1] = stopInfo;
    }
  }

  return steps;
}
}  // namespace

@interface MWMNavigationDashboardEntity ()

@property(nonatomic, readwrite) BOOL showEta;
@property(nonatomic, readwrite) BOOL isWalk;

@end

@implementation MWMNavigationDashboardEntity

// MARK: - Initializers

- (instancetype)initWithFollowingInfo:(routing::FollowingInfo const &)info
                          routePoints:(NSArray<MWMRoutePoint *> *)points
                                 type:(MWMRouterType)type
{
  self = [super init];
  if (self)
  {
    BOOL const showEta = (type != MWMRouterTypeRuler);
    _timeToTarget = info.m_time;
    _targetDistance = @(info.m_distToTarget.GetDistanceString().c_str());
    _targetUnits = @(info.m_distToTarget.GetUnitsString().c_str());
    _progress = info.m_completionPercent;
    _streetName = @(info.m_nextStreetName.c_str());
    _speedLimitMps = info.m_speedLimitMps;

    _isWalk = NO;
    _showEta = showEta;

    if (type == MWMRouterTypeRuler && [points count] > 2)
      _transitSteps = buildRouteTransitSteps(points);
    else
      _transitSteps = [[NSArray alloc] init];

    if (!info.m_distToTurn.IsValid())
      return self;

    _distanceToTurn = @(info.m_distToTurn.GetDistanceString().c_str());
    _turnUnits = @(info.m_distToTurn.GetUnitsString().c_str());
    NSString * languageTag = [AppInfo sharedInfo].languageId;
    if (type == MWMRouterTypePedestrian)
    {
      _turnImage = image(info.m_pedestrianTurn);
      auto const pedestrianTurn = info.m_pedestrianTurn == routing::turns::PedestrianDirection::None
                                    ? routing::turns::PedestrianDirection::GoStraight
                                    : info.m_pedestrianTurn;
      _turnInstruction = navigation_dashboard::TurnInstruction(routing::turns::CarDirection::GoStraight, pedestrianTurn,
                                                               0, languageTag);
    }
    else
    {
      using namespace routing::turns;
      CarDirection const turn = info.m_turn;
      _turnImage = image(turn, false);
      _nextTurnImage = image(info.m_nextTurn, true);
      _turnInstruction =
          navigation_dashboard::TurnInstruction(turn, PedestrianDirection::None, info.m_exitNum, languageTag);
      if (_nextTurnImage)
        _nextTurnInstruction =
            navigation_dashboard::TurnInstruction(info.m_nextTurn, PedestrianDirection::None, 0, languageTag);
      BOOL const isRound = turn == CarDirection::EnterRoundAbout || turn == CarDirection::StayOnRoundAbout ||
                           turn == CarDirection::LeaveRoundAbout;
      if (isRound)
        _roundExitNumber = info.m_exitNum;
    }
  }
  return self;
}

- (instancetype)initWithTransitInfo:(TransitRouteInfo const &)info
{
  self = [super init];
  if (self)
  {
    _timeToTarget = info.m_totalTimeInSec;
    _targetDistance = @(info.m_totalPedestrianDistanceStr.c_str());
    _targetUnits = @(info.m_totalPedestrianUnitsSuffix.c_str());
    _isWalk = YES;
    _showEta = YES;
    NSMutableArray<MWMRouterTransitStepInfo *> * transitSteps = [NSMutableArray new];
    for (auto const & stepInfo : info.m_steps)
      [transitSteps addObject:[[MWMRouterTransitStepInfo alloc] initWithStepInfo:stepInfo]];
    _transitSteps = transitSteps;
  }
  return self;
}

// MARK: - Public methods

- (NSString *)arrival
{
  auto arrivalDate = [[NSDate date] dateByAddingTimeInterval:self.timeToTarget];
  return [DateTimeFormatter dateStringFrom:arrivalDate
                                 dateStyle:NSDateFormatterNoStyle
                                 timeStyle:NSDateFormatterShortStyle];
}

+ (NSAttributedString *)estimateDot
{
  auto attributes =
      @{NSForegroundColorAttributeName: [UIColor blackSecondaryText], NSFontAttributeName: UIFont.medium17.dynamic};
  return [[NSAttributedString alloc] initWithString:@" • " attributes:attributes];
}

- (NSAttributedString *)estimate
{
  NSDictionary * primaryAttributes =
      @{NSForegroundColorAttributeName: [UIColor blackPrimaryText], NSFontAttributeName: UIFont.semibold17.dynamic};
  NSDictionary * secondaryAttributes =
      @{NSForegroundColorAttributeName: [UIColor blackSecondaryText], NSFontAttributeName: UIFont.medium17.dynamic};

  auto result = [[NSMutableAttributedString alloc] initWithString:@""];
  if (self.showEta)
  {
    NSString * eta = [DurationFormatter routingDurationStringFromTimeInterval:self.timeToTarget];
    [result appendAttributedString:[[NSMutableAttributedString alloc] initWithString:eta attributes:primaryAttributes]];
    [result appendAttributedString:MWMNavigationDashboardEntity.estimateDot];
  }

  if (self.isWalk)
  {
    UIFont * font = primaryAttributes[NSFontAttributeName];
    auto textAttachment = [[NSTextAttachment alloc] init];
    auto image = [UIImage imageNamed:@"ic_walk"];
    textAttachment.image = image;
    auto const height = font.lineHeight;
    auto const y = height - image.size.height;
    auto const width = image.size.width * height / image.size.height;
    textAttachment.bounds = CGRectIntegral({{0, y}, {width, height}});

    NSMutableAttributedString * attrStringWithImage =
        [NSAttributedString attributedStringWithAttachment:textAttachment].mutableCopy;
    [attrStringWithImage addAttributes:secondaryAttributes range:NSMakeRange(0, attrStringWithImage.length)];
    [result appendAttributedString:attrStringWithImage];
  }

  if (self.targetDistance && self.targetUnits)
  {
    auto target = [NSString stringWithFormat:@"%@ %@", self.targetDistance, self.targetUnits];
    [result appendAttributedString:[[NSAttributedString alloc] initWithString:target attributes:secondaryAttributes]];
  }

  return result;
}

@end

@interface MWMNavigationDashboardManager ()

@property(copy, nonatomic) NSDictionary * etaAttributes;
@property(copy, nonatomic) NSDictionary * etaSecondaryAttributes;

- (void)onNavigationInfoUpdated:(MWMNavigationDashboardEntity *)entity;

@end

@implementation MWMNavigationDashboardManager (Entity)

- (void)updateFollowingInfo:(routing::FollowingInfo const &)info
                routePoints:(NSArray<MWMRoutePoint *> *)points
                       type:(MWMRouterType)type
{
  if ([MWMRouter isRouteFinished])
  {
    [MWMRouter stopRouting];
    if (UIAccessibilityIsVoiceOverRunning())
      UIAccessibilityPostNotification(UIAccessibilityAnnouncementNotification, L(@"trip_finished"));
    AudioServicesPlaySystemSound(kSystemSoundID_Vibrate);
    return;
  }
  auto const entity = [[MWMNavigationDashboardEntity alloc] initWithFollowingInfo:info routePoints:points type:type];
  [self onNavigationInfoUpdated:entity];
}

- (void)updateTransitInfo:(TransitRouteInfo const &)info
{
  auto const entity = [[MWMNavigationDashboardEntity alloc] initWithTransitInfo:info];
  [self onNavigationInfoUpdated:entity];
}

@end
