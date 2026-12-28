#include "testing/testing.hpp"

#include "geometry/covering_utils.hpp"

#include "indexer/cell_coverer.hpp"
#include "indexer/feature_covering.hpp"
#include "indexer/indexer_tests/bounds.hpp"

#include "coding/hex.hpp"

#include "base/logging.hpp"
#include "base/stl_helpers.hpp"

#include <vector>

namespace cell_coverer_test
{
using namespace std;

// Unit test uses m2::CellId<30> for historical reasons, the actual production code uses RectId.
using CellId = m2::CellId<30>;

UNIT_TEST(CellIdToStringRecode)
{
  char const kTest[] = "21032012203";
  TEST_EQUAL(CellId::FromString(kTest).ToString(), kTest, ());
}

UNIT_TEST(GoldenCoverRect)
{
  vector<CellId> cells;
  CoverRect<OrthoBounds>({27.43, 53.83, 27.70, 53.96}, 4, RectId::DEPTH_LEVELS - 1, cells);

  TEST_EQUAL(cells.size(), 4, ());

  TEST_EQUAL(cells[0].ToString(), "32012211300", ());
  TEST_EQUAL(cells[1].ToString(), "32012211301", ());
  TEST_EQUAL(cells[2].ToString(), "32012211302", ());
  TEST_EQUAL(cells[3].ToString(), "32012211303", ());
}

UNIT_TEST(ArtificialCoverRect)
{
  typedef Bounds<0, 0, 16, 16> TestBounds;

  vector<CellId> cells;
  CoverRect<TestBounds>({5, 5, 11, 11}, 4, RectId::DEPTH_LEVELS - 1, cells);

  TEST_EQUAL(cells.size(), 4, ());

  TEST_EQUAL(cells[0].ToString(), "03", ());
  TEST_EQUAL(cells[1].ToString(), "12", ());
  TEST_EQUAL(cells[2].ToString(), "21", ());
  TEST_EQUAL(cells[3].ToString(), "30", ());
}

UNIT_TEST(MaxDepthCoverSpiral)
{
  using TestBounds = Bounds<0, 0, 8, 8>;

  for (auto levelMax = 0; levelMax <= 2; ++levelMax)
  {
    auto cells = vector<m2::CellId<3>>{};

    CoverSpiral<TestBounds, m2::CellId<3>>({2.1, 4.1, 2.1, 4.1}, levelMax, cells);

    TEST_EQUAL(cells.size(), 1, ());
    TEST_EQUAL(cells[0].Level(), levelMax, ());
  }
}
UNIT_TEST(CoverRect_RuntimeBounds)
{
  using TestBounds = Bounds<0, 0, 16, 16>;
  using Cell = m2::CellId<>;
  m2::RectD const bounds(-178.5, -89.25, 179.5, 89.75);
  auto transform = [&](m2::RectD const & rect)
  {
    return m2::RectD(
        bounds.minX() + rect.minX() * bounds.SizeX() / 16, bounds.minY() + rect.minY() * bounds.SizeY() / 16,
        bounds.minX() + rect.maxX() * bounds.SizeX() / 16, bounds.minY() + rect.maxY() * bounds.SizeY() / 16);
  };
  for (auto const & rect : {m2::RectD(5, 5, 11, 11), m2::RectD(-1, -1, 1, 1), m2::RectD(15, 15, 17, 17),
                            m2::RectD(0, 0, 16, 16), m2::RectD(16, 16, 16, 16), m2::RectD(17, 17, 18, 18)})
  {
    for (size_t const budget : {1, 4, 32})
    {
      for (int const level : {0, 1, 5, 20, 30})
      {
        vector<Cell> expected, actual;
        CoverRect<TestBounds>(rect, budget, level, expected);
        CoverRect<mercator::Bounds>(transform(rect), budget, level, actual, bounds);
        TEST_EQUAL(actual, expected, (rect, budget, level));
        TEST_LESS_OR_EQUAL(actual.size(), budget, (rect, budget, level));
        for (auto const & cell : actual)
          TEST_LESS_OR_EQUAL(cell.Level(), level, ());
      }
    }
  }
}

UNIT_TEST(CoverRect_RuntimeBoundsIntervals)
{
  using Cell = m2::CellId<>;
  using Converter = CellIdConverter<mercator::Bounds, Cell>;
  m2::RectD const world(-180.0, -90.0, 180.0, 90.0);
  for (int const depth : {1, 6, 20, 31})
  {
    covering::Intervals intervals;
    // Both poles and opposite sides of the antimeridian remain in unprojected bounds.
    for (auto const & point : {world.LeftBottom(), world.RightTop()})
      covering::AppendRectIntervals<Cell::DEPTH_LEVELS>(m2::RectD(point, point), depth, intervals, 4, world);
    intervals = covering::SortAndMergeIntervals(std::move(intervals));
    auto contains = [&](int64_t value)
    {
      return base::AnyOf(intervals,
                         [&](auto const & interval) { return interval.first <= value && value < interval.second; });
    };
    for (auto const & point : {world.LeftBottom(), world.RightTop()})
    {
      auto cell = Converter::ToCellId(point.x, point.y, world).AncestorAtLevel(depth - 1);
      for (;; cell = cell.Parent())
      {
        TEST(contains(cell.ToInt64(depth)), (point, depth, cell));
        if (cell.Level() == 0)
          break;
      }
    }
    if (depth > 1)
      TEST(!contains(Converter::ToCellId(0.0, 0.0, world).ToInt64(depth)), (depth));
    for (size_t i = 1; i < intervals.size(); ++i)
      TEST_LESS(intervals[i - 1].second, intervals[i].first, (intervals));
  }
}
}  // namespace cell_coverer_test
