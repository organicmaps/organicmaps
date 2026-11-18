#pragma once

#include "search-v2/adapters_file.hpp"
#include "search-v2/multi_region2d.hpp"
#include "search-v2/types.hpp"

#include "indexer/v2/succinct_wrapper.hpp"

#include "coding/point_coding.hpp"

#include "base/buffer_vector.hpp"

namespace search::v2
{
namespace cont
{

namespace impl
{

class RegionsDecoder
{
public:
  explicit RegionsDecoder(PointQuantizer const & quantizer) : m_quantizer(quantizer) {}

  geom::MultiRegionD GetRegion(uint8_t const * data, uint8_t const * end) const;

private:
  PointQuantizer m_quantizer;
};

}  // namespace impl

/**
 * @brief geom::MultiRegionD container on disk.
 * Consists of encoded raw geometry file (points list -> varint) and offsets file (RegionID -> geometry offset).
 * @see geom::MultiRegionD
 */
template <class ReaderT>
class RegionsContainerT
{
public:
  using RegionT = geom::MultiRegionD;

public:
  RegionsContainerT(ReaderT && geomReader, ReaderT && offsetReader, PointQuantizer const & quantizer)
    : m_polygonReader(std::move(geomReader))
    , m_offsets(std::move(offsetReader))
    , m_decoder(quantizer)
  {}

  RegionT GetRegion(RegionID id) const
  {
    auto const offsets = m_offsets.select_range(id);

    buffer_vector<uint8_t, 1024> buffer;
    buffer.resize(offsets.second - offsets.first);
    m_polygonReader.Read(offsets.first, buffer.data(), buffer.size());

    return m_decoder.GetRegion(buffer.data(), buffer.end());
  }

  RegionID GetCount() const { return m_offsets.num_ones() - 1; }

private:
  ReaderT m_polygonReader;

  ReaderAdapter<ReaderT, idx::v2::EfBitsVector> m_offsets;
  impl::RegionsDecoder m_decoder;
};

}  // namespace cont
}  // namespace search::v2
