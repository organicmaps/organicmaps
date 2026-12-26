#include "testing/testing.hpp"

#include "indexer/cell_id.hpp"
#include "indexer/indexer_tests/bounds.hpp"

#include "coding/hex.hpp"

#include <cmath>
#include <random>
#include <string>
#include <utility>

namespace cell_id_test
{
using namespace std;

typedef m2::CellId<30> CellIdT;

UNIT_TEST(ToCellId)
{
  string s("2130000");
  s.append(CellIdT::DEPTH_LEVELS - 1 - s.size(), '0');
  TEST_EQUAL((CellIdConverter<Bounds<0, 0, 4, 4>, CellIdT>::ToCellId(1.5, 2.5).ToString()), s, ());
  TEST_EQUAL(CellIdT::FromString(s), (CellIdConverter<Bounds<0, 0, 4, 4>, CellIdT>::ToCellId(1.5, 2.5)), ());
}

UNIT_TEST(CommonCell)
{
  TEST_EQUAL((CellIdConverter<Bounds<0, 0, 4, 4>, CellIdT>::Cover2PointsWithCell(3.5, 2.5, 2.5, 3.5)),
             CellIdT::FromString("3"), ());
  TEST_EQUAL((CellIdConverter<Bounds<0, 0, 4, 4>, CellIdT>::Cover2PointsWithCell(2.25, 1.75, 2.75, 1.25)),
             CellIdT::FromString("12"), ());
}

namespace
{
template <typename T1, typename T2>
bool PairsAlmostEqualULPs(pair<T1, T1> const & p1, pair<T2, T2> const & p2)
{
  return fabs(p1.first - p2.first) + fabs(p1.second - p2.second) < 0.00001;
}
}  // namespace

UNIT_TEST(CellId_RandomRecode)
{
  mt19937 rng(0);
  for (size_t i = 0; i < 1000; ++i)
  {
    uint32_t const x = rng() % 2000;
    uint32_t const y = rng() % 1000;
    m2::PointD const pt = CellIdConverter<Bounds<0, 0, 2000, 1000>, CellIdT>::FromCellId(
        CellIdConverter<Bounds<0, 0, 2000, 1000>, CellIdT>::ToCellId(x, y));
    TEST(fabs(pt.x - x) < 0.0002, (x, y, pt));
    TEST(fabs(pt.y - y) < 0.0001, (x, y, pt));
  }
}
UNIT_TEST(CellId_RuntimeBounds)
{
  using Cell = m2::CellId<>;
  using Converter = CellIdConverter<mercator::Bounds, Cell>;
  m2::RectD const bounds(43.0, 40.0, 45.0, 42.0);
  auto const cell = Converter::ToCellId(43.75, 41.75, bounds).AncestorAtLevel(2);
  TEST_EQUAL(cell.ToString(), "23", ());
  TEST_EQUAL(Converter::GetCellBounds(cell, bounds), m2::RectD(43.5, 41.5, 44.0, 42.0), ());
  TEST_EQUAL(Converter::FromCellId(cell, bounds), m2::PointD(43.75, 41.75), ());
  TEST_EQUAL(Converter::Cover2PointsWithCell(43.6, 41.6, 43.9, 41.9, bounds), cell, ());

  m2::RectD const world(-180.0, -90.0, 180.0, 90.0);
  TEST_EQUAL(Converter::GetCellBounds(Cell::Root(), world), world, ());
  TEST_EQUAL(Converter::ToCellId(-180.0, -90.0, world).AncestorAtLevel(3).ToString(), "000", ());
  TEST_EQUAL(Converter::ToCellId(180.0, -90.0, world).AncestorAtLevel(3).ToString(), "111", ());
  TEST_EQUAL(Converter::ToCellId(-180.0, 90.0, world).AncestorAtLevel(3).ToString(), "222", ());
  TEST_EQUAL(Converter::ToCellId(180.0, 90.0, world).AncestorAtLevel(3).ToString(), "333", ());
}
}  // namespace cell_id_test
