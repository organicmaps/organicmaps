#include "map/speed_limit_signs.hpp"

#include "routing_common/maxspeed_conversion.hpp"

#include "base/string_utils.hpp"

#include <optional>

namespace speed_limit_signs
{
std::vector<SpeedLimitChange> CollectSpeedLimitChanges(std::span<routing::RouteSegment const> segments, time_t time,
                                                       measurement_utils::Units units)
{
  std::vector<SpeedLimitChange> changes;
  std::optional<double> prevSpeed;

  for (size_t i = 0; i < segments.size(); ++i)
  {
    auto const & seg = segments[i];
    auto const speedLimit = seg.GetSpeedLimit(time);

    bool const isNumeric = speedLimit.IsNumeric();
    bool const isNone = speedLimit.GetSpeed() == routing::kNoneMaxSpeed;

    if (isNumeric || isNone)
    {
      double const curSpeed = isNumeric ? speedLimit.GetSpeedKmPH() : 0.0;
      std::string curTitle;
      if (isNumeric)
      {
        double speed = curSpeed;
        if (units == measurement_utils::Units::Imperial)
          speed = measurement_utils::KmphToMiph(curSpeed);
        curTitle = strings::to_string(static_cast<int>(speed + 0.5));
      }
      else
      {
        // End of all restrictions
        curTitle = "—";
      }

      if (prevSpeed.has_value() && curSpeed != *prevSpeed)
      {
        // Place the sign at the beginning of the segment with the new limit (end of previous segment).
        m2::PointD const & point = segments[i - 1].GetJunction().GetPoint();
        changes.push_back({point, curTitle});
      }
      prevSpeed = curSpeed;
    }
  }
  return changes;
}
}  // namespace speed_limit_signs
