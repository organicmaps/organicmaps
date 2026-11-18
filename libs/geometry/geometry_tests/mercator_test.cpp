#include "testing/testing.hpp"

#include "geometry/mercator.hpp"

#include "base/logging.hpp"
#include "base/macros.hpp"
#include "base/math.hpp"

#include <cmath>
#include <vector>

UNIT_TEST(Mercator_Grid)
{
  for (int lat = -85; lat <= 85; ++lat)
  {
    for (int lon = -180; lon <= 180; ++lon)
    {
      double const x = mercator::LonToX(lon);
      double const y = mercator::LatToY(lat);
      double const lat1 = mercator::YToLat(y);
      double const lon1 = mercator::XToLon(x);

      // Normal assumption for any projection.
      TEST_ALMOST_EQUAL_ULPS(static_cast<double>(lat), lat1, ());
      TEST_ALMOST_EQUAL_ULPS(static_cast<double>(lon), lon1, ());

      // x is actually lon unmodified.
      TEST_ALMOST_EQUAL_ULPS(x, static_cast<double>(lon), ());
    }
  }
}

UNIT_TEST(Mercator_DirectInferseF)
{
  double const eps = 0.0000001;
  double lon = 63.45421;
  double x = mercator::LonToX(lon);
  double lon1 = mercator::XToLon(x);
  TEST_LESS(fabs(lon - lon1), eps, ("Too big round error"));
  double lat = 34.28754;
  double y = mercator::LatToY(lat);
  double lat1 = mercator::YToLat(y);
  TEST_LESS(fabs(lat - lat1), eps, ("Too big round error"));
  TEST_LESS(fabs(mercator::Bounds::kMaxX - mercator::Bounds::kMaxY), eps, ("Non-square maxX and maxY"));
  TEST_LESS(fabs(mercator::Bounds::kMinX - mercator::Bounds::kMinY), eps, ("Non-square minX and minY"));
}

UNIT_TEST(Mercator_ErrorToRadius)
{
  double const points[] = {-85.0, -45.0, -10.0, -1.0, -0.003, 0.0, 0.003, 1.0, 10.0, 45.0, 85.0};

  double const error1 = 1.0;    // 1 metre
  double const error10 = 10.0;  // 10 metres

  for (size_t i = 0; i < ARRAY_SIZE(points); ++i)
  {
    for (size_t j = 0; j < ARRAY_SIZE(points); ++j)
    {
      double const lon = points[i];
      double const lat = points[j];
      m2::PointD const mercPoint(mercator::LonToX(lon), mercator::LatToY(lat));

      m2::RectD const radius1 = mercator::MetersToXY(lon, lat, error1);
      TEST(radius1.IsPointInside(mercPoint), (lat, lon));
      TEST(radius1.Center().EqualDxDy(mercPoint, 1.0E-8), ());

      m2::RectD const radius10 = mercator::MetersToXY(lon, lat, error10);
      TEST(radius10.IsPointInside(mercPoint), (lat, lon));
      TEST(radius10.Center().EqualDxDy(mercPoint, 1.0E-8), ());

      TEST_EQUAL(m2::Add(radius10, radius1), radius10, (lat, lon));

      TEST(radius10.IsPointInside(radius1.LeftTop()), (lat, lon));
      TEST(radius10.IsPointInside(radius1.LeftBottom()), (lat, lon));
      TEST(radius10.IsPointInside(radius1.RightTop()), (lat, lon));
      TEST(radius10.IsPointInside(radius1.RightBottom()), (lat, lon));
    }
  }
}

UNIT_TEST(Mercator_Sample1)
{
  LOG(LINFO, (mercator::XToLon(27.531491200000001385), mercator::YToLat(64.392864299248202542)));
}

UNIT_TEST(Mercator_WrapX)
{
  TEST_ALMOST_EQUAL_ABS(mercator::WrapX(185.0), -175.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(mercator::WrapX(-185.0), 175.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(mercator::WrapX(0.0), 0.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(mercator::WrapX(-180.0), -180.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(mercator::WrapX(180.0), -180.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(mercator::WrapX(540.0), -180.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(mercator::WrapX(-540.0), -180.0, 1e-10, ());
}

UNIT_TEST(Mercator_WrapRectX)
{
  auto const test = [](m2::RectD const & rect, m2::RectD const & expected)
  { TEST(m2::IsEqual(mercator::WrapRectX(rect), expected, 1e-10, 1e-10), (rect, expected)); };

  test({-1, -1, 1, 1}, {-1, -1, 1, 1});
  test({359, -1, 361, 1}, {-1, -1, 1, 1});
  test({-361, -1, -359, 1}, {-1, -1, 1, 1});
  test({185, 10, 195, 20}, {-175, 10, -165, 20});
  test({-195, 10, -185, 20}, {165, 10, 175, 20});
  // Crossing rects are kept as is (or shifted to the equivalent copy).
  test({170, -1, 190, 1}, {-190, -1, -170, 1});
  test({-190, -1, -170, 1}, {-190, -1, -170, 1});
  test({500, -1, 560, 1}, {140, -1, 200, 1});
}

UNIT_TEST(Mercator_NearestWrapX)
{
  // No adjustment needed (within 180 of reference).
  TEST_ALMOST_EQUAL_ABS(mercator::NearestWrapX(10.0, 0.0), 10.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(mercator::NearestWrapX(-170.0, -170.0), -170.0, 1e-10, ());

  // Wrap westward: point is > 180 east of reference.
  TEST_ALMOST_EQUAL_ABS(mercator::NearestWrapX(170.0, -20.0), -190.0, 1e-10, ());

  // Wrap eastward: point is > 180 west of reference.
  TEST_ALMOST_EQUAL_ABS(mercator::NearestWrapX(-170.0, 20.0), 190.0, 1e-10, ());

  // Exact 180-degree ties: x is kept when it is within one world width, farther ties resolve to
  // either of the two equidistant copies.
  TEST_ALMOST_EQUAL_ABS(mercator::NearestWrapX(180.0, 0.0), 180.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(mercator::NearestWrapX(-180.0, 0.0), -180.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(std::abs(mercator::NearestWrapX(180.0, -360.0) + 360.0), 180.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(std::abs(mercator::NearestWrapX(-180.0, 360.0) - 360.0), 180.0, 1e-10, ());

  // Extended screen origin (past antimeridian, single wrap).
  TEST_ALMOST_EQUAL_ABS(mercator::NearestWrapX(-175.0, 350.0), 185.0, 1e-10, ());

  // Extended screen origin requiring two wraps.
  TEST_ALMOST_EQUAL_ABS(mercator::NearestWrapX(-170.0, 500.0), 550.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(mercator::NearestWrapX(170.0, -500.0), -550.0, 1e-10, ());

  // Edge case: max normalization range boundary.
  TEST_ALMOST_EQUAL_ABS(mercator::NearestWrapX(-180.0, 540.0), 540.0, 1e-10, ());
  TEST_ALMOST_EQUAL_ABS(mercator::NearestWrapX(180.0, -540.0), -540.0, 1e-10, ());
}

UNIT_TEST(Mercator_ForEachRectWrapped)
{
  auto const parts = [](m2::RectD const & r)
  {
    std::vector<m2::RectD> out;
    mercator::ForEachRectWrapped(r, [&out](m2::RectD const & p) { out.push_back(p); });
    return out;
  };
  double constexpr kEps = 1e-10;

  {  // Canonical: emitted as is.
    auto const p = parts({10, 0, 20, 5});
    TEST_EQUAL(p.size(), 1, ());
    TEST(AlmostEqualAbs(p[0], m2::RectD{10, 0, 20, 5}, kEps), ());
  }
  {  // Crossing the east antimeridian: two canonical halves.
    auto const p = parts({170, 0, 190, 5});
    TEST_EQUAL(p.size(), 2, ());
    TEST(AlmostEqualAbs(p[0], m2::RectD{170, 0, 180, 5}, kEps), ());
    TEST(AlmostEqualAbs(p[1], m2::RectD{-180, 0, -170, 5}, kEps), ());
  }
  {  // Crossing the west antimeridian.
    auto const p = parts({-190, 0, -170, 5});
    TEST_EQUAL(p.size(), 2, ());
    TEST(AlmostEqualAbs(p[0], m2::RectD{-180, 0, -170, 5}, kEps), ());
    TEST(AlmostEqualAbs(p[1], m2::RectD{170, 0, 180, 5}, kEps), ());
  }
  {  // Entirely beyond the west antimeridian: shifted back wholesale.
    auto const p = parts({-210, 11, -204, 25});
    TEST_EQUAL(p.size(), 1, ());
    TEST(AlmostEqualAbs(p[0], m2::RectD{150, 11, 156, 25}, kEps), ());
  }
  {  // Entirely beyond the east antimeridian.
    auto const p = parts({185, 0, 195, 5});
    TEST_EQUAL(p.size(), 1, ());
    TEST(AlmostEqualAbs(p[0], m2::RectD{-175, 0, -165, 5}, kEps), ());
  }
  {  // Crossing after two eastward world wraps.
    auto const p = parts({890, 0, 910, 5});
    TEST_EQUAL(p.size(), 2, ());
    TEST(AlmostEqualAbs(p[0], m2::RectD{-180, 0, -170, 5}, kEps), ());
    TEST(AlmostEqualAbs(p[1], m2::RectD{170, 0, 180, 5}, kEps), ());
  }
  {  // Entirely beyond several westward world wraps.
    auto const p = parts({-895, 0, -885, 5});
    TEST_EQUAL(p.size(), 1, ());
    TEST(AlmostEqualAbs(p[0], m2::RectD{-175, 0, -165, 5}, kEps), ());
  }
  {  // Wider than the world: covers every longitude once.
    auto const p = parts({-540, 0, 540, 5});
    TEST_EQUAL(p.size(), 1, ());
    TEST(AlmostEqualAbs(p[0], m2::RectD{-180, 0, 180, 5}, kEps), ());
  }
}

UNIT_TEST(Mercator_ForEachRectWrapped_CanonicalCoverage)
{
  for (auto const & rect :
       {m2::RectD(-10, 0, 10, 2), m2::RectD(170, 0, 190, 2), m2::RectD(-190, 0, -170, 2), m2::RectD(184, 0, 193, 2),
        m2::RectD(-225, 0, -204, 2), m2::RectD(530, 0, 550, 2), m2::RectD(-180, 0, 180, 2),
        m2::RectD(-180.000001, 0, 180.000001, 2), m2::RectD(-720, 0, 720, 2), m2::RectD(180, 0, 180, 2),
        m2::RectD(-180, 0, -180, 2), m2::RectD(170, 0, 180, 2), m2::RectD(-180, 0, -170, 2), m2::RectD(540, 0, 540, 2),
        m2::RectD(-540, 0, -540, 2)})
  {
    std::vector<m2::RectD> parts;
    mercator::ForEachRectWrapped(rect, [&](m2::RectD const & part)
    {
      TEST(part.IsValid(), (rect, part));
      TEST_GREATER_OR_EQUAL(part.minX(), -180.0, (rect, part));
      TEST_LESS_OR_EQUAL(part.maxX(), 180.0, (rect, part));
      parts.push_back(part);
    });
    TEST(!parts.empty() && parts.size() <= 2, (rect));
    for (double x : {-180.0, -179.5, -175.0, -170.0, -165.0, -10.0, 0.0, 10.0, 170.0, 175.0, 179.5, 180.0})
    {
      for (double y : {-1.0, 0.0, 1.0, 2.0, 3.0})
      {
        bool expected = false, actual = false;
        for (int copy = -3; copy <= 3; ++copy)
          expected |= rect.IsPointInside({x + copy * 360.0, y});
        for (auto const & part : parts)
          actual |= part.IsPointInside({x, y});
        TEST_EQUAL(actual, expected, (rect, x, y));
      }
    }
  }
}

UNIT_TEST(Mercator_RectFromToLatLon)
{
  double const eps = 1e-9;

  // West, South, East, North.
  double const west = 16.9, south = 58.8, east = 33.8, north = 70.6;

  m2::RectD const mercRect(mercator::FromLatLon(south, west), mercator::FromLatLon(north, east));

  // ToLatLon yields a lat/lon rect in (West, South, East, North) order: X = lon, Y = lat.
  m2::RectD const llRect = mercator::ToLatLon(mercRect);
  TEST_ALMOST_EQUAL_ABS(llRect.minX(), west, eps, ());
  TEST_ALMOST_EQUAL_ABS(llRect.minY(), south, eps, ());
  TEST_ALMOST_EQUAL_ABS(llRect.maxX(), east, eps, ());
  TEST_ALMOST_EQUAL_ABS(llRect.maxY(), north, eps, ());

  // FromLatLon is the exact inverse of ToLatLon: the round-trip returns the initial mercator rect.
  m2::RectD const backToMerc = mercator::FromLatLon(llRect);
  TEST_ALMOST_EQUAL_ABS(backToMerc.minX(), mercRect.minX(), eps, ());
  TEST_ALMOST_EQUAL_ABS(backToMerc.minY(), mercRect.minY(), eps, ());
  TEST_ALMOST_EQUAL_ABS(backToMerc.maxX(), mercRect.maxX(), eps, ());
  TEST_ALMOST_EQUAL_ABS(backToMerc.maxY(), mercRect.maxY(), eps, ());
}

UNIT_TEST(Mercator_NearestWrapX_NeverHangs)
{
  using mercator::NearestWrapX;

  // Huge magnitudes stay next to refX while doubles can still resolve 360-degree steps.
  for (double const v : {1e12, -1e12})
  {
    TEST_LESS_OR_EQUAL(std::abs(NearestWrapX(v, 0.0)), 180.0, (v));
    TEST_LESS_OR_EQUAL(std::abs(NearestWrapX(0.0, v) - v), 180.0, (v));
  }
  for (double const v : {1e18, -1e18})
  {
    TEST(math::is_finite(NearestWrapX(v, 0.0)), (v));
    TEST(math::is_finite(NearestWrapX(0.0, v)), (v));
  }

  // Many world widths away.
  TEST_ALMOST_EQUAL_ABS(NearestWrapX(170.0, 35830.0), 35810.0, 1e-9, ());
  TEST_ALMOST_EQUAL_ABS(NearestWrapX(-170.0, -35830.0), -35810.0, 1e-9, ());
}

UNIT_TEST(Mercator_MetersToLatLon)
{
  auto const equator = mercator::MetersToLatLon(0.0, 0.0, 1000.0, 1000.0);
  TEST(equator.IsPointInside({0.0, 0.0}), (equator));
  TEST_ALMOST_EQUAL_ABS(equator.maxY(), 0.008998, 1e-6, ());
  TEST_ALMOST_EQUAL_ABS(equator.minX(), -equator.maxX(), 1e-12, ());

  // This bound stays in degrees even beyond the supported Mercator latitude.
  auto const polar = mercator::MetersToLatLon(20.0, 89.999, 1000.0, 1000.0);
  TEST(polar.IsPointInside({20.0, 89.999}), (polar));
  TEST_EQUAL(polar.maxY(), 90.0, ());
  TEST_LESS(polar.minY(), 89.999, ());

  auto const dateline = mercator::MetersToLatLon(179.999, 0.0, 1000.0, 1000.0);
  TEST_GREATER(dateline.maxX(), 180.0, ());
  TEST_LESS(dateline.minX(), 179.999, ());
}
