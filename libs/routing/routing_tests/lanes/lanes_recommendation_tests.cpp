#include "routing/turns.hpp"
#include "testing/testing.hpp"

#include "routing/lanes/lanes_parser.hpp"
#include "routing/lanes/lanes_recommendation.hpp"
#include "routing/routing_tests/tools.hpp"

#include "geometry/mercator.hpp"

#include <algorithm>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace routing::turns::lanes::test
{
namespace
{
/// Runs the whole selection for a turn:lanes tag.
TurnItem SelectTurn(std::string_view tag, CarDirection direction, bool isLeavingRoad = false)
{
  std::vector<TurnItem> turns = {{1, direction}, {2, CarDirection::ReachedYourDestination}};
  turns[0].m_lanes = ParseLanes(tag);
  turns[0].m_isLeavingRoad = isLeavingRoad;
  std::vector<RouteSegment> routeSegments;
  RouteSegmentsFrom({}, {}, turns, {}, routeSegments);
  SelectRecommendedLanes(routeSegments);
  return routeSegments[0].GetTurn();
}

/// Empty result means that lanes are not shown.
LanesInfo SelectLanes(std::string_view tag, CarDirection direction)
{
  return SelectTurn(tag, direction).m_lanes;
}

/// Recommended way of every lane, e.g. "Through|Right", with "-" for lanes to avoid.
std::string GetRecommended(LanesInfo const & lanesInfo)
{
  std::string result;
  for (auto const & lane : lanesInfo)
  {
    if (!result.empty())
      result += '|';
    result += lane.recommendedWay == LaneWay::None ? "-" : DebugPrint(lane.recommendedWay);
  }
  return result;
}

std::string GetRecommended(std::string_view tag, CarDirection direction)
{
  return GetRecommended(SelectLanes(tag, direction));
}

struct LanesCase
{
  std::string_view tag;
  CarDirection direction;
  std::string_view expected;
};

void CheckLanes(std::vector<LanesCase> const & cases)
{
  for (auto const & [tag, direction, expected] : cases)
    TEST_EQUAL(GetRecommended(tag, direction), expected, (tag, direction));
}

// Layouts which are checked with every direction.
std::vector<std::string> const kLayouts = {
    "left|through",
    "through|right",
    "left|right",
    "left|through|right",
    "left;through|through;right",
    "left;through;right",
    "left|left|through|through|right",
    "left|through|through|through;right",
    "left||",
    "||right",
    "left||right",
    "|||slight_right",
    "slight_left|||",
    "||||slight_right|slight_right",
    "slight_left|slight_right",
    "slight_left|slight_left|slight_right|slight_right",
    "through|through|slight_right",
    "through|through|through;slight_right|slight_right",
    "slight_left|slight_left;through|through",
    "through|through;right|right",
    "through|through|merge_to_left",
    "merge_to_right|through|through",
    "||merge_to_left",
    "merge_to_right||",
    "reverse|left|through|right",
    "reverse;left|through|right",
    "reverse|through|through",
    "reverse",
    "sharp_left|left|slight_left|through|slight_right|right|sharp_right",
    "sharp_left|through",
    "through|sharp_right",
    "left;right",
    "||",
    "through|through|through",
    "left|left;through|through|through|through|through|through|through|through;right|right|right",
};

CarDirection Mirror(CarDirection direction)
{
  switch (direction)
  {
  case CarDirection::TurnLeft: return CarDirection::TurnRight;
  case CarDirection::TurnRight: return CarDirection::TurnLeft;
  case CarDirection::TurnSlightLeft: return CarDirection::TurnSlightRight;
  case CarDirection::TurnSlightRight: return CarDirection::TurnSlightLeft;
  case CarDirection::TurnSharpLeft: return CarDirection::TurnSharpRight;
  case CarDirection::TurnSharpRight: return CarDirection::TurnSharpLeft;
  case CarDirection::UTurnLeft: return CarDirection::UTurnRight;
  case CarDirection::UTurnRight: return CarDirection::UTurnLeft;
  case CarDirection::ExitHighwayToLeft: return CarDirection::ExitHighwayToRight;
  case CarDirection::ExitHighwayToRight: return CarDirection::ExitHighwayToLeft;
  default: return direction;
  }
}

LaneWay Mirror(LaneWay way)
{
  // LaneWay values go from the left U-turn to the right one.
  return way == LaneWay::None ? way : static_cast<LaneWay>(static_cast<int>(LaneWay::Count) - static_cast<int>(way));
}

LanesInfo Mirror(LanesInfo lanes)
{
  for (auto & lane : lanes)
  {
    LaneWays mirrored;
    for (auto const way : lane.laneWays.GetActiveLaneWays())
      mirrored.Add(Mirror(way));
    lane = {mirrored, Mirror(lane.recommendedWay), lane.isPreferred};
  }
  std::ranges::reverse(lanes);
  return lanes;
}

std::string MirrorTag(std::string_view tag)
{
  std::vector<std::string> lanes;
  for (auto const lane : tag | std::views::split('|'))
  {
    std::string mirrored(lane.begin(), lane.end());
    std::string result;
    for (size_t i = 0; i < mirrored.size();)
      if (mirrored.compare(i, 4, "left") == 0)
        result += "right", i += 4;
      else if (mirrored.compare(i, 5, "right") == 0)
        result += "left", i += 5;
      else
        result += mirrored[i++];
    lanes.push_back(std::move(result));
  }
  std::string result;
  for (auto const & lane : lanes | std::views::reverse)
    result += lane + '|';
  result.pop_back();
  return result;
}
}  // namespace

UNIT_TEST(TestSetRecommendedLaneWays_Smoke)
{
  using impl::SetRecommendedLaneWays;

  struct CarDirectionToLaneWayMapping
  {
    CarDirection carDirection;
    LaneWay laneWay;
    bool shouldBeRecommended;
  };
  std::vector<CarDirectionToLaneWayMapping> const testData = {
      {CarDirection::GoStraight, LaneWay::Through, true},
      {CarDirection::TurnRight, LaneWay::Right, true},
      {CarDirection::TurnSharpRight, LaneWay::SharpRight, true},
      {CarDirection::TurnSlightRight, LaneWay::SlightRight, true},
      {CarDirection::TurnLeft, LaneWay::Left, true},
      {CarDirection::TurnSharpLeft, LaneWay::SharpLeft, true},
      {CarDirection::TurnSlightLeft, LaneWay::SlightLeft, true},
      {CarDirection::UTurnLeft, LaneWay::ReverseLeft, true},
      {CarDirection::UTurnRight, LaneWay::ReverseRight, true},
      {CarDirection::ExitHighwayToLeft, LaneWay::SlightLeft, true},
      {CarDirection::ExitHighwayToRight, LaneWay::SlightRight, true},
      // We do not recommend any lane way for these directions
      {CarDirection::None, LaneWay::None, false},
      {CarDirection::EnterRoundAbout, LaneWay::None, false},
      {CarDirection::LeaveRoundAbout, LaneWay::None, false},
      {CarDirection::StayOnRoundAbout, LaneWay::None, false},
      {CarDirection::StartAtEndOfStreet, LaneWay::None, false},
      {CarDirection::ReachedYourDestination, LaneWay::None, false},
  };
  TEST_EQUAL(testData.size(), static_cast<size_t>(CarDirection::Count), ("Not all CarDirection values are covered."));
  for (auto const & [carDirection, laneWay, shouldBeRecommended] : testData)
  {
    LanesInfo lanesInfo = {{{laneWay}}};
    bool const isRecommended = SetRecommendedLaneWays(carDirection, lanesInfo);
    TEST_EQUAL(isRecommended, shouldBeRecommended,
               ("CarDirection:", DebugPrint(carDirection), "LaneWay:", DebugPrint(laneWay)));
    TEST_EQUAL(lanesInfo[0].recommendedWay, shouldBeRecommended ? laneWay : LaneWay::None, ());
  }
}

UNIT_TEST(TestSetRecommendedLaneWays)
{
  {
    LanesInfo lanesInfo = {
        {{LaneWay::ReverseLeft, LaneWay::Left, LaneWay::Through}},
        {{LaneWay::Through}},
        {{LaneWay::Through}},
        {{LaneWay::Through, LaneWay::Right}},
        {{LaneWay::Right}},
    };
    TEST(impl::SetRecommendedLaneWays(CarDirection::GoStraight, lanesInfo), ());
    TEST_EQUAL(lanesInfo[0].recommendedWay, LaneWay::Through, ());
    TEST_EQUAL(lanesInfo[1].recommendedWay, LaneWay::Through, ());
    TEST_EQUAL(lanesInfo[2].recommendedWay, LaneWay::Through, ());
    TEST_EQUAL(lanesInfo[3].recommendedWay, LaneWay::Through, ());
    TEST_EQUAL(lanesInfo[4].recommendedWay, LaneWay::None, ());
  }
  {
    LanesInfo lanesInfo = {
        {{LaneWay::ReverseLeft, LaneWay::Left}},
        {{LaneWay::Right}},
    };
    TEST(!impl::SetRecommendedLaneWays(CarDirection::GoStraight, lanesInfo), ());
    TEST_EQUAL(lanesInfo[0].recommendedWay, LaneWay::None, ());
    TEST_EQUAL(lanesInfo[1].recommendedWay, LaneWay::None, ());
  }
  {
    LanesInfo lanesInfo = {
        {{LaneWay::ReverseLeft, LaneWay::ReverseRight}},
    };
    TEST(impl::SetRecommendedLaneWays(CarDirection::UTurnLeft, lanesInfo), ());
    TEST_EQUAL(lanesInfo[0].recommendedWay, LaneWay::ReverseLeft, ());
    TEST_EQUAL(lanesInfo[0].laneWays.Contains(LaneWay::ReverseRight), false, ());
  }
}

UNIT_TEST(SetRecommendedLaneWaysApproximately_Smoke)
{
  {
    struct CarDirectionToLaneWaysApproximateMapping
    {
      CarDirection carDirection;
      std::vector<LaneWay> laneWay;
    };
    std::vector<CarDirectionToLaneWaysApproximateMapping> const testData = {
        {CarDirection::UTurnLeft, {LaneWay::SharpLeft, LaneWay::Left}},
        {CarDirection::TurnSharpLeft, {LaneWay::Left}},
        {CarDirection::TurnLeft, {LaneWay::SlightLeft, LaneWay::SharpLeft}},
        {CarDirection::TurnSlightLeft, {LaneWay::Left}},
        {CarDirection::ExitHighwayToLeft, {LaneWay::Left}},
        {CarDirection::GoStraight, {LaneWay::SlightRight, LaneWay::SlightLeft}},
        {CarDirection::ExitHighwayToRight, {LaneWay::Right}},
        {CarDirection::TurnSlightRight, {LaneWay::Right}},
        {CarDirection::TurnRight, {LaneWay::SlightRight, LaneWay::SharpRight}},
        {CarDirection::TurnSharpRight, {LaneWay::Right}},
        {CarDirection::UTurnRight, {LaneWay::SharpRight, LaneWay::Right}},
    };
    for (auto const & [carDirection, laneWays] : testData)
    {
      for (auto const & laneWay : laneWays)
      {
        LanesInfo lanesInfo = {{{laneWay}}};
        bool const isRecommended = impl::SetRecommendedLaneWaysApproximately(carDirection, lanesInfo);
        TEST(isRecommended, ("CarDirection:", DebugPrint(carDirection), "LaneWay:", DebugPrint(laneWay)));
        // A U-turn is shown as a U-turn even if it is made from a turning lane.
        auto const expected = carDirection == CarDirection::UTurnLeft  ? LaneWay::ReverseLeft
                            : carDirection == CarDirection::UTurnRight ? LaneWay::ReverseRight
                                                                       : laneWay;
        TEST_EQUAL(lanesInfo[0].recommendedWay, expected, ());
        TEST(lanesInfo[0].laneWays.Contains(expected), ());
      }
    }
  }

  {
    // Those directions do not have any recommended lane ways.
    std::vector const carDirections = {CarDirection::None,
                                       CarDirection::EnterRoundAbout,
                                       CarDirection::LeaveRoundAbout,
                                       CarDirection::StayOnRoundAbout,
                                       CarDirection::StartAtEndOfStreet,
                                       CarDirection::ReachedYourDestination};
    for (auto const & carDirection : carDirections)
    {
      LanesInfo lanesInfo = {{{LaneWay::Through}}};
      TEST(!impl::SetRecommendedLaneWaysApproximately(carDirection, lanesInfo), ());
      TEST_EQUAL(lanesInfo[0].recommendedWay, LaneWay::None, ());
    }
  }
}

UNIT_TEST(SetRecommendedLaneWaysApproximately)
{
  {
    LanesInfo lanesInfo = {
        {{LaneWay::ReverseLeft, LaneWay::Left, LaneWay::SlightLeft}},
        {{LaneWay::SlightRight, LaneWay::Right}},
        {{LaneWay::Right}},
    };
    TEST(impl::SetRecommendedLaneWaysApproximately(CarDirection::GoStraight, lanesInfo), ());
    TEST_EQUAL(lanesInfo[0].recommendedWay, LaneWay::SlightLeft, ());
    TEST_EQUAL(lanesInfo[1].recommendedWay, LaneWay::SlightRight, ());
    TEST_EQUAL(lanesInfo[2].recommendedWay, LaneWay::None, ());
  }
  {
    LanesInfo lanesInfo = {
        {{LaneWay::ReverseLeft, LaneWay::Left}},
        {{LaneWay::Right}},
    };
    TEST(!impl::SetRecommendedLaneWaysApproximately(CarDirection::GoStraight, lanesInfo), ());
    TEST_EQUAL(lanesInfo[0].recommendedWay, LaneWay::None, ());
    TEST_EQUAL(lanesInfo[1].recommendedWay, LaneWay::None, ());
  }
  {
    LanesInfo lanesInfo = {
        {{LaneWay::SharpLeft, LaneWay::SlightLeft}},
    };
    TEST(impl::SetRecommendedLaneWaysApproximately(CarDirection::TurnLeft, lanesInfo), ());
    TEST_EQUAL(lanesInfo[0].recommendedWay, LaneWay::SlightLeft, ());
  }
}

UNIT_TEST(SetUnrestrictedLaneAsRecommended)
{
  LanesInfo const testData = {{{LaneWay::ReverseLeft}}, {{LaneWay::None}}, {{LaneWay::None}}, {{LaneWay::Right}}};
  {
    LanesInfo lanesInfo = testData;
    TEST(impl::SetUnrestrictedLaneAsRecommended(CarDirection::TurnLeft, lanesInfo), ());
    TEST_EQUAL(lanesInfo[0].recommendedWay, LaneWay::None, ());
    TEST_EQUAL(lanesInfo[1].recommendedWay, LaneWay::Left, ());
    TEST_EQUAL(lanesInfo[2].recommendedWay, LaneWay::None, ());
    TEST_EQUAL(lanesInfo[3].recommendedWay, LaneWay::None, ());
  }
  {
    LanesInfo lanesInfo = testData;
    TEST(impl::SetUnrestrictedLaneAsRecommended(CarDirection::TurnRight, lanesInfo), ());
    TEST_EQUAL(lanesInfo[0].recommendedWay, LaneWay::None, ());
    TEST_EQUAL(lanesInfo[1].recommendedWay, LaneWay::None, ());
    TEST_EQUAL(lanesInfo[2].recommendedWay, LaneWay::Right, ());
    TEST_EQUAL(lanesInfo[3].recommendedWay, LaneWay::None, ());
  }
  {
    LanesInfo lanesInfo = {};
    TEST(!impl::SetUnrestrictedLaneAsRecommended(CarDirection::TurnRight, lanesInfo), ());
  }
  {
    LanesInfo lanesInfo = {{{LaneWay::Right}}};
    TEST(!impl::SetUnrestrictedLaneAsRecommended(CarDirection::TurnRight, lanesInfo), ());
    TEST_EQUAL(lanesInfo[0].recommendedWay, LaneWay::None, ());
  }
}

UNIT_TEST(SetContinuingLanesAsRecommended)
{
  auto const getRecommended = [](CarDirection direction, LanesInfo lanesInfo)
  {
    std::vector<LaneWay> result;
    if (impl::SetContinuingLanesAsRecommended(direction, lanesInfo))
      for (auto const & lane : lanesInfo)
        result.push_back(lane.recommendedWay);
    return result;
  };
  using Ways = std::vector<LaneWay>;
  auto constexpr none = LaneWay::None;
  auto constexpr through = LaneWay::Through;

  // turn:lanes="|||slight_right", https://github.com/organicmaps/organicmaps/issues/5438
  LanesInfo const rightExit = {{{none}}, {{none}}, {{none}}, {{LaneWay::SlightRight}}};
  TEST_EQUAL(getRecommended(CarDirection::GoStraight, rightExit), Ways({through, through, through, none}), ());
  TEST_EQUAL(getRecommended(CarDirection::TurnSlightLeft, rightExit), Ways({through, through, through, none}), ());
  TEST_EQUAL(getRecommended(CarDirection::TurnSlightRight, rightExit), Ways(), ());
  TEST_EQUAL(getRecommended(CarDirection::TurnLeft, rightExit), Ways(), ());
  TEST_EQUAL(getRecommended(CarDirection::ExitHighwayToLeft, rightExit), Ways(), ());

  LanesInfo const leftExit = {{{LaneWay::Left}}, {{none}}};
  TEST_EQUAL(getRecommended(CarDirection::GoStraight, leftExit), Ways({none, through}), ());
  TEST_EQUAL(getRecommended(CarDirection::TurnSlightRight, leftExit), Ways({none, through}), ());
  TEST_EQUAL(getRecommended(CarDirection::TurnSlightLeft, leftExit), Ways(), ());

  LanesInfo const tagged = {{{through}}, {{LaneWay::SlightRight}}};
  TEST_EQUAL(getRecommended(CarDirection::TurnSlightLeft, tagged), Ways({through, none}), ());

  // Both sides are marked, so a slight turn may leave the road.
  LanesInfo const bothExits = {{{LaneWay::Left}}, {{none}}, {{LaneWay::Right}}};
  TEST_EQUAL(getRecommended(CarDirection::GoStraight, bothExits), Ways({none, through, none}), ());
  TEST_EQUAL(getRecommended(CarDirection::TurnSlightLeft, bothExits), Ways(), ());

  // A merging lane ends, but it is not an exit.
  LanesInfo const merging = {{{none}}, {{none}}, {{LaneWay::MergeToLeft}}};
  TEST_EQUAL(getRecommended(CarDirection::GoStraight, merging), Ways({through, through, none}), ());
  TEST_EQUAL(getRecommended(CarDirection::TurnSlightRight, merging), Ways(), ());

  // No marked lanes, nothing to recommend.
  TEST_EQUAL(getRecommended(CarDirection::GoStraight, {{{none}}, {{none}}}), Ways(), ());
}

UNIT_TEST(SelectRecommendedLanes)
{
  std::vector<TurnItem> turns = {{1, CarDirection::GoStraight},
                                 {2, CarDirection::TurnLeft},
                                 {3, CarDirection::TurnRight},
                                 {4, CarDirection::GoStraight},
                                 {5, CarDirection::ReachedYourDestination}};
  turns[0].m_lanes.push_back({{LaneWay::Left, LaneWay::Through}});
  turns[0].m_lanes.push_back({{LaneWay::Right}});
  turns[1].m_lanes.push_back({{LaneWay::SlightLeft}});
  turns[1].m_lanes.push_back({{LaneWay::Through}});
  turns[1].m_lanes.push_back({{LaneWay::None}});
  turns[2].m_lanes.push_back({{LaneWay::Left, LaneWay::SharpLeft}});
  turns[2].m_lanes.push_back({{LaneWay::None}});
  turns[3].m_lanes.push_back({{LaneWay::None}});
  turns[3].m_lanes.push_back({{LaneWay::SlightRight}});
  std::vector<RouteSegment> routeSegments;
  RouteSegmentsFrom({}, {}, turns, {}, routeSegments);
  SelectRecommendedLanes(routeSegments);
  TEST_EQUAL(routeSegments[0].GetTurn().m_lanes[0].recommendedWay, LaneWay::Through, ());
  TEST_EQUAL(routeSegments[0].GetTurn().m_lanes[1].recommendedWay, LaneWay::None, ());
  TEST_EQUAL(routeSegments[1].GetTurn().m_lanes[0].recommendedWay, LaneWay::SlightLeft, ());
  TEST_EQUAL(routeSegments[1].GetTurn().m_lanes[1].recommendedWay, LaneWay::None, ());
  TEST_EQUAL(routeSegments[1].GetTurn().m_lanes[2].recommendedWay, LaneWay::None, ());
  TEST_EQUAL(routeSegments[2].GetTurn().m_lanes[0].recommendedWay, LaneWay::None, ());
  TEST_EQUAL(routeSegments[2].GetTurn().m_lanes[1].recommendedWay, LaneWay::Right, ());
  TEST_EQUAL(routeSegments[3].GetTurn().m_lanes[0].recommendedWay, LaneWay::Through, ());
  TEST_EQUAL(routeSegments[3].GetTurn().m_lanes[1].recommendedWay, LaneWay::None, ());
}

UNIT_TEST(SelectRecommendedLanes_OsmRoads)
{
  using enum CarDirection;
  CheckLanes({
      // https://www.openstreetmap.org/way/37828105, #11048
      {"through|through;right|right", TurnSlightRight, "-|Right|Right"},
      {"through|through;right|right", TurnRight, "-|Right|Right"},
      {"through|through;right|right", GoStraight, "Through|Through|-"},
      // https://www.openstreetmap.org/way/481379000, #7752
      {"through|slight_right", GoStraight, "Through|-"},
      {"through|slight_right", TurnSlightLeft, "Through|-"},
      {"through|slight_right", TurnSlightRight, "-|SlightRight"},
      {"through|slight_right", ExitHighwayToRight, "-|SlightRight"},
      // https://www.openstreetmap.org/way/448360324, #5438
      {"|||slight_right", GoStraight, "Through|Through|Through|-"},
      {"|||slight_right", TurnSlightLeft, "Through|Through|Through|-"},
      {"|||slight_right", ExitHighwayToRight, "-|-|-|SlightRight"},
      // https://www.openstreetmap.org/way/13006880, #7845
      {"slight_left|slight_left;slight_right|slight_right", TurnSlightLeft, "SlightLeft|SlightLeft|-"},
      {"slight_left|slight_left;slight_right|slight_right", TurnSlightRight, "-|SlightRight|SlightRight"},
      // https://www.openstreetmap.org/way/294265158, #7845
      {"through|through;slight_right|slight_right", GoStraight, "Through|Through|-"},
      {"through|through;slight_right|slight_right", TurnSlightRight, "-|SlightRight|SlightRight"},
  });
}

UNIT_TEST(SelectRecommendedLanes_Highways)
{
  using enum CarDirection;
  CheckLanes({
      // One exit lane.
      {"through|through|through|slight_right", ExitHighwayToRight, "-|-|-|SlightRight"},
      {"through|through|through|slight_right", GoStraight, "Through|Through|Through|-"},
      {"through|through|through|right", ExitHighwayToRight, "-|-|-|Right"},
      // An exit with an optional lane.
      {"through|through|through;slight_right|slight_right", ExitHighwayToRight, "-|-|SlightRight|SlightRight"},
      {"through|through|through;slight_right|slight_right", GoStraight, "Through|Through|Through|-"},
      {"none|none|none;slight_right|slight_right", ExitHighwayToRight, "-|-|SlightRight|SlightRight"},
      // A two-lane exit from a wide freeway where only the exit is tagged.
      {"||||slight_right|slight_right", ExitHighwayToRight, "-|-|-|-|SlightRight|SlightRight"},
      {"||||slight_right|slight_right", GoStraight, "Through|Through|Through|Through|-|-"},
      {"||||slight_right|slight_right", TurnSlightLeft, "Through|Through|Through|Through|-|-"},
      // Exits to the left, e.g. on US freeways or in countries with left-hand traffic.
      {"slight_left|through|through", ExitHighwayToLeft, "SlightLeft|-|-"},
      {"slight_left|||", ExitHighwayToLeft, "SlightLeft|-|-|-"},
      {"slight_left|||", GoStraight, "-|Through|Through|Through"},
      {"slight_left|||", TurnSlightRight, "-|Through|Through|Through"},
      // Exits on both sides.
      {"slight_left||||slight_right", GoStraight, "-|Through|Through|Through|-"},
      {"slight_left||||slight_right", ExitHighwayToLeft, "SlightLeft|-|-|-|-"},
      {"slight_left||||slight_right", ExitHighwayToRight, "-|-|-|-|SlightRight"},
      // Freeway forks.
      {"slight_left|slight_left|slight_right|slight_right", TurnSlightLeft, "SlightLeft|SlightLeft|-|-"},
      {"slight_left|slight_left|slight_right|slight_right", TurnSlightRight, "-|-|SlightRight|SlightRight"},
      {"through|through|slight_right|slight_right", TurnSlightLeft, "Through|Through|-|-"},
      {"slight_left|slight_left|through|through", TurnSlightRight, "-|-|Through|Through"},
      // On-ramps, where the rightmost or leftmost lane ends.
      {"through|through|merge_to_left", GoStraight, "Through|Through|-"},
      {"||merge_to_left", GoStraight, "Through|Through|-"},
      {"merge_to_right||", GoStraight, "-|Through|Through"},
      {"|||merge_to_left|merge_to_left", GoStraight, "Through|Through|Through|-|-"},
      // Nothing is tagged before an exit.
      {"|||", ExitHighwayToRight, "-|-|-|SlightRight"},
      {"|||", ExitHighwayToLeft, "SlightLeft|-|-|-"},
      {"|||", GoStraight, ""},
  });
}

UNIT_TEST(SelectRecommendedLanes_Streets)
{
  using enum CarDirection;
  CheckLanes({
      {"left|through", TurnLeft, "Left|-"},
      {"left|through", GoStraight, "-|Through"},
      {"through|right", TurnRight, "-|Right"},
      {"left|through|right", TurnLeft, "Left|-|-"},
      {"left|through|right", GoStraight, "-|Through|-"},
      {"left|through|right", TurnRight, "-|-|Right"},
      {"left;through|through;right", TurnLeft, "Left|-"},
      {"left;through|through;right", GoStraight, "Through|Through"},
      {"left;through|through;right", TurnRight, "-|Right"},
      {"left|left|through|through|right", TurnLeft, "Left|Left|-|-|-"},
      {"left|left|through|through|right", GoStraight, "-|-|Through|Through|-"},
      {"left|left;through|through;right", TurnLeft, "Left|Left|-"},
      // T-junctions.
      {"left|right", TurnLeft, "Left|-"},
      {"left|right", TurnRight, "-|Right"},
      {"left|left;right|right", TurnLeft, "Left|Left|-"},
      {"left|left;right|right", TurnRight, "-|Right|Right"},
      // Only turn lanes are tagged.
      {"left||", TurnLeft, "Left|-|-"},
      {"left||", GoStraight, "-|Through|Through"},
      {"||right", TurnRight, "-|-|Right"},
      {"||right", GoStraight, "Through|Through|-"},
      {"left||right", GoStraight, "-|Through|-"},
      {"left||", TurnRight, "-|-|Right"},
      // One lane for everything.
      {"left;through;right", TurnLeft, "Left"},
      {"left;through;right", GoStraight, "Through"},
      {"left;through;right", TurnRight, "Right"},
      // The angle of the turn doesn't match the tag.
      {"left|through", TurnSharpLeft, "Left|-"},
      {"left|through", TurnSlightLeft, "Left|-"},
      {"slight_left|through", TurnLeft, "SlightLeft|-"},
      {"through|sharp_right", TurnRight, "-|SharpRight"},
      {"through|right", TurnSharpRight, "-|Right"},
      {"through|next_right", TurnRight, "-|Right"},
      // Complex junctions.
      {"sharp_left|left|slight_left|through|slight_right|right|sharp_right", TurnSharpLeft, "SharpLeft|-|-|-|-|-|-"},
      {"sharp_left|left|slight_left|through|slight_right|right|sharp_right", TurnLeft, "-|Left|-|-|-|-|-"},
      {"sharp_left|left|slight_left|through|slight_right|right|sharp_right", TurnSlightRight,
       "-|-|-|-|SlightRight|-|-"},
      {"left;slight_left|through;slight_right", TurnSlightRight, "-|SlightRight"},
      {"slide_left|slide_right|right", GoStraight, "Through|Through|-"},
  });
}

UNIT_TEST(SelectRecommendedLanes_UTurns)
{
  using enum CarDirection;
  CheckLanes({
      {"reverse|left|through", UTurnLeft, "ReverseLeft|-|-"},
      {"reverse;left|through|right", UTurnLeft, "ReverseLeft|-|-"},
      {"reverse;left|through|right", TurnLeft, "Left|-|-"},
      {"through|through|reverse", UTurnRight, "-|-|ReverseRight"},
      {"sharp_left|through", UTurnLeft, "ReverseLeft|-"},
      {"reverse|through|through", GoStraight, "-|Through|Through"},
      // U-turns are often not tagged, but are made from the turning lanes.
      {"left|through|right", UTurnLeft, "ReverseLeft|-|-"},
      {"left|left||||right", UTurnLeft, "ReverseLeft|ReverseLeft|-|-|-|-"},
      {"merge_to_right|||right", UTurnRight, "-|-|-|ReverseRight"},
      {"||", UTurnLeft, "ReverseLeft|-|-"},
      {"through|right", UTurnLeft, ""},
  });

  // Only the side of the recommended U-turn is kept.
  auto const left = SelectLanes("reverse|through", CarDirection::UTurnLeft);
  TEST_EQUAL(left[0].laneWays, LaneWays({LaneWay::ReverseLeft}), ());
  auto const right = SelectLanes("through|reverse", CarDirection::UTurnRight);
  TEST_EQUAL(right[1].laneWays, LaneWays({LaneWay::ReverseRight}), ());
}

UNIT_TEST(SelectRecommendedLanes_ConfusingTags)
{
  using enum CarDirection;
  CheckLanes({
      // No lane for the maneuver: better nothing than a wrong lane.
      {"left|through", TurnRight, ""},
      {"through|right", TurnLeft, ""},
      {"left|right", GoStraight, ""},
      {"through|through", ExitHighwayToRight, ""},
      {"through|through|merge_to_left", TurnLeft, ""},
      // Tags can't be parsed.
      {"", TurnLeft, ""},
      {"left|turn_right", TurnLeft, ""},
      {"left,through", TurnLeft, ""},
      {"yes", GoStraight, ""},
      // Untidy, but valid tags.
      {" Left | THROUGH ", TurnLeft, "Left|-"},
      {"left;left|through", TurnLeft, "Left|-"},
      {"none;left|none", TurnLeft, "Left|-"},
      {"left|", GoStraight, "-|Through"},
      {"|right", GoStraight, "Through|-"},
      // A merging lane is not an exit, so the side of the turn is still the best guess.
      {"||merge_to_left", TurnSlightRight, "-|SlightRight|-"},
      {"merge_to_right||", TurnSlightLeft, "-|SlightLeft|-"},
      // Lanes are not shown on roundabouts and at the route ends.
      {"left|through", EnterRoundAbout, ""},
      {"left|through", LeaveRoundAbout, ""},
      {"left|through", StayOnRoundAbout, ""},
      {"left|through", StartAtEndOfStreet, ""},
  });
}

// Only the turn to the other side is marked, but the route leaves the road, so it is not "go straight".
UNIT_TEST(SelectRecommendedLanes_UnmarkedRamps)
{
  using enum CarDirection;
  struct Case
  {
    std::string_view tag;
    CarDirection direction;
    std::string_view expected;
  };
  std::vector<Case> const cases = {
      {"left|none|none", TurnSlightRight, "-|-|SlightRight"},            // Old Court Road, 39.379381, -76.717384
      {"left|left|", TurnSlightRight, "-|-|SlightRight"},                // East Bush Lake Road, 44.854438, -93.363050
      {"left|none|none|none", TurnSlightRight, "-|-|-|SlightRight"},     // Penn Avenue South, 44.859361, -93.308856
      {"reverse;left|left|||", TurnSlightRight, "-|-|-|-|SlightRight"},  // West Craig Road, 36.239714, -115.232602
      {"||right", TurnSlightLeft, "SlightLeft|-|-"},                     // Belmore Road North, -33.943533, 151.053715
      {"left|through|through", TurnSlightRight, ""},
      {"through|through|right", TurnSlightLeft, ""},
  };
  for (auto const & [tag, direction, expected] : cases)
  {
    auto const turn = SelectTurn(tag, direction, true /* isLeavingRoad */);
    TEST_EQUAL(turn.m_turn, direction, (tag));
    TEST_EQUAL(GetRecommended(turn.m_lanes), expected, (tag));
    TEST_EQUAL(SelectTurn(tag, direction).m_turn, GoStraight, ("A bend of the road", tag));
  }
  // The flag doesn't matter if the lanes match the turn.
  TEST_EQUAL(GetRecommended(SelectTurn("|||slight_right", GoStraight, true).m_lanes), "Through|Through|Through|-", ());
  TEST_EQUAL(GetRecommended(SelectTurn("||slight_right", TurnSlightRight, true).m_lanes), "-|-|SlightRight", ());
}

UNIT_TEST(SelectRecommendedLanes_TurnMatchesLanes)
{
  using enum CarDirection;
  struct Case
  {
    std::string_view tag;
    CarDirection direction;
    CarDirection expected;
  };
  std::vector<Case> const cases = {
      // The road angle and the markings differ.
      {"left|left|through|through|right", TurnSlightLeft, TurnLeft},
      {"left|through", TurnSharpLeft, TurnLeft},
      {"slight_left|through", TurnLeft, TurnSlightLeft},
      {"through|through;right|right", TurnSlightRight, TurnRight},
      {"through|sharp_right", TurnRight, TurnSharpRight},
      {"through|slight_right", TurnSlightLeft, GoStraight},
      {"|||slight_right", TurnSlightLeft, GoStraight},
      {"slight_left|right", GoStraight, TurnSlightLeft},
      // They are the same.
      {"left|through|right", TurnLeft, TurnLeft},
      {"left|through|right", GoStraight, GoStraight},
      {"through|slight_right", TurnSlightRight, TurnSlightRight},
      // Recommended lanes are marked differently.
      {"slight_left|slight_right", GoStraight, GoStraight},
      {"slight_left|sharp_left|through", TurnLeft, TurnLeft},
      // Nothing is marked.
      {"||", TurnSlightLeft, TurnSlightLeft},
      {"", TurnSlightLeft, TurnSlightLeft},
      {"through|through", TurnRight, TurnRight},
      // Exits and U-turns are kept.
      {"through|right", ExitHighwayToRight, ExitHighwayToRight},
      {"left|through", ExitHighwayToLeft, ExitHighwayToLeft},
      {"left|through", UTurnLeft, UTurnLeft},
      {"left|through", EnterRoundAbout, EnterRoundAbout},
  };
  for (auto const & [tag, direction, expected] : cases)
    TEST_EQUAL(SelectTurn(tag, direction).m_turn, expected, (tag, direction));

  // The turn and its lanes never show different directions.
  std::vector<std::pair<CarDirection, LaneWay>> const same = {
      {GoStraight, LaneWay::Through},       {TurnLeft, LaneWay::Left},   {TurnSlightLeft, LaneWay::SlightLeft},
      {TurnSharpLeft, LaneWay::SharpLeft},  {TurnRight, LaneWay::Right}, {TurnSlightRight, LaneWay::SlightRight},
      {TurnSharpRight, LaneWay::SharpRight}};
  for (auto const & tag : kLayouts)
  {
    for (auto const & [direction, unused] : same)
    {
      auto const turn = SelectTurn(tag, direction);
      std::vector<LaneWay> ways;
      for (auto const & lane : turn.m_lanes)
        if (lane.recommendedWay != LaneWay::None && std::ranges::count(ways, lane.recommendedWay) == 0)
          ways.push_back(lane.recommendedWay);
      if (ways.size() != 1)
        continue;
      auto const it = std::ranges::find(same, turn.m_turn, &std::pair<CarDirection, LaneWay>::first);
      TEST(it != same.end(), (tag, direction));
      TEST_EQUAL(it->second, ways[0], (tag, direction));
    }
  }
}

UNIT_TEST(SetPreferredLane)
{
  auto const getPreferred = [](std::string_view tag, CarDirection direction, bool isLeft)
  {
    auto lanes = ParseLanes(tag);
    impl::SetRecommendedLaneWays(direction, lanes);
    impl::SetPreferredLane(isLeft, lanes);
    std::string result;
    for (auto const & lane : lanes)
      result += lane.isPreferred ? '+' : '-';
    return result;
  };
  TEST_EQUAL(getPreferred("through|right|right", CarDirection::TurnRight, false), "--+", ());
  TEST_EQUAL(getPreferred("through|right|right", CarDirection::TurnRight, true), "-+-", ());
  TEST_EQUAL(getPreferred("left|left|left|through", CarDirection::TurnLeft, false), "--+-", ());
  TEST_EQUAL(getPreferred("through|through", CarDirection::TurnLeft, true), "--", ());
}

UNIT_TEST(SelectRecommendedLanes_CloseTurns)
{
  struct Turn
  {
    CarDirection direction;
    std::string_view tag;
    /// From the previous turn.
    double distanceM = 0;
  };
  // "+" is a preferred lane, "o" is another recommended lane. Only the first turn is returned.
  auto const getLanes = [](std::vector<Turn> const & route)
  {
    std::vector<TurnItem> turns;
    std::vector<m2::PointD> path = {{0, 0}, {0, 0}};
    for (size_t i = 0; i < route.size(); ++i)
    {
      turns.emplace_back(static_cast<uint32_t>(i + 1), route[i].direction);
      turns.back().m_lanes = ParseLanes(route[i].tag);
      if (i > 0)
        path.push_back(mercator::GetSmPoint(path.back(), route[i].distanceM, 0));
    }
    std::vector<RouteSegment> segments;
    RouteSegmentsFrom({}, path, turns, {}, segments);
    SelectRecommendedLanes(segments);
    std::string result;
    for (auto const & lane : segments[0].GetTurn().m_lanes)
      result += lane.isPreferred ? '+' : lane.recommendedWay == LaneWay::None ? '-' : 'o';
    return result;
  };
  using enum CarDirection;

  // Two lanes turn right, then right again: keep to the right.
  TEST_EQUAL(getLanes({{TurnRight, "through|right|right"}, {TurnRight, "", 100}}), "-o+", ());
  // Right, then left: keep to the left one of the right-turn lanes.
  TEST_EQUAL(getLanes({{TurnRight, "through|right|right"}, {TurnLeft, "", 100}}), "-+o", ());
  TEST_EQUAL(getLanes({{TurnLeft, "left|left|through"}, {TurnLeft, "", 100}}), "+o-", ());
  TEST_EQUAL(getLanes({{TurnLeft, "left|left|through"}, {TurnRight, "", 100}}), "o+-", ());
  TEST_EQUAL(getLanes({{TurnLeft, "left|left|left|through"}, {TurnRight, "", 100}}), "oo+-", ());

  // The next turn is far enough to change lanes.
  TEST_EQUAL(getLanes({{TurnRight, "through|right|right"}, {TurnRight, "", 390}}), "-o+", ());
  TEST_EQUAL(getLanes({{TurnRight, "through|right|right"}, {TurnRight, "", 410}}), "-oo", ());
  TEST_EQUAL(getLanes({{TurnRight, "through|right|right"}, {TurnRight, "", 5000}}), "-oo", ());

  // A freeway exit with an immediate turn, and a ramp to the freeway after a turn.
  TEST_EQUAL(getLanes({{ExitHighwayToRight, "|||slight_right|slight_right"}, {TurnRight, "", 250}}), "---o+", ());
  TEST_EQUAL(getLanes({{ExitHighwayToRight, "||through;slight_right|slight_right"}, {TurnLeft, "left||right", 250}}),
             "--+o", ());
  TEST_EQUAL(getLanes({{TurnLeft, "left|left|through"}, {ExitHighwayToRight, "", 150}}), "o+-", ());
  TEST_EQUAL(getLanes({{GoStraight, "left|through|through|through"}, {ExitHighwayToRight, "", 300}}), "-oo+", ());
  TEST_EQUAL(getLanes({{GoStraight, "left|through|through|through"}, {TurnLeft, "left||", 300}}), "-+oo", ());

  // The next turn has several lanes too, so any lane is good. There is never more than one preferred lane.
  TEST_EQUAL(getLanes({{TurnRight, "through|right|right"}, {TurnRight, "through|right|right", 100}}), "-oo", ());
  TEST_EQUAL(getLanes({{TurnRight, "right|right|right"}, {TurnRight, "through|right|right", 100}}), "ooo", ());
  TEST_EQUAL(getLanes({{TurnRight, "right|right|right"}, {TurnLeft, "left|left|through", 100}}), "ooo", ());

  // Only one lane is recommended, there is no choice.
  TEST_EQUAL(getLanes({{TurnRight, "through|through|right"}, {TurnLeft, "", 50}}), "--o", ());

  // Look past the places where the route just follows the road.
  TEST_EQUAL(getLanes({{TurnRight, "right|right"}, {GoStraight, "", 100}, {TurnRight, "", 100}}), "o+", ());
  TEST_EQUAL(getLanes({{TurnRight, "right|right"}, {GoStraight, "", 300}, {TurnRight, "", 300}}), "oo", ());
  TEST_EQUAL(getLanes({{TurnRight, "right|right"}, {TurnSlightLeft, "||right", 100}, {TurnRight, "", 100}}), "o+", ());
  // Only the closest turn matters.
  TEST_EQUAL(getLanes({{TurnRight, "right|right"}, {TurnLeft, "", 100}, {TurnRight, "", 100}}), "+o", ());

  // The side is unknown.
  TEST_EQUAL(getLanes({{TurnRight, "right|right"}, {EnterRoundAbout, "", 100}, {TurnRight, "", 50}}), "oo", ());
  TEST_EQUAL(getLanes({{TurnRight, "right|right"}, {ReachedYourDestination, "", 50}}), "oo", ());

  // U-turns are made from the outermost lane.
  TEST_EQUAL(getLanes({{UTurnLeft, "left|left|through"}, {TurnRight, "", 100}}), "+o-", ());
  TEST_EQUAL(getLanes({{UTurnRight, "through|right|right"}, {TurnLeft, "", 3000}}), "-o+", ());
}

UNIT_TEST(SelectRecommendedLanes_WideRoads)
{
  std::string tag = "left";
  std::string expected = "-";
  for (size_t i = 0; i < 20; ++i)
  {
    tag += "|through";
    expected += "|Through";
  }
  TEST_EQUAL(GetRecommended(tag + "|right", CarDirection::GoStraight), expected + "|-", ());
}

UNIT_TEST(SelectRecommendedLanes_Invariants)
{
  for (auto const & tag : kLayouts)
  {
    for (size_t i = 0; i < static_cast<size_t>(CarDirection::Count); ++i)
    {
      auto const direction = static_cast<CarDirection>(i);
      if (direction == CarDirection::None)
        continue;

      auto const tagged = ParseLanes(tag);
      auto const lanes = SelectLanes(tag, direction);
      if (lanes.empty())
        continue;

      // Lanes are kept only if there is something to recommend, and are never added or removed.
      TEST_EQUAL(lanes.size(), tagged.size(), (tag, direction));
      TEST(std::ranges::none_of(lanes, [](auto const & lane) { return lane.isPreferred; }) ||
               std::ranges::count_if(lanes, [](auto const & lane) { return lane.isPreferred; }) == 1,
           (tag, direction));
      TEST(std::ranges::any_of(lanes, [](auto const & lane) { return lane.recommendedWay != LaneWay::None; }),
           (tag, direction));
      for (size_t j = 0; j < lanes.size(); ++j)
      {
        auto const way = lanes[j].recommendedWay;
        // Never recommend a way which is forbidden by the tag, but U-turns are often not tagged.
        bool const isUTurn = direction == CarDirection::UTurnLeft || direction == CarDirection::UTurnRight;
        TEST(isUTurn || way == LaneWay::None || tagged[j].laneWays.Contains(way) || tagged[j].laneWays.IsUnrestricted(),
             (tag, direction, j));
        // Never recommend a lane to the opposite side.
        if (IsTurnMadeFromLeft(direction))
          TEST(way <= LaneWay::Through, (tag, direction, j));
        if (IsTurnMadeFromRight(direction))
          TEST(way == LaneWay::None || way >= LaneWay::Through, (tag, direction, j));
      }
    }
  }
}

UNIT_TEST(SelectRecommendedLanes_LeftAndRightAreSymmetric)
{
  for (auto const & tag : kLayouts)
  {
    for (size_t i = 0; i < static_cast<size_t>(CarDirection::Count); ++i)
    {
      auto const direction = static_cast<CarDirection>(i);
      TEST_EQUAL(Mirror(SelectLanes(tag, direction)), SelectLanes(MirrorTag(tag), Mirror(direction)), (tag, direction));
    }
  }
}
}  // namespace routing::turns::lanes::test
