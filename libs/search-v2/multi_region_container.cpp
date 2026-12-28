#include "search-v2/multi_region_container.hpp"

#include "coding/byte_stream.hpp"
#include "coding/geometry_coding.hpp"
#include "coding/reader.hpp"

#include "base/assert.hpp"

namespace search::v2
{
namespace cont
{
namespace impl
{

geom::MultiRegionD RegionsDecoder::GetRegion(uint8_t const * data, uint8_t const * end) const
{
  geom::MultiRegionD::RegionsVector multiRegion;
  ArrayByteSource src(data);

  auto const origin = m_quantizer.Encode(m_quantizer.GetBounds().Center());

  // read number of polygons
  uint64_t const polygonsNum = ReadVarUint<uint64_t>(src);

  for (size_t i = 0; i < polygonsNum; ++i)
  {
    geom::MultiRegionD::Ring ring;
    ring.m_depth = ReadPrimitiveFromSource<uint8_t>(src);

    // read points num
    size_t const pointsNum = ReadVarUint<uint64_t>(src);

    // read and decode points
    coding::PolylineDecoder decoder(origin, m_quantizer.GetMaxPoint());
    auto const * next = static_cast<uint8_t const *>(ReadVarUint64Array(src.PtrUint8(), pointsNum, [&](uint64_t delta)
    { ring.m_region.AddPoint(m_quantizer.Decode(decoder.Decode(delta))); }));
    src.Advance(next - src.PtrUint8());
    multiRegion.push_back(std::move(ring));
  }

  ASSERT_LESS_OR_EQUAL(src.PtrUint8(), end, ());
  return geom::MultiRegionD(std::move(multiRegion));
}

}  // namespace impl

}  // namespace cont
}  // namespace search::v2
