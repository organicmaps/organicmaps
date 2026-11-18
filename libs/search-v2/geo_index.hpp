#pragma once

#include "indexer/feature_covering.hpp"
#include "indexer/interval_index.hpp"

#include "coding/reader.hpp"

#include "base/math.hpp"

#include <algorithm>
#include <cmath>

namespace search::v2
{
// The depth of the cells of an index over the bounds: a cell of the last level is about
// kCellSizeM. The depth is not stored: the builder and the reader take it from the bounds of
// the container by this function, so it is a part of the container format.
inline int GetGeoIndexDepth(m2::RectD const & bounds)
{
  double constexpr kEquatorLengthM = 4.0E7;
  double constexpr kCellSizeM = 50.0;

  ASSERT(bounds.IsValid(), (bounds));
  double const factor = std::max(bounds.SizeX() / 360.0, bounds.SizeY() / 180.0);
  return std::clamp(math::iround(std::log2(kEquatorLengthM / kCellSizeM * factor)), 1, 31);
}

// Only administrative polygons have a separate spatial index. POIs, streets and place features
// are queried through DataSource and the native MWM scale index.
template <class ReaderT>
class AdminRegionIndexT
{
public:
  template <class TInReader>
  AdminRegionIndexT(TInReader && reader, m2::RectD const & bounds)
    : m_reader(std::forward<TInReader>(reader))
    , m_index(m_reader)
    , m_bounds(bounds)
    , m_depth(GetGeoIndexDepth(bounds))
  {}

  /// Calls fn(value) for the cells which intersect the rect. A value comes again when several cells of its
  /// boundary intersect the rect, also a point on the border of two cells: the callers take a place once.
  template <class FnT>
  void ForEachInRect(m2::RectD const & rect, FnT && fn) const
  {
    auto const intervals =
        covering::CoverViewportAndAppendLowerLevels<m2::CellId<>::DEPTH_LEVELS>(rect, m_depth, 32, m_bounds);
    for (auto const & interval : intervals)
      m_index.ForEach([&](uint64_t, uint32_t value) { fn(value); }, interval.first, interval.second);
  }

private:
  ReaderT m_reader;
  IntervalIndex<ReaderT, uint32_t> m_index;
  m2::RectD m_bounds;
  int m_depth;
};
}  // namespace search::v2
