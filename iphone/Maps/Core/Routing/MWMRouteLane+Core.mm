#import "MWMRouteLane+Core.h"
#import "SwiftBridge.h"

using routing::turns::lanes::LaneWay;

static_assert(static_cast<NSInteger>(LaneWay::None) == MWMRouteLaneDirectionNone);
static_assert(static_cast<NSInteger>(LaneWay::Through) == MWMRouteLaneDirectionThrough);
static_assert(static_cast<NSInteger>(LaneWay::ReverseRight) == MWMRouteLaneDirectionReverseRight);

NSArray<MWMRouteLane *> * MakeRouteLanes(routing::turns::lanes::LanesInfo const & lanesInfo)
{
  NSMutableArray<MWMRouteLane *> * lanes = [NSMutableArray arrayWithCapacity:lanesInfo.size()];
  for (auto const & laneInfo : lanesInfo)
  {
    NSMutableArray<NSNumber *> * directions = [NSMutableArray array];
    for (auto const way : laneInfo.laneWays.GetActiveLaneWays())
      [directions addObject:@(static_cast<NSInteger>(way))];
    auto const recommended = static_cast<MWMRouteLaneDirection>(laneInfo.recommendedWay);
    [lanes addObject:[[MWMRouteLane alloc] initWithRawDirections:directions
                                            recommendedDirection:recommended
                                                     isPreferred:laneInfo.isPreferred]];
  }
  return lanes;
}
