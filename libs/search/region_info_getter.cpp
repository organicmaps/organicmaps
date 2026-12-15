#include "search/region_info_getter.hpp"

#include "storage/country_decl.hpp"

#include "geometry/mercator.hpp"
#include "geometry/triangle2d.hpp"

#include "base/logging.hpp"
#include "base/string_utils.hpp"

#include "defines.hpp"

#include <array>

namespace search
{
namespace
{
// The map of the west of Maryland holds the District of Columbia, which the countries tree has no node of.
std::string_view constexpr kMarylandAndDC = "US_Maryland_and_DC";
std::string_view constexpr kDistrictOfColumbia = "US_District of Columbia";

// The district by its corners: the north-west, north-east and south-east sides are its straight border with Maryland,
// the south-west one crosses the Potomac and Virginia, which the other maps hold.
bool IsInDistrictOfColumbia(m2::PointD const & point)
{
  // The north, east, south and west corners.
  static std::array<m2::PointD, 4> const kCorners = {
      mercator::FromLatLon(38.995968, -77.040966), mercator::FromLatLon(38.892862, -76.909366),
      mercator::FromLatLon(38.791630, -77.038936), mercator::FromLatLon(38.934351, -77.119795)};
  auto const & [n, e, s, w] = kCorners;
  return m2::IsPointInsideTriangle(point, n, e, s) || m2::IsPointInsideTriangle(point, n, s, w);
}

// Calls |fn| on each node name on the way from |id| to the root of
// the |countries| tree, except the root. Does nothing if there are
// multiple ways from |id| to the |root| (disputed territory).
template <typename Fn>
void GetPathToRoot(storage::CountryId const & id, storage::CountryTree const & countries, Fn && fn)
{
  storage::CountryTree::NodesBufferT nodes;
  countries.Find(id, nodes);

  if (nodes.empty())
    LOG(LWARNING, ("Can't find node in the countries tree for:", id));

  if (nodes.size() != 1 || nodes[0]->IsRoot())
    return;

  auto const * cur = nodes[0];
  do
  {
    fn(cur->Value().Name());
    cur = &cur->Parent();
  }
  while (!cur->IsRoot());
}
}  // namespace

void RegionInfoGetter::LoadCountriesTree()
{
  using namespace storage;
  CountriesInfo countriesInfo;
  LoadCountriesFromFile(COUNTRIES_FILE, m_countries, countriesInfo);
}

void RegionInfoGetter::SetLocale(std::string const & locale)
{
  m_nameGetter = platform::GetTextByIdFactory(platform::TextSource::Countries, locale);
}

void RegionInfoGetter::GetLocalizedFullName(storage::CountryId const & id, NameBufferT & nameParts) const
{
  buffer_vector<storage::CountryId const *, 4> ids;
  GetPathToRoot(id, m_countries, [&ids](storage::CountryId const & id) { ids.push_back(&id); });

  if (!ids.empty())
  {
    // Avoid City in region info because it will be calculated correctly by cities boundary info.
    // We need only State / Region / Область + Country only.
    // https://github.com/organicmaps/organicmaps/issues/857
    /// @todo Need to invent some common solution, not this Australia hack.
    // The Brasília map has both Goiás and Distrito Federal: only the places of a feature tell its state.
    size_t const numParts = (*ids.back() == "Australia" || id == "Brazil_Goias_Brasilia") ? 1 : 2;

    size_t const count = ids.size();
    for (size_t i = (count >= numParts ? count - numParts : 0); i < count; ++i)
    {
      auto name = GetLocalizedCountryName(*ids[i]);
      // A group may have the name of its map: the "Georgia" map is in the "Georgia Region" one.
      if (!name.empty() && (nameParts.empty() || nameParts.back() != name))
        nameParts.push_back(std::move(name));
    }

    return;
  }

  // Try to get at least localized name for |id|, if it is a disputed territory.
  auto name = GetLocalizedCountryName(id);
  if (!name.empty())
  {
    nameParts.push_back(std::move(name));
    return;
  }

  // Try to transform map name to the full name.
  name = id;
  storage::CountryInfo::FileName2FullName(name);
  if (!name.empty())
    nameParts.push_back(std::move(name));
}

std::string RegionInfoGetter::GetLocalizedFullName(storage::CountryId const & id) const
{
  NameBufferT parts;
  GetLocalizedFullName(id, parts);

  return strings::JoinStrings(parts, ", ");
}

// static
storage::CountryId RegionInfoGetter::GetRegionId(storage::CountryId const & id, m2::PointD const & point)
{
  return id == kMarylandAndDC && IsInDistrictOfColumbia(point) ? storage::CountryId(kDistrictOfColumbia) : id;
}

std::string RegionInfoGetter::GetLocalizedFullName(storage::CountryId const & id, m2::PointD const & point) const
{
  NameBufferT parts;
  GetLocalizedFullName(id, parts);
  // A region which no map has instead of the state of its map, before the country.
  if (auto const regionId = GetRegionId(id, point); regionId != id)
  {
    if (auto name = GetLocalizedCountryName(regionId); !name.empty() && parts.size() == 2)
      parts.front() = std::move(name);
  }
  return strings::JoinStrings(parts, ", ");
}

std::string RegionInfoGetter::GetCountryForRegion(storage::CountryId const & id) const
{
  NameBufferT parts;
  GetLocalizedFullName(id, parts);
  return parts.empty() ? std::string() : std::move(parts.back());
}

std::string RegionInfoGetter::GetLocalizedCountryName(storage::CountryId const & id) const
{
  if (!m_nameGetter)
    return {};

  auto shortName = (*m_nameGetter)(id + " Short");
  if (!shortName.empty())
    return shortName;

  auto officialName = (*m_nameGetter)(id);
  if (!officialName.empty())
    return officialName;

  return {};
}
}  // namespace search
