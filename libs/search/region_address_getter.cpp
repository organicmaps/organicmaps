#include "search/region_address_getter.hpp"

#include "storage/country_info_getter.hpp"

#include "indexer/data_source.hpp"

#include "platform/preferred_languages.hpp"

namespace search
{
RegionAddressGetter::RegionAddressGetter(DataSource const & dataSource, storage::CountryInfoGetter const & infoGetter)
  : m_dataSource(dataSource)
  , m_reverseGeocoder(dataSource)
  , m_cityFinder(dataSource)
  , m_infoGetter(infoGetter)
{
  m_nameGetter.LoadCountriesTree();
  m_nameGetter.SetLocale(languages::GetCurrentMapLanguage());
}

uint64_t RegionAddressGetter::GetMapsRevision() const
{
  return m_dataSource.GetRegistryRevision();
}

ReverseGeocoder::RegionAddress RegionAddressGetter::GetNearbyRegionAddress(m2::PointD const & center)
{
  // The finder caches the available maps as well as localities and empty search areas.
  auto const revision = GetMapsRevision();
  if (m_mapsRevision != revision)
  {
    m_cityFinder.ClearCaches();
    m_mapsRevision = revision;
  }
  return ReverseGeocoder::GetNearbyRegionAddress(center, m_infoGetter, m_cityFinder);
}

std::string RegionAddressGetter::GetLocalizedRegionAddress(ReverseGeocoder::RegionAddress const & addr) const
{
  return m_reverseGeocoder.GetLocalizedRegionAddress(addr, m_nameGetter);
}

std::string RegionAddressGetter::GetLocalizedRegionAddress(m2::PointD const & center)
{
  return GetLocalizedRegionAddress(GetNearbyRegionAddress(center));
}
}  // namespace search
