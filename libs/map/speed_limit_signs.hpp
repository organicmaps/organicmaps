#pragma once

#include "platform/measurement_utils.hpp"
#include "routing/route.hpp"

#include <ctime>
#include <span>
#include <string>
#include <vector>

namespace speed_limit_signs
{
struct SpeedLimitChange
{
  m2::PointD m_point;
  std::string m_title;
};

std::vector<SpeedLimitChange> CollectSpeedLimitChanges(std::span<routing::RouteSegment const> segments, time_t time,
                                                       measurement_utils::Units units);
}  // namespace speed_limit_signs
