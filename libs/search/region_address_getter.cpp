#include "search/region_address_getter.hpp"

#include "storage/country_info_getter.hpp"

#include "indexer/data_source.hpp"
#include "indexer/feature.hpp"

#include "platform/preferred_languages.hpp"

#include "base/string_utils.hpp"

#include <algorithm>
#include <utility>

namespace search
{
bool RegionAddress::IsValid() const
{
  return storage::IsCountryIdValid(m_countryId) || m_featureId.IsValid();
}

bool RegionAddress::operator<(RegionAddress const & rhs) const
{
  if (m_countryId != rhs.m_countryId)
    return m_countryId < rhs.m_countryId;
  return m_featureId < rhs.m_featureId;
}

RegionAddressGetter::RegionAddressGetter(DataSource const & dataSource, storage::CountryInfoGetter const & infoGetter)
  : m_dataSource(dataSource)
  , m_infoGetter(infoGetter)
  , m_boundaries(dataSource)
  , m_villagesCache(m_cancellable)
  , m_localityFinder(dataSource, m_boundaries, m_villagesCache)
{
  m_nameGetter.LoadCountriesTree();
  m_nameGetter.SetLocale(languages::GetCurrentMapLanguage());
}

RegionAddress RegionAddressGetter::GetNearbyRegionAddress(m2::PointD const & center)
{
  RegionAddress addr;
  if (auto const * locality = m_localityFinder.GetBestLocality(center))
    addr.m_featureId = locality->m_id;
  if (!addr.m_featureId.IsValid() || addr.m_featureId.IsWorld())
    addr.m_countryId = m_infoGetter.GetRegionCountryId(center);
  return addr;
}

std::string RegionAddressGetter::GetLocalizedRegionAddress(RegionAddress const & addr) const
{
  auto const & featureId = addr.m_featureId;
  if (!featureId.IsValid())
    return storage::IsCountryIdValid(addr.m_countryId) ? m_nameGetter.GetLocalizedFullName(addr.m_countryId) : "";

  std::string localityName;
  m_dataSource.ReadFeature([&localityName](FeatureType & ft) { localityName = ft.GetReadableName(); }, featureId);

  auto const countryName = featureId.IsWorld() ? addr.m_countryId : featureId.GetMwmName();
  if (countryName.empty())
    return localityName;

  RegionInfoGetter::NameBufferT nameParts;
  m_nameGetter.GetLocalizedFullName(countryName, nameParts);
  nameParts.insert(nameParts.begin(), std::move(localityName));
  nameParts.erase(std::unique(nameParts.begin(), nameParts.end()), nameParts.end());
  return strings::JoinStrings(nameParts, ", ");
}

std::string RegionAddressGetter::GetLocalizedRegionAddress(m2::PointD const & center)
{
  return GetLocalizedRegionAddress(GetNearbyRegionAddress(center));
}
}  // namespace search
