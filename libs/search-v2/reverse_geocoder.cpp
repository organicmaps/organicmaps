#include "search-v2/reverse_geocoder.hpp"

#include "search-v2/search_context_full.hpp"

#include "geometry/mercator.hpp"

#include <algorithm>
#include <limits>

namespace search::v2
{
namespace
{
// The first lookup of the houses: a city has thousands of POIs within the radius.
double constexpr kNearRadiusM = 50.0;
// The precision of the points of a map: a house on an interpolation line is as near as the line.
double constexpr kSamePointM = 1.0;

// An address names a street by its name: a way which only an old or an alternative name has is not named.
bool HasAddressName(SearchContextFull const & ctx, StreetID id)
{
  bool res = false;
  ctx.ForEachName(Type::STREET, id, [&res](std::string const & name, SearchContext::NameKind kind) {
    res = res || (!name.empty() && kind != SearchContext::NameKind::Alt && kind != SearchContext::NameKind::Old);
  }, false /* aliases */);
  return res;
}
}  // namespace

NearestAddress GetNearestAddress(SearchContextFull const & ctx, m2::PointD const & point, double radiusM)
{
  NearestAddress res;
  bool isLine = false;
  // A house goes before a line at the same distance: the line passes by the houses which it stands for.
  double minRank = std::numeric_limits<double>::max();
  for (double const lookupM : {std::min(kNearRadiusM, radiusM), radiusM})
  {
    ctx.ForEach(Type::POI, mercator::MetersToLatLon(point.x, point.y, lookupM, lookupM), [&](PoiID id)
    {
      if (!ctx.IsFeatureAvailable(Type::POI, id) || ctx.GetPoiHN(id).empty())
        return;
      auto const [nearest, distance] = ctx.GetPoiDistanceEx(id, point);
      bool const line = ctx.IsAddressInterpolation(id);
      double const rank = line ? distance + kSamePointM : distance;
      if (distance > radiusM || rank >= minRank)
        return;
      minRank = rank;
      res.m_house = id;
      res.m_distanceM = distance;
      res.m_point = nearest;
      isLine = line;
    });
    // Any house before the found one is in the lookup rect. A small radius is one lookup.
    if (minRank <= lookupM || lookupM == radiusM)
      break;
  }

  if (res.HasHouse())
  {
    res.m_houseNumber = ctx.GetPoiHN(res.m_house);
    res.m_interpolated = isLine;
    // The point of a line nearest to the point, the center of a house.
    if (!isLine)
      res.m_point = ctx.GetCenter(Type::POI, res.m_house);
    res.m_street = ctx.GetPoiStreet(res.m_house);
    res.m_places = ctx.GetParentPlaces(Type::POI, res.m_house);
    return res;
  }

  // The ways without a name are in the streets too. A square is an area or a point, not a line.
  ctx.ForEach(Type::STREET, mercator::MetersToLatLon(point.x, point.y, radiusM, radiusM), [&](StreetID id)
  {
    if (!ctx.IsFeatureAvailable(Type::STREET, id) || !HasAddressName(ctx, id))
      return;
    auto const [nearest, distance] = ctx.GetStreetDistanceEx(id, point);
    if (distance <= radiusM && (res.m_street == kInvalidStreetID || distance < res.m_distanceM))
    {
      res.m_street = id;
      res.m_distanceM = distance;
      res.m_point = nearest;
    }
  });
  if (res.m_street != kInvalidStreetID)
  {
    res.m_places = ctx.GetParentPlaces(Type::STREET, res.m_street);
    return res;
  }

  // The places of the point by the boundaries around it, the smallest first, like the ones of an address.
  res.m_point = point;
  if (auto const place = ctx.GetBoundaryPlace(point); place != kInvalidPlaceID)
  {
    if (!ctx.IsOuterPlace(place) || ctx.IsOuterLocality(place))
      res.m_places.push_back(place);
    for (auto const parent : ctx.GetParentPlaces(Type::PLACE, place))
      res.m_places.push_back(parent);
  }
  return res;
}
}  // namespace search::v2
