#pragma once

#include "search-v2/types.hpp"

#include "geometry/point2d.hpp"

#include "base/buffer_vector.hpp"

#include <string>

namespace search::v2
{
struct SearchContextFull;

/// The address of a point in a map: the nearest house, else the nearest street, with the places of the address like
/// the ones of a result of the search, @see SearchContextFull::GetParentPlaces.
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
  /// The [lon, lat] of the house, or of the point of the line or the street nearest to the point, and the distance.
  m2::PointD m_point;
  double m_distanceM = -1;

  bool HasHouse() const { return m_house != kInvalidPoiID; }
};

/// @param[in] point  [lon, lat].
/// @param[in] radiusM  The distance of the houses and the streets.
NearestAddress GetNearestAddress(SearchContextFull const & ctx, m2::PointD const & point, double radiusM);
}  // namespace search::v2
