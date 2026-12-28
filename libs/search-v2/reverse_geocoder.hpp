#pragma once

#include "search-v2/types.hpp"

#include "geometry/point2d.hpp"

#include "base/buffer_vector.hpp"

#include <string>

namespace search::v2
{
struct SearchContextFull;

/// The address of a point in a map: the nearest house of an address (its street, else its place for a street, which
/// is no administrative division), else the nearest street, with the places of the address like the ones of a result
/// of the search, @see SearchContextFull::GetParentPlaces.
struct NearestAddress
{
  /// The house or the interpolation line, kInvalidPoiID when there is no house around.
  PoiID m_house = kInvalidPoiID;
  /// The number of the house, the range "low:high" of a line, @see feature::HouseNumberMatchesInterpolation.
  std::string m_houseNumber;
  bool m_interpolated = false;
  /// The street of the house, or the nearest street when there is no house around.
  StreetID m_street = kInvalidStreetID;
  /// The places of the address from the nearest one. Without a house and a street: the boundaries around the point.
  buffer_vector<PlaceID, 8> m_places;
  /// The settlement of m_places which no link of the address names: the one around the point, @see
  /// GetSettlementAround. It goes after the parts of a city and the place which a house without a street has for the
  /// street, before the divisions.
  PlaceID m_aroundPlace = kInvalidPlaceID;
  /// The [lon, lat] of the house, or of the point of the line or the street nearest to the point, and the distance.
  m2::PointD m_point;
  double m_distanceM = -1;

  bool HasHouse() const { return m_house != kInvalidPoiID; }
};

/// @param[in] point  [lon, lat].
/// @param[in] radiusM  The distance of the houses and the streets.
NearestAddress GetNearestAddress(SearchContextFull const & ctx, m2::PointD const & point, double radiusM);

/// @return The settlement (a city, a town, a village) whose area holds the point like the area of a place nearby of
/// a query (@see BasePlaceSet::ForEachArea): its boundary, else the square of the radius of its population around
/// its point. Of several, the one which holds the point deepest by the distance relative to its radius: a village at
/// the point before the city around it, the city before a village 1 km away. kInvalidPlaceID without one.
/// @param[in] point  [lon, lat].
PlaceID GetSettlementAround(SearchContextFull const & ctx, m2::PointD const & point);
}  // namespace search::v2
