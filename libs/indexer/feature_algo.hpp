#pragma once

#include "geometry/latlon.hpp"
#include "geometry/point2d.hpp"
#include "geometry/rect2d.hpp"

#include <utility>

class FeatureType;

namespace feature
{
m2::PointD GetCenter(FeatureType & f, int scale);
m2::PointD GetCenter(FeatureType & f);

/// @return The point of the feature nearest to the mercator pt, pt itself inside an area, and the distance to it
/// in meters.
std::pair<ms::LatLon, double> GetMinDistanceMetersEx(FeatureType & ft, m2::PointD const & pt);
double GetMinDistanceMeters(FeatureType & ft, m2::PointD const & pt);

double CalcArea(FeatureType & ft);

template <class Iter>
void CalcRect(Iter b, Iter e, m2::RectD & rect)
{
  while (b != e)
    rect.Add(*b++);
}

template <class Cont>
void CalcRect(Cont const & points, m2::RectD & rect)
{
  CalcRect(points.begin(), points.end(), rect);
}
}  // namespace feature
