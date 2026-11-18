#pragma once

#include "geometry/latlon.hpp"
#include "geometry/point2d.hpp"
#include "geometry/rect2d.hpp"

#include "base/math.hpp"

#include <cmath>

namespace mercator
{
// Use to compare/match lat lon coordinates.
static double constexpr kPointEqualityEps = 1e-7;
struct Bounds
{
  static double constexpr kMinX = -180.0;
  static double constexpr kMaxX = 180.0;
  static double constexpr kMinY = -180.0;
  static double constexpr kMaxY = 180.0;
  static double constexpr kRangeX = kMaxX - kMinX;
  static double constexpr kRangeY = kMaxY - kMinY;

  // The denominator is the Earth circumference at the Equator in meters.
  // The value is a bit off for some reason; 40075160 seems to be correct.
  static double constexpr kDegreesInMeter = 360.0 / 40008245.0;
  static double constexpr kMetersInDegree = 40008245.0 / 360.0;

  static m2::RectD FullRect() { return m2::RectD(kMinX, kMinY, kMaxX, kMaxY); }
};

inline bool ValidLon(double d)
{
  return math::Between(-180.0, 180.0, d);
}
inline bool ValidLat(double d)
{
  return math::Between(-90.0, 90.0, d);
}

inline bool ValidX(double d)
{
  return math::Between(Bounds::kMinX, Bounds::kMaxX, d);
}
inline bool ValidY(double d)
{
  return math::Between(Bounds::kMinY, Bounds::kMaxY, d);
}

inline double ClampX(double d)
{
  return math::Clamp(d, Bounds::kMinX, Bounds::kMaxX);
}
inline double ClampY(double d)
{
  return math::Clamp(d, Bounds::kMinY, Bounds::kMaxY);
}

/// Wraps X (longitude) into [-180, 180) via modular arithmetic.
/// Unlike ClampX which snaps to the boundary, WrapX preserves the
/// geographic position across the antimeridian: WrapX(185) = -175.
inline double WrapX(double x)
{
  x = std::remainder(x, 360.0);  // [-180, 180]
  return x == 180.0 ? -180.0 : x;
}

/// Returns the world copy of x (x shifted by whole multiples of 360) nearest to refX,
/// or x itself when it is already within 180 degrees of refX.
inline double NearestWrapX(double x, double refX)
{
  double const dx = x - refX;
  if (dx >= -180.0 && dx <= 180.0)
    return x;
  return refX + std::remainder(dx, 360.0);
}

inline m2::PointD NearestWorldCopy(m2::PointD const & point, double refX)
{
  return {NearestWrapX(point.x, refX), point.y};
}

/// Project onto the short segment across the antimeridian, in the world copy nearest its midpoint.
inline double SegmentProjectionFraction(m2::PointD const & from, m2::PointD const & to, m2::PointD const & point)
{
  auto const direction = NearestWorldCopy(to, from.x) - from;
  auto const squaredLength = direction.SquaredLength();
  if (squaredLength == 0.0)
    return 0.0;
  auto const offset = NearestWorldCopy(point, from.x + 0.5 * direction.x) - from;
  return math::Clamp(m2::DotProduct(offset, direction) / squaredLength, 0.0, 1.0);
}

inline m2::PointD Interpolate(m2::PointD const & from, m2::PointD const & to, double fraction)
{
  if (fraction == 0.0)
    return from;
  if (fraction == 1.0)
    return to;
  return NearestWorldCopy(from + (NearestWorldCopy(to, from.x) - from) * fraction, 0.0);
}

/// Shifts the rect by whole world widths so that its center is within [-180, 180).
/// The result may still cross the antimeridian.
inline m2::RectD WrapRectX(m2::RectD rect)
{
  double const x = rect.Center().x;
  rect.Offset(WrapX(x) - x, 0.0);
  return rect;
}

/// Calls \a fn for the one or two canonical parts (X in [kMinX, kMaxX]) of \a rect.
/// Shifted rectangles are normalized and split at the antimeridian as needed. Widths
/// of at least kRangeX emit one part covering all longitudes. Y is passed through untouched.
/// For narrower rectangles, antimeridian contacts include both representations of the
/// boundary, so an emitted part can have zero width.
template <typename Fn>
void ForEachRectWrapped(m2::RectD const & rect, Fn && fn)
{
  ASSERT(rect.IsValid(), (rect));
  if (rect.SizeX() >= Bounds::kRangeX)
  {
    // At least one world width covers every longitude.
    fn(m2::RectD(Bounds::kMinX, rect.minY(), Bounds::kMaxX, rect.maxY()));
    return;
  }

  auto wrapped = rect;
  if (rect.Center().x < Bounds::kMinX || rect.Center().x > Bounds::kMaxX)
    wrapped = WrapRectX(rect);
  if (wrapped.maxX() >= Bounds::kMaxX)
  {
    // [minX, kMaxX] stays canonical; the part beyond kMaxX wraps to the west.
    fn(m2::RectD(wrapped.minX(), wrapped.minY(), Bounds::kMaxX, wrapped.maxY()));
    fn(m2::RectD(Bounds::kMinX, wrapped.minY(), wrapped.maxX() - Bounds::kRangeX, wrapped.maxY()));
  }
  else if (wrapped.minX() <= Bounds::kMinX)
  {
    // [kMinX, maxX] stays canonical; the part below kMinX wraps to the east.
    fn(m2::RectD(Bounds::kMinX, wrapped.minY(), wrapped.maxX(), wrapped.maxY()));
    fn(m2::RectD(wrapped.minX() + Bounds::kRangeX, wrapped.minY(), Bounds::kMaxX, wrapped.maxY()));
  }
  else
  {
    fn(wrapped);
  }
}

void ClampPoint(m2::PointD & pt);

double YToLat(double y);
double LatToY(double lat);

inline double XToLon(double x)
{
  return x;
}
inline double LonToX(double lon)
{
  return lon;
}

inline double MetersToMercator(double meters)
{
  return meters * Bounds::kDegreesInMeter;
}
/// Bounding rectangle in longitude/latitude degrees; supports latitudes up to the poles.
m2::RectD MetersToLatLon(double lon, double lat, double lonMetersR, double latMetersR);

/// @name Get rect for center point (lon, lat) and dimensions in meters.
/// @return mercator rect.
m2::RectD MetersToXY(double lon, double lat, double lonMetersR, double latMetersR);
inline m2::RectD MetersToXY(double lon, double lat, double metersR)
{
  return MetersToXY(lon, lat, metersR, metersR);
}

m2::RectD RectByCenterXYAndSizeInMeters(double centerX, double centerY, double sizeX, double sizeY);

m2::RectD RectByCenterXYAndSizeInMeters(m2::PointD const & center, double size);

m2::RectD RectByCenterXYAndOffset(m2::PointD const & center, double offset);

m2::PointD GetSmPoint(m2::PointD const & pt, double lonMetersR, double latMetersR);

inline m2::PointD FromLatLon(double lat, double lon)
{
  return m2::PointD(LonToX(lon), LatToY(lat));
}
inline m2::PointD FromLatLon(ms::LatLon const & point)
{
  return FromLatLon(point.m_lat, point.m_lon);
}

inline m2::RectD RectByCenterLatLonAndSizeInMeters(double lat, double lon, double size)
{
  return MetersToXY(lon, lat, size);
}

inline ms::LatLon ToLatLon(m2::PointD const & point)
{
  return {YToLat(point.y), XToLon(point.x)};
}

// These rect overloads keep the same axis convention as the scalar overloads and the rest of
// mercator: X is longitude, Y is latitude. A lat/lon rect therefore reads as the standard
// (West, South, East, North) bbox, and FromLatLon / ToLatLon are exact inverses of each other.
m2::RectD FromLatLon(m2::RectD const & rect);
m2::RectD ToLatLon(m2::RectD const & rect);

/// Calculates distance on Earth in meters between two mercator points.
double DistanceOnEarth(m2::PointD const & p1, m2::PointD const & p2);

/// Calculates area of a triangle on Earth in m² by three mercator points.
double AreaOnEarth(m2::PointD const & p1, m2::PointD const & p2, m2::PointD const & p3);
/// Calculates area on Earth in m².
double AreaOnEarth(m2::RectD const & mercatorRect);
}  // namespace mercator
