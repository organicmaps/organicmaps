#pragma once

#include "storage/country_tree.hpp"
#include "storage/storage_defines.hpp"

#include "platform/get_text_by_id.hpp"

#include "geometry/point2d.hpp"

#include <memory>
#include <string>

namespace search
{
class RegionInfoGetter
{
public:
  void LoadCountriesTree();
  void SetLocale(std::string const & locale);

  std::string GetLocalizedFullName(storage::CountryId const & id) const;

  using NameBufferT = buffer_vector<std::string, 4>;
  void GetLocalizedFullName(storage::CountryId const & id, NameBufferT & nameParts) const;

  /// The region of a point of a map: the map, or a region which no map has, the District of Columbia of the point of
  /// the district in the map US_Maryland_and_DC, which also holds the west of Maryland.
  /// @return The key of the region in countries-strings and countries_meta.txt: "US_District of Columbia".
  /// @param[in] point  Mercator.
  static storage::CountryId GetRegionId(storage::CountryId const & id, m2::PointD const & point);
  /// The localized full name of the region of a point of a map, @see GetRegionId: "District of Columbia, USA".
  std::string GetLocalizedFullName(storage::CountryId const & id, m2::PointD const & point) const;

  std::string GetCountryForRegion(storage::CountryId const & id) const;
  std::string GetLocalizedCountryName(storage::CountryId const & id) const;

private:
  storage::CountryTree m_countries;
  std::unique_ptr<platform::GetTextById> m_nameGetter;
};
}  // namespace search
