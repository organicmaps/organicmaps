#pragma once

#include "storage/country_decl.hpp"
#include "storage/storage_defines.hpp"

#include "platform/platform.hpp"

#include "geometry/point2d.hpp"
#include "geometry/region2d.hpp"

#include "coding/files_container.hpp"

#include "base/cache.hpp"

#include <algorithm>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

class FeatureType;

namespace storage
{
// Thread-safe country lookup by point or name.
class CountryInfoGetter
{
public:
  // Identifier of a region (index in m_countries array).
  using RegionId = size_t;
  using RegionIdVec = std::vector<RegionId>;
  static RegionId constexpr kInvalidId = std::numeric_limits<RegionId>::max();

  virtual ~CountryInfoGetter() = default;

  // Returns country file name without an extension for a country |pt|
  // belongs to. If there is no such country, returns an empty
  // string.
  CountryId GetRegionCountryId(m2::PointD const & pt) const;

  // Returns true when |pt| belongs to at least one of the specified
  // |regions|.
  bool BelongsToAnyRegion(m2::PointD const & pt, RegionIdVec const & regions) const;

  // Returns true if there's at least one region with id equal to |countryId|.
  bool BelongsToAnyRegion(CountryId const & countryId, RegionIdVec const & regions) const;

  std::vector<CountryDef> const & GetCountries() const { return m_countries; }

  RegionId GetRegionId(CountryId const & countryId) const;

  template <class FnT>
  void ForEachRegionId(std::vector<CountryId> const & countries, FnT && fn) const
  {
    for (RegionId id = 0; id < m_countries.size(); ++id)
      if (std::binary_search(countries.begin(), countries.end(), m_countries[id].m_countryId))
        fn(id);
  }

  // Returns vector of countries file names without extension for
  // countries belonging to |rect|. When |rough| is equal to true, the
  // method is much faster but the result is less precise.
  std::vector<CountryId> GetRegionsCountryIdByRect(m2::RectD rect, bool rough) const;

  // Returns a list of country ids by a |pt| in mercator.
  // |closestCoutryIds| is filled with country ids of mwms that cover |pt| or are close to it
  // with the exception of World.mwm and custom user-provided mwms.
  // The result may be empty, for example if |pt| is somewhere in an ocean.
  void GetRegionsCountryId(m2::PointD const & pt, CountriesVec & closestCoutryIds,
                           double lookupRadiusM = 30000.0 /* 30 km */) const;

  // Fills info for the region |pt| belongs to.
  void GetRegionInfo(m2::PointD const & pt, CountryInfo & info) const;

  // Fills info for the country by id.
  void GetRegionInfo(CountryId const & countryId, CountryInfo & info) const;

  /// Leaf bounds may extend beyond the canonical longitude range.
  /// World files and obsolete countries missing from the border index use FullRect().
  m2::RectD GetLimitRectForLeaf(CountryId const & leafCountryId) const;

  // Returns identifiers for all regions matching to |affiliation|.
  virtual void GetMatchedRegions(std::string const & affiliation, RegionIdVec & regions) const;

  // Clears the regions cache.
  void ClearCaches() const { ClearCachesImpl(); }

  void SetAffiliations(Affiliations const * affiliations);

protected:
  CountryInfoGetter() = default;

  // Returns identifier of the first country containing |pt| or |kInvalidId| if there is none.
  RegionId FindFirstCountry(m2::PointD const & pt) const;

  // Returns true when |pt| belongs to the country identified by |id|.
  virtual bool BelongsToRegion(m2::PointD const & pt, RegionId id) const = 0;

  // Clears regions cache.
  virtual void ClearCachesImpl() const = 0;

  // Returns true when |rect| intersects a country identified by |id|.
  virtual bool IsIntersectedByRegion(m2::RectD const & rect, RegionId id) const = 0;

  // Returns true when the distance from |pt| to country identified by |id| is less than |distance|.
  virtual bool IsCloseEnough(RegionId id, m2::PointD const & pt, double distance) const = 0;

  std::vector<CountryDef> m_countries;
  // Leaf country IDs (file names) to indices in m_countries.
  std::unordered_map<CountryId, RegionId> m_countryIndex;

  Affiliations const * m_affiliations = nullptr;
};

// Reads country bounds and geometry from packed_polygons.bin and caches decoded geometry.
class CountryInfoReader : public CountryInfoGetter
{
public:
  /// \returns A reader for packed_polygons.bin.
  static std::unique_ptr<CountryInfoReader> CreateCountryInfoReader(Platform const & platform);
  static std::unique_ptr<CountryInfoGetter> CreateCountryInfoGetter(Platform const & platform);

  // Loads all regions for country number |id| from |m_reader|.
  std::vector<m2::RegionD> LoadRegionsFromDisk(RegionId id) const;

  bool HasRegionTriangles() const;
  void GetTriangles(RegionId id, FeatureType & ft) const;

protected:
  CountryInfoReader(ModelReaderPtr polyR);

  // CountryInfoGetter overrides:
  void ClearCachesImpl() const override;
  bool BelongsToRegion(m2::PointD const & pt, RegionId id) const override;
  bool IsIntersectedByRegion(m2::RectD const & rect, RegionId id) const override;
  bool IsCloseEnough(RegionId id, m2::PointD const & pt, double distance) const override;

  template <class Fn>
  auto WithRegion(RegionId id, Fn && fn) const;

  FilesContainerR m_reader;

  mutable base::Cache<uint32_t, std::vector<m2::RegionD>> m_polyCache;
  mutable base::Cache<uint32_t, std::vector<m2::PointD>> m_trgCache;
  mutable std::mutex m_readerMutex;
};

// This class allows users to get info about very simply rectangular
// countries, whose info can be described by CountryDef instances.
// It's needed for testing purposes only.
class CountryInfoGetterForTesting : public CountryInfoGetter
{
public:
  CountryInfoGetterForTesting() = default;
  CountryInfoGetterForTesting(std::vector<CountryDef> const & countries);

  void AddCountry(CountryDef const & country);

  // CountryInfoGetter overrides:
  void GetMatchedRegions(std::string const & affiliation, RegionIdVec & regions) const override;

protected:
  // CountryInfoGetter overrides:
  void ClearCachesImpl() const override;
  bool BelongsToRegion(m2::PointD const & pt, RegionId id) const override;
  bool IsIntersectedByRegion(m2::RectD const & rect, RegionId id) const override;
  bool IsCloseEnough(RegionId id, m2::PointD const & pt, double distance) const override;
};
}  // namespace storage
