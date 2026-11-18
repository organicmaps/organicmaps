#pragma once

#include <cstdint>
#include <limits>
#include <string>

namespace search::v2
{

// IDs are zero-based within their own POI, street or place partition.
// Generic postings and mappings select that partition separately.
using FeatureID = uint32_t;
FeatureID constexpr const kInvalidFeatureID = std::numeric_limits<FeatureID>::max();

using StreetID = uint32_t;
StreetID constexpr const kInvalidStreetID = std::numeric_limits<StreetID>::max();

using PoiID = uint32_t;
PoiID constexpr const kInvalidPoiID = std::numeric_limits<PoiID>::max();

using PlaceID = uint32_t;
PlaceID constexpr const kInvalidPlaceID = std::numeric_limits<PlaceID>::max();

using RegionID = uint32_t;
RegionID constexpr const kInvalidRegionID = std::numeric_limits<RegionID>::max();

// What a query token is taken for.
enum class PredicateT : uint8_t
{
  STATE = 0,
  PLACE,
  POSTCODE,
  STREET,
  POI,
  CATEGORY,
  HOUSE,
  UNKNOWN,
  COUNT
};

inline std::string DebugPrint(PredicateT predicate)
{
  return std::to_string(static_cast<int>(predicate));
}

}  // namespace search::v2
