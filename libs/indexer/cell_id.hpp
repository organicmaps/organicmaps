#pragma once

#include "geometry/cellid.hpp"
#include "geometry/mercator.hpp"
#include "geometry/rect2d.hpp"

#include "base/assert.hpp"

#include <cstdint>
#include <utility>

using RectId = m2::CellId<19>;

// 24 is enough to have cell size < 2.5m * 2.5m for world.
constexpr int kGeoObjectsDepthLevels = 24;

// Cell size < 40m * 40m for world is good for regions.
constexpr int kRegionsDepthLevels = 20;

template <typename Bounds, typename CellId>
class CellIdConverter
{
public:
  static double XToCellIdX(double x, m2::RectD const & bounds = Bounds::FullRect())
  {
    return (x - bounds.minX()) / StepX(bounds);
  }
  static double YToCellIdY(double y, m2::RectD const & bounds = Bounds::FullRect())
  {
    return (y - bounds.minY()) / StepY(bounds);
  }

  static double CellIdXToX(double x, m2::RectD const & bounds = Bounds::FullRect())
  {
    return x * StepX(bounds) + bounds.minX();
  }
  static double CellIdYToY(double y, m2::RectD const & bounds = Bounds::FullRect())
  {
    return y * StepY(bounds) + bounds.minY();
  }

  static CellId ToCellId(double x, double y, m2::RectD const & bounds = Bounds::FullRect())
  {
    uint32_t const ix = static_cast<uint32_t>(XToCellIdX(x, bounds));
    uint32_t const iy = static_cast<uint32_t>(YToCellIdY(y, bounds));
    CellId id = CellId::FromXY(ix, iy, CellId::DEPTH_LEVELS - 1);
#if 0  // DEBUG
    std::pair<uint32_t, uint32_t> ixy = id.XY();
    ASSERT(Abs(ixy.first  - ix) <= 1, (x, y, id, ixy));
    ASSERT(Abs(ixy.second - iy) <= 1, (x, y, id, ixy));
    CoordT minX, minY, maxX, maxY;
    GetCellBounds(id, minX, minY, maxX, maxY, bounds);
    ASSERT(minX <= x && x <= maxX, (x, y, id, minX, minY, maxX, maxY));
    ASSERT(minY <= y && y <= maxY, (x, y, id, minX, minY, maxX, maxY));
#endif
    return id;
  }

  static CellId Cover2PointsWithCell(double x1, double y1, double x2, double y2,
                                     m2::RectD const & bounds = Bounds::FullRect())
  {
    CellId id1 = ToCellId(x1, y1, bounds);
    CellId id2 = ToCellId(x2, y2, bounds);
    while (id1 != id2)
    {
      id1 = id1.Parent();
      id2 = id2.Parent();
    }
#if 0  // DEBUG
    double minX, minY, maxX, maxY;
    GetCellBounds(id1, minX, minY, maxX, maxY, bounds);
    ASSERT(math::Between(minX, maxX, x1), (x1, minX, maxX));
    ASSERT(math::Between(minX, maxX, x2), (x2, minX, maxX));
    ASSERT(math::Between(minY, maxY, y1), (y1, minY, maxY));
    ASSERT(math::Between(minY, maxY, y2), (y2, minY, maxY));
#endif
    return id1;
  }

  static m2::PointD FromCellId(CellId id, m2::RectD const & bounds = Bounds::FullRect())
  {
    std::pair<uint32_t, uint32_t> const xy = id.XY();
    return m2::PointD(CellIdXToX(xy.first, bounds), CellIdYToY(xy.second, bounds));
  }

  static void GetCellBounds(CellId id, double & minX, double & minY, double & maxX, double & maxY,
                            m2::RectD const & bounds = Bounds::FullRect())
  {
    std::pair<uint32_t, uint32_t> const xy = id.XY();
    uint32_t const r = id.Radius();
    minX = (xy.first - r) * StepX(bounds) + bounds.minX();
    maxX = (xy.first + r) * StepX(bounds) + bounds.minX();
    minY = (xy.second - r) * StepY(bounds) + bounds.minY();
    maxY = (xy.second + r) * StepY(bounds) + bounds.minY();
  }

  static m2::RectD GetCellBounds(CellId id, m2::RectD const & bounds = Bounds::FullRect())
  {
    double minX, minY, maxX, maxY;
    GetCellBounds(id, minX, minY, maxX, maxY, bounds);
    return {minX, minY, maxX, maxY};
  }

private:
  static double StepX(m2::RectD const & bounds) { return bounds.SizeX() / CellId::MAX_COORD; }

  static double StepY(m2::RectD const & bounds) { return bounds.SizeY() / CellId::MAX_COORD; }
};
