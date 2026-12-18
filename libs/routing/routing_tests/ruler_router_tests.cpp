#include "testing/testing.hpp"

#include "routing/route.hpp"
#include "routing/router_delegate.hpp"
#include "routing/ruler_router.hpp"

#include "geometry/mercator.hpp"

#include <algorithm>
#include <vector>

namespace ruler_router_tests
{
void TestRoute(std::vector<m2::PointD> const & checkpoints, std::vector<m2::PointD> const & expected)
{
  routing::RulerRouter ruler;
  routing::IRouter & router = ruler;
  routing::Checkpoints const points{std::vector<m2::PointD>(checkpoints)};
  routing::RouterDelegate delegate;
  routing::RoutesResult result;
  TEST_EQUAL(router.CalculateRoute(points, m2::PointD::Zero(), false /* adjustToPrevRoute */,
                                   false /* needAlternatives */, delegate, result),
             routing::RouterResultCode::NoError, ());
  TEST(result.IsValid(), ());
  TEST_EQUAL(points.GetPoints(), checkpoints, ());

  // RoutingSession reconstructs the displayed route from its segments and subroutes.
  routing::Route const route(result.GetActive());
  auto const & polyline = route.GetPoly();
  TEST_EQUAL(polyline.GetSize(), expected.size() * 2, ());
  TEST_EQUAL(route.GetRouteSegments().size(), expected.size() * 2 - 1, ());
  TEST_EQUAL(route.GetSubrouteCount(), (expected.size() - 1) * 2, ());

  double distanceMeters = 0.0;
  double distanceMerc = 0.0;
  for (size_t i = 0; i < expected.size(); ++i)
  {
    TEST(polyline.GetPoint(i * 2).EqualDxDy(expected[i], 1e-10), (i, polyline.GetPoints(), expected));
    TEST(polyline.GetPoint(i * 2 + 1).EqualDxDy(expected[i], 1e-10), (i));
    if (i == 0)
      continue;

    distanceMeters += mercator::DistanceOnEarth(checkpoints[i - 1], checkpoints[i]);
    distanceMerc += expected[i - 1].Length(expected[i]);
    for (size_t j = i * 2 - 2; j < i * 2; ++j)
    {
      auto const & attrs = route.GetSubrouteAttrs(j);
      TEST(attrs.GetStart().GetPoint().EqualDxDy(expected[i - 1], 1e-10), (i, j));
      TEST(attrs.GetFinish().GetPoint().EqualDxDy(expected[i], 1e-10), (i, j));
    }
  }
  TEST_ALMOST_EQUAL_ABS(route.GetTotalDistanceMeters(), distanceMeters, 1e-6, ());
  TEST_ALMOST_EQUAL_ABS(route.GetRouteSegments().back().GetDistFromBeginningMerc(), distanceMerc, 1e-10, ());
}

UNIT_TEST(RulerRouter_Antimeridian)
{
  auto const start = mercator::FromLatLon(27.819472, -125.341869);
  auto const finish = mercator::FromLatLon(-27.091016, 179.139597);
  TestRoute({start, finish}, {start, {finish.x - 360.0, finish.y}});
  TestRoute({finish, start}, {finish, {start.x + 360.0, start.y}});
}

UNIT_TEST(RulerRouter_IntermediatePointsAcrossAntimeridian)
{
  TestRoute({{170, 0}, {-170, 10}, {175, 20}, {-175, 30}}, {{170, 0}, {190, 10}, {175, 20}, {185, 30}});
  // Subsequent legs must use the previous unwrapped point, including after a full world turn.
  std::vector<m2::PointD> checkpoints = {{170, 0}, {-170, 10}, {-10, 20}, {150, 30}, {-170, 40}};
  std::vector<m2::PointD> expected = {{170, 0}, {190, 10}, {350, 20}, {510, 30}, {550, 40}};
  TestRoute(checkpoints, expected);
  std::reverse(checkpoints.begin(), checkpoints.end());
  std::reverse(expected.begin(), expected.end());
  for (auto & point : expected)
    point.x -= 720.0;
  TestRoute(checkpoints, expected);
}

UNIT_TEST(RulerRouter_AntimeridianEndpoints)
{
  TestRoute({{180, 0}, {-180, 10}, {179, 20}}, {{180, 0}, {180, 10}, {179, 20}});
  TestRoute({{-180, 0}, {180, 10}, {-179, 20}}, {{-180, 0}, {-180, 10}, {-179, 20}});
}

UNIT_TEST(RulerRouter_UnchangedGeometry)
{
  for (std::vector<m2::PointD> const points : {
           std::vector<m2::PointD>{{-10, 0}, {10, 10}, {10, 10}, {30, 20}},
           std::vector<m2::PointD>{{-170, 0}, {10, 10}, {-170, 20}},
           std::vector<m2::PointD>{{170, 0}, {175, 10}},
       })
  {
    TestRoute(points, points);
  }
}
}  // namespace ruler_router_tests
