#include "testing/testing.hpp"

#include "search-v2/multi_region2d.hpp"

#include "geometry/point2d.hpp"
#include "geometry/rect2d.hpp"

#include <cstdint>
#include <utility>
#include <vector>

namespace multi_region_tests
{
UNIT_TEST(SearchV2_MultiRegionOfNestedRings)
{
  using search::v2::geom::MultiRegionD;
  auto const square = [](double min, double max, uint8_t depth)
  {
    MultiRegionD::Ring ring;
    ring.m_region = m2::Region<m2::PointD>(std::vector<m2::PointD>{{min, min}, {max, min}, {max, max}, {min, max}});
    ring.m_depth = depth;
    return ring;
  };

  // From the most inner ring to the most outer ones: an island in a hole of an outer ring, and another outer ring.
  MultiRegionD::RegionsVector rings;
  rings.push_back(square(4, 6, 2));
  rings.push_back(square(2, 8, 1));
  rings.push_back(square(0, 10, 0));
  rings.push_back(square(20, 30, 0));
  MultiRegionD const region(std::move(rings));

  TEST(region.Contains({5, 5}), ("island"));
  TEST(!region.Contains({3, 3}), ("hole"));
  TEST(region.Contains({1, 1}), ("outer ring"));
  TEST(region.Contains({25, 25}), ("another outer ring"));
  TEST(!region.Contains({15, 15}), ());
  TEST(!region.Contains({-1, 5}), ());
  // The outer rings make the rect.
  TEST_EQUAL(region.CalculateRect(), m2::RectD(0, 0, 30, 30), ());

  TEST(MultiRegionD().IsEmpty(), ());
  TEST(!MultiRegionD().Contains({5, 5}), ());
}
}  // namespace multi_region_tests
