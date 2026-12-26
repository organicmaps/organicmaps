#pragma once

#include "search/region_info_getter.hpp"

#include "indexer/feature_decl.hpp"

#include "storage/storage_defines.hpp"

#include "geometry/point2d.hpp"

#include <string>
#include <vector>

class DataSource;
class FeaturesLoaderGuard;

namespace storage
{
class CountryInfoGetter;
}  // namespace storage

namespace search
{
/// The names of the places of a feature of a map with the search v2 index from the nearest one, the way the address
/// of a result names them before its region, @see Ranker::ResolveAddress: the region gives the country only when a
/// state is among the places, and the places leave out the names which the region has.
/// @param[in, out] region  The localized full name of the country of the feature, or empty.
std::vector<std::string> GetPlaceNames(FeaturesLoaderGuard const & loader, std::vector<FeatureID> const & places,
                                       storage::CountryId const & countryId, RegionInfoGetter const & regionInfo,
                                       std::string & region);

/// The address of a point by the search v2 index of the maps around it, like the address of a result of the search:
/// the nearest house or street with the places of its address (@see v2::GetNearestAddress), then the region of its
/// point by the CountryInfoGetter and the point of the address, @see RegionInfoGetter::GetRegionId.
/// Thread-safe, a context of a map is made for every call.
class ReverseGeocoderV2
{
public:
  static double constexpr kRadiusM = 200.0;

  /// The arguments outlive the geocoder, the region names are in the language of regionInfo.
  ReverseGeocoderV2(DataSource const & dataSource, storage::CountryInfoGetter const & infoGetter,
                    RegionInfoGetter const & regionInfo);

  struct Address
  {
    /// The house, the interpolation line or the street, invalid when there is none of them around the point.
    FeatureID m_feature;
    /// The number to show: "1701-1799" of an interpolation line, @see house_numbers::FormatHouseNumber.
    std::string m_houseNumber;
    bool m_interpolated = false;
    /// The street of the house, or the place which a house without a street has.
    std::string m_street;
    std::string m_postcode;
    /// The places from the nearest one and the region after them, @see GetPlaceNames.
    std::vector<std::string> m_places;
    std::string m_region;
    /// The region of the map of the address, or of the map of the point without an address, @see
    /// RegionInfoGetter::GetRegionId.
    std::string m_regionId;

    /// A place of the address with its type.
    struct Place
    {
      FeatureID m_id;
      /// The best type of the feature: place-city-capital-2, place-county, place-state.
      uint32_t m_type = 0;
      std::string m_name;
      /// A settlement around the point which no link of the address names, @see v2::GetSettlementAround.
      bool m_aroundPoint = false;
    };
    /// All the places of the address from the nearest one, also the ones which m_places leaves out by their names,
    /// like the city of New York in the state of New York, and the place of a house without a street.
    std::vector<Place> m_placeFeatures;
    /// The mercator point of the house, of the line or of the street nearest to the point, and the distance to it.
    m2::PointD m_point;
    double m_distanceM = -1;
    /// The whole address like the one of a result: "Bahnhofstraße, 64, 10115, Berlin, Germany", the number
    /// first in a map of the US-like addresses.
    std::string m_full;

    bool HasHouse() const { return !m_houseNumber.empty(); }
  };

  /// @param[in] point  Mercator.
  Address Find(m2::PointD const & point, double radiusM = kRadiusM) const;

private:
  DataSource const & m_dataSource;
  storage::CountryInfoGetter const & m_infoGetter;
  RegionInfoGetter const & m_regionInfo;
};

std::string DebugPrint(ReverseGeocoderV2::Address const & address);
}  // namespace search
