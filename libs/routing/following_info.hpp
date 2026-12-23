#pragma once

#include "platform/distance.hpp"

#include "indexer/road_shields_parser.hpp"

#include "routing/lanes/lane_info.hpp"
#include "routing/turns.hpp"

#include <string>
#include <vector>

namespace routing
{
class FollowingInfo
{
public:
  struct RoadShieldInfo
  {
    /// An array of road shields for the target street
    ftypes::RoadShieldsSetT m_targetRoadShields;
    /// Position of the road shields in the street name string. [Inclusive, Exclusive)
    std::pair<uint16_t, uint16_t> m_targetRoadShieldsPosition;
    /// An array of junction info shields for the target street
    ftypes::RoadShieldsSetT m_junctionInfo;
    /// Position of the junction info in the street name string. [Inclusive, Exclusive)
    std::pair<uint16_t, uint16_t> m_junctionInfoPosition;
  };

  FollowingInfo()
    : m_turn(turns::CarDirection::None)
    , m_nextTurn(turns::CarDirection::None)
    , m_exitNum(0)
    , m_time(0)
    , m_completionPercent(0)
    , m_pedestrianTurn(turns::PedestrianDirection::None)
  {}

  bool IsValid() const { return m_distToTarget.IsValid(); }

  /// @name Formatted covered distance.
  platform::Distance m_distToTarget;
  // Unrounded values let platforms reformat a cached snapshot after a units change.
  double m_distToTargetMeters = -1.0;

  /// @name Formatted distance to the next turn.
  //@{
  platform::Distance m_distToTurn;
  double m_distToTurnMeters = -1.0;
  turns::CarDirection m_turn;
  /// Turn after m_turn. Returns NoTurn if there is no turns after.
  turns::CarDirection m_nextTurn;
  uint32_t m_exitNum;
  //@}
  // Remaining time in whole seconds, not rounded for display.
  int m_time;
  /// Contains lane information on the edge before the turn.
  turns::lanes::LanesInfo m_lanes;
  // m_turnNotifications contains information about the next turn notifications.
  // If there is nothing to pronounce m_turnNotifications is empty.
  // If there is something to pronounce the size of m_turnNotifications may be one or even more
  // depends on the number of notifications to prononce.
  std::vector<std::string> m_turnNotifications;
  // Current street name. May be empty.
  std::string m_currentStreetName;
  // Road shields for the current street.
  RoadShieldInfo m_currentStreetShields;
  // The next street name. May be empty.
  std::string m_nextStreetName;
  // Road shields for the next street.
  RoadShieldInfo m_nextStreetShields;
  // The next next street name. May be empty.
  std::string m_nextNextStreetName;
  // Road shields for the next next street.
  RoadShieldInfo m_nextNextStreetShields;

  // Percentage of the route completion.
  double m_completionPercent;

  /// @name Pedestrian direction information
  //@{
  turns::PedestrianDirection m_pedestrianTurn;
  //@}

  // Current speed limit in meters per second.
  // If no info about speed limit then m_speedLimitMps < 0.
  double m_speedLimitMps = -1.0;
  // RoutingManager adds measured speed to snapshots. Negative means speed is unavailable.
  double m_currentSpeedMps = -1.0;
  // RoutingManager supplies the current camera state for both polling and measurements.
  bool m_isSpeedCamLimitExceeded = false;
  // Only a published measurement may consume and carry a warning event.
  bool m_shouldPlayWarningSignal = false;
};
}  // namespace routing
