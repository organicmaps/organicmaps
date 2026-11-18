#pragma once

#include "search-v2/adapters_file.hpp"
#include "search-v2/compress.hpp"
#include "search-v2/fixed_bits_ddvector.hpp"
#include "search-v2/geo_index.hpp"
#include "search-v2/multi_region_container.hpp"

#include "coding/files_container.hpp"

#include "base/assert.hpp"
#include "base/lru_cache.hpp"

#include "defines.hpp"

namespace search::v2::index
{

// Holds administrative geometry and a spatial containment index.
template <class TReader>
class BoundariesHolderT
{
public:
  /// @param[in] meta  The meta info of the container, which its context has loaded.
  template <class TFilesContainer>
  BoundariesHolderT(TFilesContainer & cont, std::string const & prefix, data::CompressMetaInfo const & meta)
    : m_regions(cont.GetReader(prefix + "_" GEOMETRY_FILE_TAG),
                cont.GetReader(prefix + "_" GEOMETRY_FILE_TAG + "_" FEATURE_OFFSETS_FILE_TAG), meta.GetCodingParams())
    , m_geoIndex(cont.GetReader(prefix + "_" INDEX_FILE_TAG), meta.GetBoundRect())
  {}

  /// @return The polygon of the region, valid till the next call.
  geom::MultiRegionD const & GetRegion(RegionID id) const
  {
    bool found;
    auto & region = m_cache.Find(id, found);
    if (!found)
      region = m_regions.GetRegion(id);
    return region;
  }

  RegionID GetCount() const { return m_regions.GetCount(); }

  /**
   * @brief Find possible PlaceID candidates, that includes point 'pt'.
   * If result flag 'checkRegion' == true, client code should additionally check for point inside region.
   */
  template <class FnT>
  void ForEachWeak(m2::PointD const & pt, FnT && fn) const
  {
    m2::RectD const rect(pt, pt);
    m_geoIndex.ForEachInRect(rect, [&](uint32_t id)
    {
      PlaceID const placeID = id >> 1;
      bool const checkRegion = id & 1;
      fn(checkRegion, placeID);
    });
  }

  /**
   * @brief Find all PlaceID's that include (true match) given point.
   * @param[in]  p2r PlaceID->RegionID matching.
   * @todo Refactor to put p2r container into AdminBoundaries class.
   */
  template <class Place2Region, class FnT>
  void ForEachStrong(m2::PointD const & pt, Place2Region && p2r, FnT && fn) const
  {
    ForEachWeak(pt, [&](bool checkRegion, PlaceID placeID)
    {
      if (checkRegion)
      {
        RegionID const regID = p2r(placeID);
        // for each written PlaceID in index should be valid RegionID
        ASSERT_NOT_EQUAL(regID, kInvalidRegionID, ());
        if (!GetRegion(regID).Contains(pt))
          return;
      }

      fn(placeID);
    });
  }

private:
  // The places of a query ask for the same polygons again: their rects in every join, the address of every result.
  static size_t constexpr kCacheSize = 64;

  cont::RegionsContainerT<TReader> m_regions;
  AdminRegionIndexT<TReader> m_geoIndex;
  mutable LruCache<RegionID, geom::MultiRegionD> m_cache{kCacheSize};
};

using BaseBoundaries = BoundariesHolderT<ModelReaderPtr>;

/**
 * @brief Boundaries holder with some additional information (area).
 * Uses cached file reader strategy to read geometry and index.
 * @see BoundariesHolderT
 */
class AdminBoundaries : public BaseBoundaries
{
public:
  using AreaBuilderT = cont::FixedBitsDDVectorBuilder<RegionID, uint64_t>;
  template <class TReader>
  using AreaVectorT = AreaBuilderT::ContainerT<TReader>;

public:
  struct AdminBoundItem
  {
    uint64_t m_area = 0;  // area in km^2

    /// @todo rect, admin_level
  };

  AdminBoundaries(FilesContainerR const & cont, data::CompressMetaInfo const & meta);

  AdminBoundItem GetAdminBound(RegionID const & id) const;

private:
  cont::FileAdapter<AreaVectorT> m_areas;
};

}  // namespace search::v2::index
