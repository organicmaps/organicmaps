#include "tracking/archive.hpp"

#include "geometry/latlon.hpp"

namespace tracking::helpers
{
Limits GetLimits(bool isDelta)
{
  using ms::LatLon;
  if (isDelta)
  {
    double constexpr latRange = LatLon::kMaxLat - LatLon::kMinLat;
    double constexpr lonRange = LatLon::kMaxLon - LatLon::kMinLon;
    return {-latRange, latRange, -lonRange, lonRange};
  }
  return {LatLon::kMinLat, LatLon::kMaxLat, LatLon::kMinLon, LatLon::kMaxLon};
}
}  // namespace tracking::helpers
