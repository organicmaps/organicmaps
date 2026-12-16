#include "search/reverse_geocoder_v2.hpp"

#include "search/house_numbers_matcher.hpp"
#include "search/reverse_geocoder.hpp"

#include "search-v2/reverse_geocoder.hpp"
#include "search-v2/search_context_full.hpp"

#include "indexer/data_source.hpp"
#include "indexer/feature.hpp"
#include "indexer/feature_data.hpp"
#include "indexer/ftypes_matcher.hpp"

#include "storage/country_info_getter.hpp"

#include "platform/country_file.hpp"

#include "coding/string_utf8_multilang.hpp"

#include "geometry/mercator.hpp"

#include "base/stl_helpers.hpp"
#include "base/string_utils.hpp"

#include <algorithm>
#include <memory>
#include <sstream>
#include <utility>

namespace search
{
std::vector<std::string> GetPlaceNames(DataSource const & dataSource, std::vector<FeatureID> const & places,
                                       storage::CountryId const & countryId, RegionInfoGetter const & regionInfo,
                                       std::string & region)
{
  std::vector<std::string> names;
  if (places.empty())
    return names;

  FeaturesLoaderGuard loader(dataSource, places.front().m_mwmId);
  bool hasState = false;
  for (auto const & place : places)
  {
    auto ft = loader.GetFeatureByIndex(place.m_index);
    if (!ft)
      continue;
    hasState = hasState || ftypes::IsLocalityChecker::Instance().GetType(*ft) == ftypes::LocalityType::State;

    /// @todo https://github.com/organicmaps/organicmaps/issues/2613
    auto const defName = ft->GetName(StringUtf8Multilang::kDefaultCode);
    if (countryId.starts_with("China_") && (defName.contains("Macau") || defName.contains("Hong Kong")))
      region.clear();

    std::string name(ft->GetReadableName());
    if (!name.empty() && std::find(names.begin(), names.end(), name) == names.end())
      names.push_back(std::move(name));
  }

  // A map of several states keeps the states which it holds whole: then the region of the map gives the
  // country only, not the state of the map's name ("Guadalajara, Jalisco, Mexico", not "..., Nayarit").
  if (hasState && !region.empty())
  {
    RegionInfoGetter::NameBufferT parts;
    regionInfo.GetLocalizedFullName(countryId, parts);
    region = parts.back();
  }

  // The region of the map may name the last places again, like the city of a city map: "Berlin" of "Berlin, Germany".
  std::vector<std::string> regions;
  strings::Tokenize(std::string_view(region), ",", [&regions](std::string_view part)
  {
    strings::Trim(part);
    regions.push_back(strings::MakeLowerCase(std::string(part)));
  });
  std::erase_if(names,
                [&regions](std::string const & name) { return base::IsExist(regions, strings::MakeLowerCase(name)); });
  return names;
}

ReverseGeocoderV2::ReverseGeocoderV2(DataSource const & dataSource, storage::CountryInfoGetter const & infoGetter,
                                     RegionInfoGetter const & regionInfo)
  : m_dataSource(dataSource)
  , m_infoGetter(infoGetter)
  , m_regionInfo(regionInfo)
{}

ReverseGeocoderV2::Address ReverseGeocoderV2::Find(m2::PointD const & point, double radiusM) const
{
  auto const latLon = mercator::ToLatLon(point);
  m2::PointD const lonLat(latLon.m_lon, latLon.m_lat);
  auto const pointCountry = m_infoGetter.GetRegionCountryId(point);

  // The maps around the point: the nearest house may be in the next map. A house goes before a street and a street
  // before the places of the point, which the map of the point tells.
  auto const getKind = [](v2::NearestAddress const & address)
  { return address.HasHouse() ? 0 : (address.m_street != v2::kInvalidStreetID ? 1 : 2); };
  std::unique_ptr<v2::SearchContextFull> context;
  v2::NearestAddress nearest;
  auto const rect = mercator::RectByCenterXYAndSizeInMeters(point, radiusM);
  for (auto const & countryId : m_infoGetter.GetRegionsCountryIdByRect(rect, false /* rough */))
  {
    auto const mwmId = m_dataSource.GetMwmIdByCountryFile(platform::CountryFile(countryId));
    auto const handle = m_dataSource.GetMwmHandleById(mwmId);
    if (!handle.IsAlive() || !handle.GetValue()->HasSearchV2Index())
      continue;

    auto ctx = std::make_unique<v2::SearchContextFull>(m_dataSource, mwmId);
    auto address = v2::GetNearestAddress(*ctx, lonLat, radiusM);
    auto const kind = getKind(address);
    if ((kind == 2 && countryId != pointCountry) ||
        (context && std::tie(kind, address.m_distanceM) >= std::make_tuple(getKind(nearest), nearest.m_distanceM)))
    {
      continue;
    }
    nearest = std::move(address);
    context = std::move(ctx);
  }

  Address res;
  res.m_point = point;
  storage::CountryId countryId = pointCountry;
  std::vector<FeatureID> places;
  if (context)
  {
    auto const & ctx = *context;
    auto const & mwmId = ctx.GetMwmId();
    countryId = mwmId.GetInfo()->GetCountryName();
    FeaturesLoaderGuard loader(m_dataSource, mwmId);
    auto const getName = [&](v2::Type type, uint32_t id)
    {
      auto ft = loader.GetFeatureByIndex(ctx.GetNativeFeatureId(type, id));
      return ft ? std::string(ft->GetReadableName()) : std::string();
    };

    auto placeIds = nearest.m_places;
    if (nearest.HasHouse())
    {
      res.m_feature = {mwmId, ctx.GetNativeFeatureId(v2::Type::POI, nearest.m_house)};
      res.m_houseNumber = house_numbers::FormatHouseNumber(nearest.m_houseNumber, nearest.m_interpolated);
      res.m_interpolated = nearest.m_interpolated;
      if (auto ft = loader.GetFeatureByIndex(res.m_feature.m_index))
        res.m_postcode = ft->GetMetadata(feature::Metadata::FMD_POSTCODE);
      // A house without a street has its place for the street: "Lednice, 123".
      if (nearest.m_street == v2::kInvalidStreetID && !placeIds.empty() &&
          placeIds.front() == ctx.GetPoiPlace(nearest.m_house))
      {
        res.m_street = getName(v2::Type::PLACE, placeIds.front());
        placeIds.erase(placeIds.begin());
      }
    }
    else if (nearest.m_street != v2::kInvalidStreetID)
    {
      res.m_feature = {mwmId, ctx.GetNativeFeatureId(v2::Type::STREET, nearest.m_street)};
    }

    if (nearest.m_street != v2::kInvalidStreetID)
      res.m_street = getName(v2::Type::STREET, nearest.m_street);
    if (res.m_feature.IsValid())
    {
      res.m_point = mercator::FromLatLon(nearest.m_point.y, nearest.m_point.x);
      res.m_distanceM = nearest.m_distanceM;
    }
    for (auto const place : placeIds)
      places.emplace_back(mwmId, ctx.GetNativeFeatureId(v2::Type::PLACE, place));
    for (auto const place : nearest.m_places)
    {
      FeatureID const id(mwmId, ctx.GetNativeFeatureId(v2::Type::PLACE, place));
      if (auto ft = loader.GetFeatureByIndex(id.m_index))
      {
        // The type of a result: the city of Indianapolis has "wheelchair=limited" too.
        feature::TypesHolder types(*ft);
        types.SortBySpec();
        res.m_placeFeatures.push_back(
            {id, types.GetBestType(), std::string(ft->GetReadableName()), place == nearest.m_aroundPlace});
      }
    }
  }

  res.m_regionId = RegionInfoGetter::GetRegionId(countryId, res.m_point);
  if (storage::IsCountryIdValid(countryId))
    res.m_region = m_regionInfo.GetLocalizedFullName(countryId, res.m_point);
  res.m_places = GetPlaceNames(m_dataSource, places, countryId, m_regionInfo, res.m_region);

  // The street and the number like the ones of a result, @see Ranker::ResolveAddress.
  ReverseGeocoder::Address streetAddress;
  streetAddress.m_building =
      ReverseGeocoder::Building(res.m_feature, 0 /* distMeters */, res.m_houseNumber, res.m_point, res.m_postcode);
  streetAddress.m_street.m_name = res.m_street;
  res.m_full =
      ReverseGeocoder::Join(streetAddress.FormatAddress(), strings::JoinStrings(res.m_places, ", "), res.m_region);
  return res;
}

std::string DebugPrint(ReverseGeocoderV2::Address const & address)
{
  std::ostringstream os;
  os << "Address { " << DebugPrint(address.m_feature) << ", \"" << address.m_full << "\", " << address.m_distanceM
     << " m";
  if (address.m_interpolated)
    os << ", interpolated";
  os << " }";
  return os.str();
}
}  // namespace search
