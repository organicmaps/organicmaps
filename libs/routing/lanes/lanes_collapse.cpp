#include "routing/lanes/lanes_collapse.hpp"

#include <algorithm>
#include <sstream>
#include <utility>

namespace routing::turns::lanes
{
namespace
{
bool IsNotRecommended(LaneInfo const & lane)
{
  return lane.recommendedWay == LaneWay::None;
}
}  // namespace

CollapsedLanes CollapseLanes(LanesInfo lanes)
{
  CollapsedLanes result;
  auto & out = result.lanes;

  if (lanes.size() <= kMaxLanesToDisplay)
  {
    out = std::move(lanes);
    return result;
  }

  out.reserve(lanes.size());
  for (auto & lane : lanes)
    if (!out.empty() && IsNotRecommended(out.back()) && IsNotRecommended(lane) && out.back().laneWays == lane.laneWays)
      ++out.back().similarLanesCount;
    else
      out.push_back(std::move(lane));

  // Non-recommended entries outside the recommended ones. The longer side is trimmed first, so the
  // recommended lanes keep their neighbours on both sides.
  size_t leftExtra = std::find_if_not(out.begin(), out.end(), IsNotRecommended) - out.begin();
  size_t rightExtra = std::find_if_not(out.rbegin(), out.rend(), IsNotRecommended) - out.rbegin();
  while (out.size() > kMaxLanesToDisplay)
  {
    if (leftExtra > 0 && leftExtra >= rightExtra)
    {
      out.erase(out.begin());
      --leftExtra;
      result.trimmedLeft = true;
    }
    else if (rightExtra > 0)
    {
      out.pop_back();
      --rightExtra;
      result.trimmedRight = true;
    }
    else
    {
      // Both edges are recommended: drop an interior non-recommended entry, without an edge flag,
      // and a recommended one only when nothing else is left.
      auto const it = std::find_if(out.begin() + 1, out.end() - 1, IsNotRecommended);
      if (it != out.end() - 1)
      {
        out.erase(it);
      }
      else
      {
        out.pop_back();
        result.trimmedRight = true;
      }
    }
  }

  return result;
}

std::string DebugPrint(CollapsedLanes const & collapsedLanes)
{
  std::stringstream out;
  out << "CollapsedLanes{" << DebugPrint(collapsedLanes.lanes) << ", trimmedLeft: " << collapsedLanes.trimmedLeft
      << ", trimmedRight: " << collapsedLanes.trimmedRight << "}";
  return out.str();
}
}  // namespace routing::turns::lanes
