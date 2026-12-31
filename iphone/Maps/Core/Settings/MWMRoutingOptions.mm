#import "MWMRoutingOptions.h"

#import "MWMCoreRouterType.h"

#include "routing/routing_options.hpp"

#include <bit>
#include <optional>

static_assert(MWMRoutingAvoidanceToll == static_cast<NSUInteger>(routing::RoutingOptions::Toll));
static_assert(MWMRoutingAvoidanceMotorway == static_cast<NSUInteger>(routing::RoutingOptions::Motorway));
static_assert(MWMRoutingAvoidanceFerry == static_cast<NSUInteger>(routing::RoutingOptions::Ferry));
static_assert(MWMRoutingAvoidanceDirty == static_cast<NSUInteger>(routing::RoutingOptions::Dirty));
static_assert(MWMRoutingAvoidanceSteps == static_cast<NSUInteger>(routing::RoutingOptions::Steps));
static_assert(MWMRoutingAvoidanceDifficultTrail == static_cast<NSUInteger>(routing::RoutingOptions::DifficultTrail));

@interface MWMRoutingOptions ()
{
  routing::RoutingOptions _options;
  std::optional<double> _maxSpeedKMpH;
}

@end

@implementation MWMRoutingOptions

+ (double)minMaxSpeedKMpH
{
  return routing::RoutingOptions::kMinMaxSpeedKMpH;
}

+ (double)maxMaxSpeedKMpH
{
  return routing::RoutingOptions::kMaxMaxSpeedKMpH;
}

- (instancetype)initWithRouterType:(MWMRouterType)routerType
{
  self = [super init];
  if (self)
  {
    _routerType = routerType;
    auto const vehicle = routing::RoutingOptions::GetVehicleType(coreRouterType(routerType));
    if (vehicle)
    {
      _options = routing::RoutingOptions::LoadFromSettings(*vehicle);
      _supportedOptions = static_cast<MWMRoutingAvoidance>(routing::RoutingOptions::GetSupportedOptions(*vehicle));
    }
    if (routerType == MWMRouterTypeVehicle)
      _maxSpeedKMpH = routing::RoutingOptions::LoadMaxSpeedFromSettings();
  }

  return self;
}

- (BOOL)avoidToll
{
  return _options.Has(routing::RoutingOptions::Road::Toll);
}

- (void)setAvoidToll:(BOOL)avoid
{
  [self setOption:(routing::RoutingOptions::Road::Toll) enabled:avoid];
}

- (BOOL)avoidDirty
{
  return _options.Has(routing::RoutingOptions::Road::Dirty);
}

- (void)setAvoidDirty:(BOOL)avoid
{
  [self setOption:(routing::RoutingOptions::Road::Dirty) enabled:avoid];
}

- (BOOL)avoidFerry
{
  return _options.Has(routing::RoutingOptions::Road::Ferry);
}

- (void)setAvoidFerry:(BOOL)avoid
{
  [self setOption:(routing::RoutingOptions::Road::Ferry) enabled:avoid];
}

- (BOOL)avoidMotorway
{
  return _options.Has(routing::RoutingOptions::Road::Motorway);
}

- (void)setAvoidMotorway:(BOOL)avoid
{
  [self setOption:(routing::RoutingOptions::Road::Motorway) enabled:avoid];
}

- (double)maxSpeedKMpH
{
  return self.routerType == MWMRouterTypeVehicle ? _maxSpeedKMpH.value_or(0.0) : 0.0;
}

- (void)setMaxSpeedKMpH:(double)maxSpeedKMpH
{
  if (self.routerType != MWMRouterTypeVehicle)
    return;
  if (routing::RoutingOptions::IsValidMaxSpeedKMpH(maxSpeedKMpH))
  {
    _maxSpeedKMpH = maxSpeedKMpH;
    routing::RoutingOptions::SaveMaxSpeedToSettings(_maxSpeedKMpH);
  }
  else
  {
    _maxSpeedKMpH.reset();
    routing::RoutingOptions::SaveMaxSpeedToSettings(std::nullopt);
  }
}

- (BOOL)hasOptions
{
  return _options.GetOptions() != 0 || self.maxSpeedKMpH > 0.0;
}

- (NSInteger)enabledOptionsCount
{
  return std::popcount(_options.GetOptions()) + (self.maxSpeedKMpH > 0.0 ? 1 : 0);
}

- (BOOL)avoidSteps
{
  return _options.Has(routing::RoutingOptions::Road::Steps);
}

- (void)setAvoidSteps:(BOOL)avoid
{
  [self setOption:(routing::RoutingOptions::Road::Steps) enabled:avoid];
}

- (BOOL)avoidDifficultTrails
{
  return _options.Has(routing::RoutingOptions::DifficultTrail);
}

- (void)setAvoidDifficultTrails:(BOOL)avoid
{
  [self setOption:routing::RoutingOptions::DifficultTrail enabled:avoid];
}

- (BOOL)routeOptimizationEnabled
{
  return routing::RoutingOptions::LoadRouteOptimizationFromSettings();
}

- (void)setRouteOptimizationEnabled:(BOOL)enabled
{
  routing::RoutingOptions::SaveRouteOptimizationToSettings(enabled);
}

- (void)save
{
  auto const vehicle = routing::RoutingOptions::GetVehicleType(coreRouterType(self.routerType));
  if (vehicle)
    routing::RoutingOptions::SaveToSettings(*vehicle, _options);
}

- (void)setOption:(routing::RoutingOptions::Road)option enabled:(BOOL)enabled
{
  if (enabled && (self.supportedOptions & option))
    _options.Add(option);
  else
    _options.Remove(option);
}

- (BOOL)isEqual:(id)object
{
  if (![object isMemberOfClass:self.class])
    return NO;
  MWMRoutingOptions * another = (MWMRoutingOptions *)object;
  // Only avoidance options and max speed: +[MWMRouter updateRoute] must not rebuild when route optimization changes.
  return another.routerType == self.routerType && another->_options.GetOptions() == _options.GetOptions() &&
         another->_maxSpeedKMpH == _maxSpeedKMpH;
}

- (NSUInteger)hash
{
  return (static_cast<NSUInteger>(self.routerType) << 8) | _options.GetOptions() |
         (static_cast<NSUInteger>(_maxSpeedKMpH.value_or(0.0)) << 16);
}

@end
