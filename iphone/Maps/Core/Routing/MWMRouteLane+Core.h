#include "routing/lanes/lane_info.hpp"

@class MWMRouteLane;

NSArray<MWMRouteLane *> * MakeRouteLanes(routing::turns::lanes::LanesInfo const & lanesInfo);
