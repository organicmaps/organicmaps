#include "indexer/feature_algo.hpp"
#include "indexer/feature.hpp"

#include "geometry/algorithm.hpp"
#include "geometry/distance_on_sphere.hpp"
#include "geometry/mercator.hpp"
#include "geometry/parametrized_segment.hpp"
#include "geometry/triangle2d.hpp"

#include <limits>

namespace feature
{
/// @returns point on a feature that is the closest to f.GetLimitRect().Center().
/// It is used by many entities in the core. Do not modify it's
/// logic unless you really-really know what you are doing.
m2::PointD GetCenter(FeatureType & f, int scale)
{
  GeomType const type = f.GetGeomType();
  switch (type)
  {
  case GeomType::Point:
  {
    return f.GetCenter();
  }
  /// @todo cache calculated area and line centers, as calculation could be quite heavy for big features (and
  /// involves geometry reading) and a center could be requested multiple times during e.g. search, PP opening, etc.
  case GeomType::Line:
  {
    m2::CalculatePolyLineCenter doCalc;
    f.ForEachPoint(doCalc, scale);
    return doCalc.GetResult();
  }
  default:
  {
    ASSERT_EQUAL(type, GeomType::Area, ());
    m2::CalculatePointOnSurface doCalc(f.GetLimitRect(scale));
    f.ForEachTriangle(doCalc, scale);
    return doCalc.GetResult();
  }
  }
}

m2::PointD GetCenter(FeatureType & f)
{
  return GetCenter(f, FeatureType::BEST_GEOMETRY);
}

std::pair<ms::LatLon, double> GetMinDistanceMetersEx(FeatureType & ft, m2::PointD const & pt)
{
  // The points go to the sphere once: pt for all the distances, and a point of the feature for its distance and
  // for the result.
  auto const ptLL = mercator::ToLatLon(pt);
  std::pair<ms::LatLon, double> res(ptLL, std::numeric_limits<double>::max());
  auto updateDistanceFn = [&](m2::PointD const & p)
  {
    auto const ll = mercator::ToLatLon(p);
    double const d = ms::DistanceOnEarth(ll, ptLL);
    if (d < res.second)
      res = {ll, d};
  };

  GeomType const type = ft.GetGeomType();
  switch (type)
  {
  case GeomType::Point: updateDistanceFn(ft.GetCenter()); break;

  case GeomType::Line:
  {
    ft.ParseGeometry(FeatureType::BEST_GEOMETRY);
    size_t const count = ft.GetPointsCount();
    for (size_t i = 1; i < count; ++i)
    {
      m2::ParametrizedSegment<m2::PointD> segment(ft.GetPoint(i - 1), ft.GetPoint(i));
      updateDistanceFn(segment.ClosestPointTo(pt));
    }
    break;
  }

  default:
    ASSERT_EQUAL(type, GeomType::Area, ());
    ft.ForEachTriangle([&](m2::PointD const & p1, m2::PointD const & p2, m2::PointD const & p3)
    {
      if (res.second == 0.0)
        return;

      if (m2::IsPointInsideTriangle(pt, p1, p2, p3))
      {
        res = {ptLL, 0.0};
        return;
      }

      auto fn = [&](m2::PointD const & x1, m2::PointD const & x2)
      {
        m2::ParametrizedSegment<m2::PointD> const segment(x1, x2);
        updateDistanceFn(segment.ClosestPointTo(pt));
      };

      fn(p1, p2);
      fn(p2, p3);
      fn(p3, p1);
    }, FeatureType::BEST_GEOMETRY);
    break;
  }

  return res;
}

double GetMinDistanceMeters(FeatureType & ft, m2::PointD const & pt)
{
  return GetMinDistanceMetersEx(ft, pt).second;
}

double CalcArea(FeatureType & ft)
{
  double area = 0;
  if (ft.GetGeomType() == GeomType::Area)
  {
    ft.ForEachTriangle([&area](m2::PointD const & p1, m2::PointD const & p2, m2::PointD const & p3)
    { area += m2::GetTriangleArea(p1, p2, p3); }, FeatureType::BEST_GEOMETRY);
  }
  return area;
}
}  // namespace feature
