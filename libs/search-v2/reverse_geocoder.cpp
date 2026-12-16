#include "search-v2/reverse_geocoder.hpp"

#include "search-v2/search_context_full.hpp"

#include "indexer/classificator.hpp"
#include "indexer/feature_data.hpp"
#include "indexer/ftypes_matcher.hpp"

#include "geometry/mercator.hpp"

#include "base/stl_helpers.hpp"

#include <algorithm>
#include <array>
#include <limits>

namespace search::v2
{
namespace
{
// The first lookup of the houses: a city has thousands of POIs within the radius.
double constexpr kNearRadiusM = 50.0;
// The precision of the points of a map: a house on an interpolation line is as near as the line.
double constexpr kSamePointM = 1.0;

// The lookups of the settlements around a point: most of them reach 12 km (a city of the default population), the
// biggest cities farther.
double constexpr kSettlementLookupsM[] = {12'000.0, 70'000.0};

bool IsSettlement(SearchContextFull const & ctx, PlaceID id)
{
  switch (ftypes::IsLocalityChecker::Instance().GetType(ctx.GetFeatureTypes(Type::PLACE, id)))
  {
  case ftypes::LocalityType::City:
  case ftypes::LocalityType::Town:
  case ftypes::LocalityType::Village: return true;
  default: return false;
  }
}

// The administrative divisions: a country, a state, a region, a county.
bool IsDivision(SearchContextFull const & ctx, PlaceID id)
{
  static std::array<uint32_t, 4> const kTypes = []
  {
    auto const & c = classif();
    return std::array<uint32_t, 4>{c.GetTypeByPath({"place", "country"}), c.GetTypeByPath({"place", "state"}),
                                   c.GetTypeByPath({"place", "region"}), c.GetTypeByPath({"place", "county"})};
  }();
  for (uint32_t type : ctx.GetFeatureTypes(Type::PLACE, id))
  {
    ftype::TruncValue(type, 2);
    if (base::IsExist(kTypes, type))
      return true;
  }
  return false;
}

// A house is an address with its street, or with its place for a street: a village ("Lednice, 123"), a part of a
// settlement, a farm, an island. A division is no place for a street: the house "index" of Dhaka with
// "addr:street=DOHS Bypass or All DOHS Road", which the generator found no street for, has its "addr:city" in the
// place link, which resolved to the county "Dhaka District". Such a house is no address, the street around it is:
// Mapbox has no address without a street.
bool IsAddress(SearchContextFull const & ctx, PoiID id)
{
  if (ctx.GetPoiStreet(id) != kInvalidStreetID)
    return true;
  auto const place = ctx.GetPoiPlace(id);
  return place != kInvalidPlaceID && !IsDivision(ctx, place);
}

// An address names a street by its name: a way which only an old or an alternative name has is not named.
bool HasAddressName(SearchContextFull const & ctx, StreetID id)
{
  bool res = false;
  ctx.ForEachName(Type::STREET, id, [&res](std::string const & name, SearchContext::NameKind kind) {
    res = res || (!name.empty() && kind != SearchContext::NameKind::Alt && kind != SearchContext::NameKind::Old);
  }, false /* aliases */);
  return res;
}

// The nearest house or street with the places of its links, @see GetNearestAddress.
NearestAddress GetLinkedAddress(SearchContextFull const & ctx, m2::PointD const & point, double radiusM)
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
      if (distance > radiusM || rank >= minRank || !IsAddress(ctx, id))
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
}  // namespace

NearestAddress GetNearestAddress(SearchContextFull const & ctx, m2::PointD const & point, double radiusM)
{
  auto res = GetLinkedAddress(ctx, point, radiusM);
  // A settlement mapped as a point is no link of the streets which its boundary does not hold: the address of a
  // street of Húsavík has its municipality and its region only. The settlement goes after the parts of a city, before
  // the divisions, like the place of a link.
  if (base::AnyOf(res.m_places, [&](PlaceID id) { return IsSettlement(ctx, id); }))
    return res;
  res.m_aroundPlace = GetSettlementAround(ctx, point);
  if (res.m_aroundPlace != kInvalidPlaceID)
  {
    // The place which a house without a street has for the street stays the first one.
    auto it = res.m_places.begin();
    if (res.HasHouse() && res.m_street == kInvalidStreetID && it != res.m_places.end() &&
        *it == ctx.GetPoiPlace(res.m_house))
    {
      ++it;
    }
    it = std::find_if(it, res.m_places.end(), [&](PlaceID id)
    { return !ftypes::IsSuburbChecker::Instance()(ctx.GetFeatureTypes(Type::PLACE, id)); });
    res.m_places.insert(it, res.m_aroundPlace);
  }
  return res;
}

PlaceID GetSettlementAround(SearchContextFull const & ctx, m2::PointD const & point)
{
  PlaceID res = kInvalidPlaceID;
  // The distance to the point of a place relative to its radius, along the sides of its square: the area holds the
  // point up to 1, a boundary which holds it is 0.
  double resDepth = std::numeric_limits<double>::max();
  for (double const lookupM : kSettlementLookupsM)
  {
    ctx.ForEach(Type::PLACE, mercator::MetersToLatLon(point.x, point.y, lookupM, lookupM), [&](PlaceID id)
    {
      if (!ctx.IsFeatureAvailable(Type::PLACE, id) || !IsSettlement(ctx, id))
        return;
      double depth = std::numeric_limits<double>::max();
      if (auto const region = ctx.GetPlaceRegion(id); region != kInvalidRegionID)
      {
        if (ctx.m_adminBounds.GetRegion(region).Contains(point))
          depth = 0;
      }
      else
      {
        double const radiusM = ftypes::GetRadiusByPopulation(ctx.GetPopulation(id));
        auto const center = ctx.GetCenter(Type::PLACE, id);
        auto const area = mercator::MetersToLatLon(center.x, center.y, radiusM, radiusM);
        depth =
            std::max(std::abs(point.x - center.x) * 2 / area.SizeX(), std::abs(point.y - center.y) * 2 / area.SizeY());
      }
      if (depth <= 1 && depth < resDepth)
      {
        resDepth = depth;
        res = id;
      }
    });
    if (res != kInvalidPlaceID)
      break;
  }
  return res;
}
}  // namespace search::v2
