#pragma once

#include "geometry/region2d.hpp"

#include "base/assert.hpp"

#include <vector>

namespace search::v2
{
namespace geom
{

template <class PointT>
class MultiRegion
{
public:
  struct Ring
  {
    m2::Region<PointT> m_region;
    uint8_t m_depth = 0;

    bool IsOuter() const { return m_depth % 2 == 0; }
  };

  using RegionsVector = std::vector<Ring>;

public:
  MultiRegion() = default;
  explicit MultiRegion(RegionsVector && vec) : m_regions(std::move(vec)) {}

  bool IsEmpty() const { return m_regions.empty(); }

  bool Contains(PointT const & pt) const
  {
    // Use the fact that the order is from most inner to most outer -
    // can return on first Contains.
    for (auto const & ring : m_regions)
      if (ring.m_region.Contains(pt))
        return ring.IsOuter();
    return false;
  }

  m2::Rect<typename PointT::value_type> CalculateRect() const
  {
    m2::Rect<typename PointT::value_type> rect;

    for (auto i = m_regions.rbegin(); i != m_regions.rend() && i->IsOuter(); ++i)
      rect.Add(i->m_region.GetRect());

    ASSERT(rect.IsValid(), ());
    return rect;
  }

  RegionsVector const & GetRegions() const { return m_regions; }

private:
  // The on-disk order is from most inner to most outer.
  RegionsVector m_regions;
};

using MultiRegionD = MultiRegion<m2::PointD>;

}  // namespace geom
}  // namespace search::v2
