#include "lanes_recommendation.hpp"

#include "routing/route.hpp"

#include "geometry/mercator.hpp"

#include <algorithm>
#include <initializer_list>

namespace routing::turns::lanes
{
namespace
{
void FixRecommendedReverseLane(LaneWays & ways, LaneWay const recommendedWay)
{
  if (recommendedWay == LaneWay::ReverseLeft)
    ways.Remove(LaneWay::ReverseRight);
  else if (recommendedWay == LaneWay::ReverseRight)
    ways.Remove(LaneWay::ReverseLeft);
}

bool HasAnyLaneWay(LanesInfo const & lanesInfo, std::initializer_list<LaneWay> ways)
{
  return std::any_of(lanesInfo.begin(), lanesInfo.end(), [ways](LaneInfo const & lane)
  { return std::any_of(ways.begin(), ways.end(), [&lane](LaneWay way) { return lane.laneWays.Contains(way); }); });
}

/// Returns None if lanes can't show the direction.
LaneWay GetLaneWay(CarDirection const carDirection)
{
  switch (carDirection)
  {
  case CarDirection::GoStraight: return LaneWay::Through;
  case CarDirection::TurnRight: return LaneWay::Right;
  case CarDirection::TurnSharpRight: return LaneWay::SharpRight;
  case CarDirection::TurnSlightRight: [[fallthrough]];
  case CarDirection::ExitHighwayToRight: return LaneWay::SlightRight;
  case CarDirection::TurnLeft: return LaneWay::Left;
  case CarDirection::TurnSharpLeft: return LaneWay::SharpLeft;
  case CarDirection::TurnSlightLeft: [[fallthrough]];
  case CarDirection::ExitHighwayToLeft: return LaneWay::SlightLeft;
  case CarDirection::UTurnLeft: return LaneWay::ReverseLeft;
  case CarDirection::UTurnRight: return LaneWay::ReverseRight;
  default: return LaneWay::None;
  }
}

/// The turn direction is calculated from the road geometry and may differ from the lane markings, e.g. a slight left
/// turn from lanes marked as left. Use the markings, so that the turn and its lanes show the same.
void SyncTurnWithLanes(RouteSegment & segment)
{
  auto const & turn = segment.GetTurn();
  CarDirection constexpr kTurns[] = {CarDirection::GoStraight,     CarDirection::TurnLeft,
                                     CarDirection::TurnSlightLeft, CarDirection::TurnSharpLeft,
                                     CarDirection::TurnRight,      CarDirection::TurnSlightRight,
                                     CarDirection::TurnSharpRight};
  // Highway exits, U-turns and so on say more than the markings.
  if (std::find(std::begin(kTurns), std::end(kTurns), turn.m_turn) == std::end(kTurns))
    return;

  auto way = LaneWay::None;
  for (auto const & lane : turn.m_lanes)
  {
    if (lane.recommendedWay == LaneWay::None)
      continue;
    if (way != LaneWay::None && way != lane.recommendedWay)
      return;
    way = lane.recommendedWay;
  }
  auto const it = std::find_if(std::begin(kTurns), std::end(kTurns),
                               [way](CarDirection direction) { return GetLaneWay(direction) == way; });
  if (it != std::end(kTurns))
    segment.SetTurnDirection(*it);
}

// There is no time to change lanes before a closer turn.
double constexpr kCloseTurnDistM = 400.0;

size_t CountRecommendedLanes(LanesInfo const & lanesInfo)
{
  return std::count_if(lanesInfo.begin(), lanesInfo.end(),
                       [](LaneInfo const & lane) { return lane.recommendedWay != LaneWay::None; });
}

/// The driver stays on the road, so it doesn't matter which lane to take.
bool IsContinuing(TurnItem const & turn)
{
  return turn.m_turn == CarDirection::GoStraight ||
         std::any_of(turn.m_lanes.begin(), turn.m_lanes.end(),
                     [](LaneInfo const & lane) { return lane.recommendedWay == LaneWay::Through; });
}

void SelectPreferredLane(std::vector<RouteSegment> & routeSegments, size_t index)
{
  auto & segment = routeSegments[index];
  auto const direction = segment.GetTurn().m_turn;
  auto & lanesInfo = segment.GetTurnLanes();
  if (CountRecommendedLanes(lanesInfo) < 2)
    return;

  if (direction == CarDirection::UTurnLeft || direction == CarDirection::UTurnRight)
    return impl::SetPreferredLane(direction == CarDirection::UTurnLeft, lanesInfo);

  double distance = 0.0;
  for (size_t i = index + 1; i < routeSegments.size(); ++i)
  {
    distance += mercator::DistanceOnEarth(routeSegments[i - 1].GetJunction().GetPoint(),
                                          routeSegments[i].GetJunction().GetPoint());
    if (distance > kCloseTurnDistM)
      return;

    auto const & next = routeSegments[i].GetTurn();
    if (next.IsTurnNone() || IsContinuing(next))
      continue;

    // With several lanes for the next turn it doesn't matter which lane to take now.
    if (CountRecommendedLanes(next.m_lanes) > 1)
      return;
    bool const isLeft = IsTurnMadeFromLeft(next.m_turn);
    if (isLeft || IsTurnMadeFromRight(next.m_turn))
      impl::SetPreferredLane(isLeft, lanesInfo);
    return;
  }
}
}  // namespace

void SelectRecommendedLanes(std::vector<RouteSegment> & routeSegments)
{
  for (auto & segment : routeSegments)
  {
    auto & t = segment.GetTurn();
    if (t.IsTurnNone() || t.m_lanes.empty())
      continue;
    auto & lanesInfo = segment.GetTurnLanes();
    // Check if there are elements in lanesInfo that correspond with the turn exactly.
    // If so, fix up all the elements in lanesInfo that correspond with the turn.
    if (impl::SetRecommendedLaneWays(t.m_turn, lanesInfo))
      continue;
    // If not, check if the turn just follows the road past lanes that leave it.
    if ((t.m_turn == CarDirection::GoStraight || !t.m_isLeavingRoad) &&
        impl::SetContinuingLanesAsRecommended(t.m_turn, lanesInfo))
      continue;
    // If not, check if there are elements in lanesInfo that correspond with the turn
    // approximately. If so, fix up all those elements.
    if (impl::SetRecommendedLaneWaysApproximately(t.m_turn, lanesInfo))
      continue;
    // If not, check if there is an unrestricted lane that could correspond to the
    // turn. If so, fix up that lane.
    if (impl::SetUnrestrictedLaneAsRecommended(t.m_turn, lanesInfo))
      continue;
    // Otherwise, we don't have lane recommendations for the user, so we don't
    // want to send the lane data any further.
    segment.ClearTurnLanes();
  }

  for (size_t i = 0; i < routeSegments.size(); ++i)
    SelectPreferredLane(routeSegments, i);

  for (auto & segment : routeSegments)
    SyncTurnWithLanes(segment);
}

bool impl::SetRecommendedLaneWays(CarDirection const carDirection, LanesInfo & lanesInfo)
{
  auto const laneWay = GetLaneWay(carDirection);
  if (laneWay == LaneWay::None)
    return false;

  bool isLaneConformed = false;
  for (auto & [laneWays, recommendedWay, isPreferred] : lanesInfo)
  {
    if (laneWays.Contains(laneWay))
    {
      recommendedWay = laneWay;
      isLaneConformed = true;
    }
    FixRecommendedReverseLane(laneWays, recommendedWay);
  }
  return isLaneConformed;
}

bool impl::SetContinuingLanesAsRecommended(CarDirection const carDirection, LanesInfo & lanesInfo)
{
  bool const hasLeft = HasAnyLaneWay(lanesInfo, {LaneWay::SharpLeft, LaneWay::Left, LaneWay::SlightLeft});
  bool const hasRight = HasAnyLaneWay(lanesInfo, {LaneWay::SharpRight, LaneWay::Right, LaneWay::SlightRight});
  switch (carDirection)
  {
  case CarDirection::GoStraight:
    // A merging lane ends, but it doesn't leave the road.
    if (!hasLeft && !hasRight && !HasAnyLaneWay(lanesInfo, {LaneWay::MergeToLeft, LaneWay::MergeToRight}))
      return false;
    break;
  // A slight turn away from the only marked side is a bend of the road, not an exit from it.
  case CarDirection::TurnSlightLeft:
    if (hasLeft || !hasRight)
      return false;
    break;
  case CarDirection::TurnSlightRight:
    if (hasRight || !hasLeft)
      return false;
    break;
  default: return false;
  }

  bool isLaneConformed = false;
  for (auto & [laneWays, recommendedWay, isPreferred] : lanesInfo)
  {
    // Often only the turning lanes are tagged, the rest continue along the road.
    if (laneWays.Contains(LaneWay::Through) || laneWays.IsUnrestricted())
    {
      recommendedWay = LaneWay::Through;
      isLaneConformed = true;
    }
  }
  return isLaneConformed;
}

bool impl::SetRecommendedLaneWaysApproximately(CarDirection const carDirection, LanesInfo & lanesInfo)
{
  std::vector<LaneWay> approximateLaneWays;
  switch (carDirection)
  {
  case CarDirection::UTurnLeft: approximateLaneWays = {LaneWay::SharpLeft, LaneWay::Left}; break;
  case CarDirection::TurnSharpLeft: approximateLaneWays = {LaneWay::Left}; break;
  case CarDirection::TurnLeft: approximateLaneWays = {LaneWay::SlightLeft, LaneWay::SharpLeft}; break;
  case CarDirection::TurnSlightLeft: [[fallthrough]];
  case CarDirection::ExitHighwayToLeft: approximateLaneWays = {LaneWay::Left}; break;
  case CarDirection::GoStraight: approximateLaneWays = {LaneWay::SlightRight, LaneWay::SlightLeft}; break;
  case CarDirection::ExitHighwayToRight: [[fallthrough]];
  case CarDirection::TurnSlightRight: approximateLaneWays = {LaneWay::Right}; break;
  case CarDirection::TurnRight: approximateLaneWays = {LaneWay::SlightRight, LaneWay::SharpRight}; break;
  case CarDirection::TurnSharpRight: approximateLaneWays = {LaneWay::Right}; break;
  case CarDirection::UTurnRight: approximateLaneWays = {LaneWay::SharpRight, LaneWay::Right}; break;
  default: return false;
  }

  bool isLaneConformed = false;
  for (auto & [laneWays, recommendedWay, isPreferred] : lanesInfo)
  {
    for (auto const & laneWay : approximateLaneWays)
    {
      if (laneWays.Contains(laneWay))
      {
        recommendedWay = laneWay;
        // Turning lanes are often used for U-turns without being marked.
        if (carDirection == CarDirection::UTurnLeft || carDirection == CarDirection::UTurnRight)
        {
          recommendedWay = GetLaneWay(carDirection);
          laneWays.Add(recommendedWay);
        }
        isLaneConformed = true;
        break;
      }
    }
  }

  return isLaneConformed;
}

bool impl::SetUnrestrictedLaneAsRecommended(CarDirection const carDirection, LanesInfo & lanesInfo)
{
  static auto constexpr setFirstUnrestrictedLane = [](LaneWay const laneWay, auto beginIt, auto endIt)
  {
    auto it = std::find_if(beginIt, endIt, [](auto const & laneInfo) { return laneInfo.laneWays.IsUnrestricted(); });
    if (it == endIt)
      return false;
    it->recommendedWay = laneWay;
    return true;
  };

  if (IsTurnMadeFromLeft(carDirection))
    return setFirstUnrestrictedLane(GetLaneWay(carDirection), lanesInfo.begin(), lanesInfo.end());
  if (IsTurnMadeFromRight(carDirection))
    return setFirstUnrestrictedLane(GetLaneWay(carDirection), lanesInfo.rbegin(), lanesInfo.rend());
  return false;
}

void impl::SetPreferredLane(bool const isLeftSide, LanesInfo & lanesInfo)
{
  auto const isRecommended = [](LaneInfo const & lane) { return lane.recommendedWay != LaneWay::None; };
  if (isLeftSide)
  {
    if (auto const it = std::find_if(lanesInfo.begin(), lanesInfo.end(), isRecommended); it != lanesInfo.end())
      it->isPreferred = true;
  }
  else if (auto const it = std::find_if(lanesInfo.rbegin(), lanesInfo.rend(), isRecommended); it != lanesInfo.rend())
    it->isPreferred = true;
}
}  // namespace routing::turns::lanes
