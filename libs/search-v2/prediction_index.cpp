#include "search-v2/prediction_index.hpp"

#include "coding/point_coding.hpp"
#include "coding/writer.hpp"

#include "geometry/distance_on_sphere.hpp"
#include "geometry/mercator.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace search::v2::geom
{
PredictionIndex::Bounds PredictionIndex::EncodeBounds(m2::RectD const & domain, m2::RectD const & bounds)
{
  ASSERT(domain.IsValid(), (domain));
  ASSERT(bounds.IsValid(), (bounds));
  auto const lower = [](double value, double min, double max)
  {
    auto const coordinate = DoubleToUint32(value, min, max, 16);
    return static_cast<uint16_t>(coordinate == 0 ? 0 : coordinate - 1);
  };
  auto const upper = [](double value, double min, double max)
  {
    auto const coordinate = DoubleToUint32(value, min, max, 16);
    return static_cast<uint16_t>(std::min<uint32_t>(coordinate + 1, std::numeric_limits<uint16_t>::max()));
  };
  // Expand by a whole quantization step so rounding cannot shrink the feature bounds.
  return {lower(bounds.minX(), domain.minX(), domain.maxX()), lower(bounds.minY(), domain.minY(), domain.maxY()),
          upper(bounds.maxX(), domain.minX(), domain.maxX()), upper(bounds.maxY(), domain.minY(), domain.maxY())};
}

PredictionIndex::Builder::Builder(uint32_t featureCount, m2::RectD const & domain, Writer & writer)
  : m_writer(writer)
  , m_domain(domain)
  , m_featureCount(featureCount)
{
  WriteVarUint(m_writer, m_featureCount);
}

void PredictionIndex::Builder::Add(m2::RectD const & bounds)
{
  ASSERT_LESS(m_featuresAdded, m_featureCount, ());
  ASSERT(bounds.IsValid(), (m_featuresAdded, bounds));
  // A rect beyond the domain matches nothing, @see MayIntersect.
  ASSERT(m_domain.IsRectInside(bounds), (m_featuresAdded, bounds, m_domain));
  m_bounds.Add(bounds);
  if (++m_featuresAdded % kBlockSize == 0)
    FlushBlock();
}

void PredictionIndex::Builder::Finish()
{
  CHECK_EQUAL(m_featuresAdded, m_featureCount, ());
  if (m_featuresAdded % kBlockSize != 0)
    FlushBlock();
}

void PredictionIndex::Builder::FlushBlock()
{
  auto const block = EncodeBounds(m_domain, m_bounds);
  m_writer.Write(block.data(), sizeof(block));
  m_bounds = {};
}

PredictionIndex::Margin PredictionIndex::GetMargin(double meters) const
{
  // A mercator unit is the shortest at the latitude of the domain which is the farthest from the equator.
  double const lat =
      std::max(std::fabs(mercator::YToLat(m_domain.minY())), std::fabs(mercator::YToLat(m_domain.maxY())));
  double const metersInUnit = ms::DistanceOnEarth(lat, 0.0, lat, 1.0);
  auto const getSteps = [&](double size)
  {
    double const stepM = size / 0xFFFF * metersInUnit;
    if (stepM <= 0)
      return uint16_t{0xFFFF};
    // Two steps more: both bounds are rounded outwards.
    return static_cast<uint16_t>(std::min(std::ceil(meters / stepM) + 2, 65535.0));
  };
  return {getSteps(m_domain.SizeX()), getSteps(m_domain.SizeY())};
}

bool PredictionIndex::MayIntersect(uint32_t localId, m2::RectD const & mercatorRect) const
{
  ASSERT_LESS(localId, m_featureCount, ());
  // All the features are in the domain.
  if (!mercatorRect.IsValid() || !m_domain.IsIntersect(mercatorRect))
    return false;
  return IsIntersect(m_blocks[localId / kBlockSize], EncodeBounds(m_domain, mercatorRect));
}

double PredictionIndex::GetSquaredDistance(uint32_t localId, m2::PointD const & mercatorPoint) const
{
  ASSERT_LESS(localId, m_featureCount, ());
  auto const & bounds = m_blocks[localId / kBlockSize];
  auto const distance = [](double value, double min, double max, uint16_t lower, uint16_t upper)
  {
    double const from = Uint32ToDouble(lower, min, max, 16);
    double const to = Uint32ToDouble(upper, min, max, 16);
    return value < from ? from - value : (value > to ? value - to : 0.0);
  };
  double const dx = distance(mercatorPoint.x, m_domain.minX(), m_domain.maxX(), bounds[0], bounds[2]);
  double const dy = distance(mercatorPoint.y, m_domain.minY(), m_domain.maxY(), bounds[1], bounds[3]);
  return dx * dx + dy * dy;
}
}  // namespace search::v2::geom
