#include "search-v2/reverse_geocoder.hpp"

#include "search-v2/search_context_full.hpp"

#include "geometry/mercator.hpp"
#include "geometry/parametrized_segment.hpp"

#include "base/assert.hpp"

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

// The [lon, lat] point of a [lon, lat] line nearest to a [lon, lat] point.
template <class LineT>
m2::PointD GetNearestPoint(LineT const & line, m2::PointD const & point)
{
  ASSERT(!line.empty(), ());
  auto const fromLonLat = [](m2::PointD const & p) { return mercator::FromLatLon(p.y, p.x); };
  auto const origin = fromLonLat(point);
  auto res = fromLonLat(line.front());
  double minDistance = mercator::DistanceOnEarth(res, origin);
  for (size_t i = 1; i < line.size(); ++i)
  {
    auto const nearest =
        m2::ParametrizedSegment<m2::PointD>(fromLonLat(line[i - 1]), fromLonLat(line[i])).ClosestPointTo(origin);
    if (auto const distance = mercator::DistanceOnEarth(nearest, origin); distance < minDistance)
    {
      minDistance = distance;
      res = nearest;
    }
  }
  return {mercator::XToLon(res.x), mercator::YToLat(res.y)};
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
      double const distance = ctx.GetPoiDistance(id, point);
      bool const line = ctx.IsAddressInterpolation(id);
      double const rank = line ? distance + kSamePointM : distance;
      if (distance > radiusM || rank >= minRank)
        return;
      minRank = rank;
      res.m_house = id;
      res.m_distanceM = distance;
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
    res.m_point =
        isLine ? GetNearestPoint(ctx.GetPoiGeometry(res.m_house), point) : ctx.GetCenter(Type::POI, res.m_house);
    res.m_street = ctx.GetPoiStreet(res.m_house);
    res.m_places = ctx.GetParentPlaces(Type::POI, res.m_house);
    return res;
  }

  // The ways without a name are in the streets too.
  ctx.ForEach(Type::STREET, mercator::MetersToLatLon(point.x, point.y, radiusM, radiusM), [&](StreetID id)
  {
    if (!ctx.IsFeatureAvailable(Type::STREET, id) || !ctx.HasName(Type::STREET, id))
      return;
    double const distance = ctx.GetStreetDistance(id, point);
    if (distance <= radiusM && (res.m_street == kInvalidStreetID || distance < res.m_distanceM))
    {
      res.m_street = id;
      res.m_distanceM = distance;
    }
  });
  if (res.m_street != kInvalidStreetID)
  {
    SearchContext::StreetPointsT line;
    ctx.GetStreetGeometry(res.m_street, line);
    res.m_point = GetNearestPoint(line, point);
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
