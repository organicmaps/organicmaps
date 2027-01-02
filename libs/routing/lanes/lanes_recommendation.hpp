#pragma once

#include "routing/lanes/lane_info.hpp"

#include <vector>

namespace routing
{
class RouteSegment;

namespace turns
{
enum class CarDirection;
}  // namespace turns
}  // namespace routing

namespace routing::turns::lanes
{
/// Selects lanes which are recommended for an end user, and the preferred one if another turn follows closely.
void SelectRecommendedLanes(std::vector<RouteSegment> & routeSegments);

// Keep signatures in the header for testing purposes
namespace impl
{
bool SetRecommendedLaneWays(CarDirection carDirection, LanesInfo & lanesInfo);

/// Recommends through and untagged lanes when the road continues past lanes which leave it.
bool SetContinuingLanesAsRecommended(CarDirection carDirection, LanesInfo & lanesInfo);

bool SetRecommendedLaneWaysApproximately(CarDirection carDirection, LanesInfo & lanesInfo);

bool SetUnrestrictedLaneAsRecommended(CarDirection carDirection, LanesInfo & lanesInfo);

/// Marks the outermost recommended lane on the given side as preferred.
void SetPreferredLane(bool isLeftSide, LanesInfo & lanesInfo);
}  // namespace impl
}  // namespace routing::turns::lanes
