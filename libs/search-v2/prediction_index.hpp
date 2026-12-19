#pragma once

#include "coding/reader.hpp"
#include "coding/varint.hpp"

#include "geometry/rect2d.hpp"

#include "base/assert.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

class Writer;

namespace search::v2::geom
{
// Coarse bounds for consecutive local IDs within one MWM feature group. Each group retains
// native order by minimum drawing scale, then Morton code of the input vertices' mean.
// Bounds include entire features; they reject impossible spatial matches and never rank results. The distance to
// them is a lower bound which the features of a block share: the cut of a big set of streets takes the nearest ones
// by it, @see GetNearestStreets.
// The bounds are quantized in a domain, the mercator bounds of the map from its header, which hold
// all its features: 2^16 steps of them are from a part of a meter to tens of meters, while the ones
// of the whole world are 600 m at the equator.
class PredictionIndex
{
public:
  static constexpr uint32_t kBlockSize = 64;

  /// @param[in] domain  The bounds of the map which the index was built for.
  template <class TReader>
  PredictionIndex(TReader const & reader, m2::RectD const & domain) : m_domain(domain)
  {
    ReaderSource<TReader const &> source(reader);
    m_featureCount = ReadVarUint<uint32_t>(source);
    m_blocks.resize((uint64_t{m_featureCount} + kBlockSize - 1) / kBlockSize);
    if (!m_blocks.empty())
      source.Read(m_blocks.data(), m_blocks.size() * sizeof(Bounds));
    ASSERT_EQUAL(source.Size(), 0, ());
  }

  // Add bounds in local ID order for this group; only one block is buffered.
  class Builder
  {
  public:
    /// @param[in] domain  The bounds of the map: they hold the bounds of every feature.
    Builder(uint32_t featureCount, m2::RectD const & domain, Writer & writer);
    void Add(m2::RectD const & bounds);
    void Finish();

  private:
    void FlushBlock();

    Writer & m_writer;
    m2::RectD const m_domain;
    uint32_t const m_featureCount;
    uint32_t m_featuresAdded = 0;
    m2::RectD m_bounds;
  };

  /// Quantized bounds: min x, min y, max x, max y.
  using Bounds = std::array<uint16_t, 4>;
  /// The bounds of a feature which may be anywhere.
  static constexpr Bounds kAnywhere{0, 0, 0xFFFF, 0xFFFF};
  /// The bounds of a rect out of the domain: no feature of the index is there, they meet only kAnywhere.
  static constexpr Bounds kNowhere{0xFFFF, 0xFFFF, 0, 0};

  /// @return true if two bounds meet: no side of one is beyond the other.
  static bool IsIntersect(Bounds const & a, Bounds const & b)
  {
    return a[0] <= b[2] && b[0] <= a[2] && a[1] <= b[3] && b[1] <= a[3];
  }

  /// The steps of the bounds which are not shorter than a distance anywhere in the domain, by the axes. All the
  /// range without an index.
  struct Margin
  {
    uint16_t m_x = 0xFFFF;
    uint16_t m_y = 0xFFFF;
  };
  Margin GetMargin(double meters) const;
  /// @return The bounds grown by the margin on every side: they hold everything within its distance of a feature
  /// of the bounds.
  static Bounds Inflate(Bounds const & bounds, Margin const & margin)
  {
    auto const sub = [](uint16_t value, uint16_t steps)
    { return static_cast<uint16_t>(value > steps ? value - steps : 0); };
    auto const add = [](uint16_t value, uint16_t steps)
    { return static_cast<uint16_t>(std::min<uint32_t>(uint32_t{value} + steps, 0xFFFF)); };
    return {sub(bounds[0], margin.m_x), sub(bounds[1], margin.m_y), add(bounds[2], margin.m_x),
            add(bounds[3], margin.m_y)};
  }

  bool MayIntersect(uint32_t localId, m2::RectD const & mercatorRect) const;
  /// @return The squared distance from a mercator point to the bounds of the block of the feature: not more
  /// than to the feature, and zero inside the bounds.
  double GetSquaredDistance(uint32_t localId, m2::PointD const & mercatorPoint) const;
  /// The bounds of the block of a feature and the ones of a rect, to join many features with many rects
  /// like MayIntersect(), @see IsIntersect. A rect which is not valid or is out of the domain has kNowhere.
  Bounds const & GetBounds(uint32_t localId) const
  {
    ASSERT_LESS(localId, m_featureCount, ());
    return m_blocks[localId / kBlockSize];
  }
  Bounds EncodeBounds(m2::RectD const & mercatorRect) const
  {
    if (!mercatorRect.IsValid() || !m_domain.IsIntersect(mercatorRect))
      return kNowhere;
    return EncodeBounds(m_domain, mercatorRect);
  }
  /// Bounds beyond the domain go to its edge.
  static Bounds EncodeBounds(m2::RectD const & domain, m2::RectD const & bounds);
  uint32_t GetFeatureCount() const { return m_featureCount; }

private:
  m2::RectD const m_domain;
  uint32_t m_featureCount = 0;
  std::vector<Bounds> m_blocks;
};
}  // namespace search::v2::geom
