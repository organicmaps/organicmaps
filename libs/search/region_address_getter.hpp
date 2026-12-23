#pragma once

#include "search/categories_cache.hpp"
#include "search/locality_finder.hpp"
#include "search/region_info_getter.hpp"

#include "indexer/feature_decl.hpp"

#include "storage/storage_defines.hpp"

#include "geometry/point2d.hpp"

#include "base/cancellable.hpp"

#include <string>

class DataSource;

namespace storage
{
class CountryInfoGetter;
}  // namespace storage

namespace search
{
struct RegionAddress
{
  // Used when no locality was found or the locality belongs to the World map.
  storage::CountryId m_countryId;
  FeatureID m_featureId;

  bool IsValid() const;
  bool operator<(RegionAddress const & rhs) const;
};

// Note: This class is NOT thread-safe.
class RegionAddressGetter
{
public:
  RegionAddressGetter(DataSource const & dataSource, storage::CountryInfoGetter const & infoGetter);

  RegionAddress GetNearbyRegionAddress(m2::PointD const & center);
  std::string GetLocalizedRegionAddress(RegionAddress const & addr) const;
  std::string GetLocalizedRegionAddress(m2::PointD const & center);

private:
  DataSource const & m_dataSource;
  storage::CountryInfoGetter const & m_infoGetter;
  RegionInfoGetter m_nameGetter;
  base::Cancellable m_cancellable;
  // Bookmark grouping uses nearby locality points without loading city boundaries.
  CitiesBoundariesTable m_boundaries;
  VillagesCache m_villagesCache;
  LocalityFinder m_localityFinder;
};
}  // namespace search
