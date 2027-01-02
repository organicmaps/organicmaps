#import <Foundation/Foundation.h>

#import "MWMRouterType.h"

NS_ASSUME_NONNULL_BEGIN

typedef NS_OPTIONS(NSUInteger, MWMRoutingAvoidance) {
  MWMRoutingAvoidanceToll = 1u << 1,
  MWMRoutingAvoidanceMotorway = 1u << 2,
  MWMRoutingAvoidanceFerry = 1u << 3,
  MWMRoutingAvoidanceDirty = 1u << 4,
  MWMRoutingAvoidanceSteps = 1u << 5,
  MWMRoutingAvoidanceDifficultTrail = 1u << 6
} NS_SWIFT_NAME(RoutingAvoidance);

NS_SWIFT_NAME(RoutingOptions)
@interface MWMRoutingOptions : NSObject

@property(nonatomic, readonly) MWMRouterType routerType;
@property(nonatomic, readonly) MWMRoutingAvoidance supportedOptions;

- (instancetype)initWithRouterType:(MWMRouterType)routerType NS_DESIGNATED_INITIALIZER;
- (instancetype)init NS_UNAVAILABLE;
+ (instancetype)new NS_UNAVAILABLE;

@property(nonatomic) BOOL avoidToll;
@property(nonatomic) BOOL avoidDirty;
@property(nonatomic) BOOL avoidFerry;
@property(nonatomic) BOOL avoidMotorway;
@property(nonatomic) BOOL avoidSteps;
@property(nonatomic) BOOL avoidDifficultTrails;
/// Persisted immediately, unlike the avoidance options, which need -save.
@property(nonatomic) BOOL routeOptimizationEnabled;
/// Persisted immediately, unlike the avoidance options, which need -save.
/// Applies to car routing only; 0 disables the constraint.
@property(nonatomic) double maxSpeedKMpH;
@property(nonatomic, readonly) BOOL hasOptions;
@property(nonatomic, readonly) NSInteger enabledOptionsCount;

@property(class, nonatomic, readonly) double minMaxSpeedKMpH;
@property(class, nonatomic, readonly) double maxMaxSpeedKMpH;

- (void)save;

@end

NS_ASSUME_NONNULL_END
