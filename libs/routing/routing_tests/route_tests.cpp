#include "testing/testing.hpp"

#include "routing/route.hpp"
#include "routing/routing_helpers.hpp"
#include "routing/turns.hpp"

#include "routing/routing_tests/tools.hpp"

#include "platform/location.hpp"

#include "geometry/mercator.hpp"
#include "geometry/point2d.hpp"
#include "geometry/point_with_altitude.hpp"

#include <string>
#include <vector>

namespace route_tests
{
using namespace routing;
using namespace std;

// For all test geometry: geometry[0] == geometry[1], since info about 1st point will be lost.
static vector<m2::PointD> const kTestGeometry = {{0, 0}, {0, 0}, {1, 1}, {1, 2}, {1, 3}, {1, 4}};
static vector<Segment> const kTestSegments = {
    {0, 0, 0, true}, {0, 0, 1, true}, {0, 0, 2, true}, {0, 0, 3, true}, {0, 0, 4, true}};
static vector<turns::TurnItem> const kTestTurns({turns::TurnItem(1, turns::CarDirection::None),
                                                 turns::TurnItem(2, turns::CarDirection::TurnLeft),
                                                 turns::TurnItem(3, turns::CarDirection::TurnRight),
                                                 turns::TurnItem(4, turns::CarDirection::None),
                                                 turns::TurnItem(5, turns::CarDirection::ReachedYourDestination)});
static vector<double> const kTestTimes = {0.0, 7.0, 10.0, 19.0, 20.0};
static vector<RouteSegment::RoadNameInfo> const kTestNames = {{"Street0"}, {"Street1"}, {"Street2"}, {""}, {"Street3"}};

void GetTestRouteSegments(vector<m2::PointD> const & routePoints, vector<turns::TurnItem> const & turns,
                          vector<RouteSegment::RoadNameInfo> const & streets, vector<double> const & times,
                          vector<RouteSegment> & routeSegments)
{
  RouteSegmentsFrom({}, routePoints, turns, streets, routeSegments);
  FillSegmentInfo(kTestTimes, routeSegments);
}

location::GpsInfo GetGps(double x, double y)
{
  location::GpsInfo info;
  info.m_latitude = mercator::YToLat(y);
  info.m_longitude = mercator::XToLon(x);
  info.m_horizontalAccuracy = 2;
  return info;
}

vector<vector<Segment>> const GetSegments()
{
  auto const segmentsAllReal = kTestSegments;
  vector<Segment> const segmentsAllFake = {{kFakeNumMwmId, 0, 0, true},
                                           {kFakeNumMwmId, 0, 1, true},
                                           {kFakeNumMwmId, 0, 2, true},
                                           {kFakeNumMwmId, 0, 3, true},
                                           {kFakeNumMwmId, 0, 4, true}};
  vector<Segment> const segmentsFakeHeadAndTail = {
      {kFakeNumMwmId, 0, 0, true}, {0, 0, 1, true}, {0, 0, 2, true}, {0, 0, 3, true}, {kFakeNumMwmId, 0, 4, true}};
  return {segmentsAllReal, segmentsFakeHeadAndTail, segmentsAllFake};
}

UNIT_TEST(RouteAltitudeProfileIncludesFirstNonemptySubrouteStart)
{
  geometry::PointWithAltitude const finish({19.001, 0}, 110);
  geometry::PointWithAltitude const passed({18.999, 0}, geometry::kInvalidAltitude);
  Route route;
  m2::PointD const points[] = {{19, 0}, finish.GetPoint()};
  route.SetGeometry(std::begin(points), std::end(points));
  vector<RouteSegment> segments;
  segments.emplace_back(Segment(), turns::TurnItem(), finish, RouteSegment::RoadNameInfo{});
  route.SetRouteSegments(std::move(segments));

  for (auto const altitude : {geometry::kInvalidAltitude, geometry::Altitude{0}})
  {
    geometry::PointWithAltitude const start({19, 0}, altitude);
    route.SetSubroutes(vector<Route::SubrouteAttrs>{{passed, start, 0, 0}, {start, finish, 0, 1}}, 1);
    TEST(route.IsValid(), ());
    TEST_EQUAL(route.HaveAltitudes(), altitude == 0, ());
    geometry::Altitudes altitudes;
    route.GetAltitudes(altitudes);
    TEST_EQUAL(altitudes, (geometry::Altitudes{altitude, 110}), ());
  }
}

UNIT_TEST(FinshRouteOnSomeDistanceToTheFinishPointTest)
{
  for (auto const vehicleType : {VehicleType::Car, VehicleType::Bicycle, VehicleType::Pedestrian, VehicleType::Transit})
  {
    auto const settings = GetRoutingSettings(vehicleType);
    for (auto const & segments : GetSegments())
    {
      Route route;
      route.SetRoutingSettings(settings);

      vector<RouteSegment> routeSegments;
      RouteSegmentsFrom(segments, kTestGeometry, kTestTurns, {}, routeSegments);
      FillSegmentInfo(kTestTimes, routeSegments);
      route.SetRouteSegments(std::move(routeSegments));

      route.SetGeometry(kTestGeometry.begin(), kTestGeometry.end());
      route.SetSubroutes(vector<Route::SubrouteAttrs>(
          {Route::SubrouteAttrs(geometry::PointWithAltitude(kTestGeometry.front(), geometry::kDefaultAltitudeMeters),
                                geometry::PointWithAltitude(kTestGeometry.back(), geometry::kDefaultAltitudeMeters), 0,
                                kTestSegments.size())}));

      // The route should be finished at some distance to the finish point.
      double const distToFinish = settings.m_finishToleranceM;

      route.MoveIterator(GetGps(kTestGeometry.back().x, kTestGeometry.back().y - 0.1));
      TEST(!route.IsSubroutePassed(0), ());
      TEST_GREATER(route.GetCurrentDistanceToEndMeters(), distToFinish, ());

      route.MoveIterator(GetGps(kTestGeometry.back().x, kTestGeometry.back().y - 0.02));
      TEST(!route.IsSubroutePassed(0), ());
      TEST_GREATER(route.GetCurrentDistanceToEndMeters(), distToFinish, ());

      // Finish tolerance value for cars is greater then for other vehicle types.
      // The iterator for other types should be moved closer to the finish point.
      if (vehicleType == VehicleType::Car)
        route.MoveIterator(GetGps(kTestGeometry.back().x, kTestGeometry.back().y - 0.00014));
      else
        route.MoveIterator(GetGps(kTestGeometry.back().x, kTestGeometry.back().y - 0.00011));

      TEST(route.IsSubroutePassed(0), ());
      TEST_LESS(route.GetCurrentDistanceToEndMeters(), distToFinish, ());
    }
  }
}

UNIT_TEST(DistanceAndTimeToCurrentTurnTest)
{
  // |curTurn.m_index| is an index of the point of |curTurn| at polyline |route.m_poly|.

  Route route;
  vector<RouteSegment> routeSegments;
  GetTestRouteSegments(kTestGeometry, kTestTurns, {}, kTestTimes, routeSegments);
  route.SetGeometry(kTestGeometry.begin(), kTestGeometry.end());
  vector<turns::TurnItem> turns(kTestTurns);

  route.SetRouteSegments(std::move(routeSegments));

  double distance;
  turns::TurnItem turn;

  {
    // Initial point.
    auto pos = kTestGeometry[0];

    route.GetNearestTurn(distance, turn);
    size_t currentTurnIndex = 2;  // Turn with m_index == 1 is None.
    TEST_ALMOST_EQUAL_ABS(distance, mercator::DistanceOnEarth(pos, kTestGeometry[currentTurnIndex]), 0.1, ());
    TEST_EQUAL(turn, kTestTurns[currentTurnIndex - 1], ());

    double timePassed = 0;

    double time = route.GetCurrentTimeToEndSec();
    TEST_ALMOST_EQUAL_ABS(time, kTestTimes[4] - timePassed, 0.1, ());

    time = route.GetCurrentTimeToNearestTurnSec();
    TEST_ALMOST_EQUAL_ABS(time, kTestTimes[currentTurnIndex - 1] - timePassed, 0.1, ());
  }
  {
    // Move between points 1 and 2.
    auto const pos = (kTestGeometry[1] + kTestGeometry[2]) / 2;
    route.MoveIterator(GetGps(pos.x, pos.y));

    route.GetNearestTurn(distance, turn);
    size_t const currentTurnIndex = 2;
    TEST_ALMOST_EQUAL_ABS(distance, mercator::DistanceOnEarth(pos, kTestGeometry[currentTurnIndex]), 0.1, ());
    TEST_EQUAL(turn, kTestTurns[currentTurnIndex - 1], ());

    double const timePassed = (kTestTimes[1 - 1] + kTestTimes[2 - 1]) / 2;

    double time = route.GetCurrentTimeToEndSec();
    TEST_ALMOST_EQUAL_ABS(time, kTestTimes[4] - timePassed, 0.1, ());

    time = route.GetCurrentTimeToNearestTurnSec();
    TEST_ALMOST_EQUAL_ABS(time, kTestTimes[currentTurnIndex - 1] - timePassed, 0.1, ());
  }
  {
    // Move between points 2 and 3.
    auto const pos = kTestGeometry[2] * 0.8 + kTestGeometry[3] * 0.2;
    route.MoveIterator(GetGps(pos.x, pos.y));

    route.GetNearestTurn(distance, turn);
    size_t const currentTurnIndex = 3;
    TEST_ALMOST_EQUAL_ABS(distance, mercator::DistanceOnEarth(pos, kTestGeometry[currentTurnIndex]), 0.1, ());
    TEST_EQUAL(turn, kTestTurns[currentTurnIndex - 1], ());

    double const timePassed = 0.8 * kTestTimes[2 - 1] + 0.2 * kTestTimes[3 - 1];

    double time = route.GetCurrentTimeToEndSec();
    TEST_ALMOST_EQUAL_ABS(time, kTestTimes[4] - timePassed, 0.1, ());

    time = route.GetCurrentTimeToNearestTurnSec();
    TEST_ALMOST_EQUAL_ABS(time, kTestTimes[currentTurnIndex - 1] - timePassed, 0.1, ());
  }
  {
    // Move between points 3 and 4.
    auto const pos = kTestGeometry[3] * 0.3 + kTestGeometry[4] * 0.7;
    route.MoveIterator(GetGps(pos.x, pos.y));

    route.GetNearestTurn(distance, turn);
    size_t const currentTurnIndex = 5;  // Turn with m_index == 4 is None.
    TEST_ALMOST_EQUAL_ABS(distance, mercator::DistanceOnEarth(pos, kTestGeometry[currentTurnIndex]), 0.1, ());
    TEST_EQUAL(turn, kTestTurns[currentTurnIndex - 1], ());

    double const timePassed = 0.3 * kTestTimes[3 - 1] + 0.7 * kTestTimes[4 - 1];

    double time = route.GetCurrentTimeToEndSec();
    TEST_ALMOST_EQUAL_ABS(time, kTestTimes[4] - timePassed, 0.1, ());

    time = route.GetCurrentTimeToNearestTurnSec();
    TEST_ALMOST_EQUAL_ABS(time, kTestTimes[currentTurnIndex - 1] - timePassed, 0.1, ());
  }
}

UNIT_TEST(NextTurnTest)
{
  Route route;
  vector<RouteSegment> routeSegments;
  GetTestRouteSegments(kTestGeometry, kTestTurns, {}, {}, routeSegments);
  route.SetRouteSegments(std::move(routeSegments));
  route.SetGeometry(kTestGeometry.begin(), kTestGeometry.end());

  double distance, nextDistance;
  turns::TurnItem turn, nextTurn;

  {
    // Initial point.
    size_t const currentTurnIndex = 2;  // Turn with m_index == 1 is None.
    route.GetNearestTurn(distance, turn);
    TEST_EQUAL(turn, kTestTurns[currentTurnIndex - 1], ());

    size_t const nextTurnIndex = 3;
    route.GetNextTurn(nextDistance, nextTurn);
    TEST_EQUAL(nextTurn, kTestTurns[nextTurnIndex - 1], ());
  }
  {
    // Move between points 1 and 2.
    auto const pos = (kTestGeometry[1] + kTestGeometry[2]) / 2;
    route.MoveIterator(GetGps(pos.x, pos.y));

    size_t const currentTurnIndex = 2;
    route.GetNearestTurn(distance, turn);
    TEST_EQUAL(turn, kTestTurns[currentTurnIndex - 1], ());

    size_t const nextTurnIndex = 3;
    route.GetNextTurn(nextDistance, nextTurn);
    TEST_EQUAL(nextTurn, kTestTurns[nextTurnIndex - 1], ());
  }
  {
    // Move between points 3 and 4.
    auto const pos = (kTestGeometry[3] + kTestGeometry[4]) / 2;
    route.MoveIterator(GetGps(pos.x, pos.y));

    size_t const currentTurnIndex = 5;  // Turn with m_index == 4 is None.
    route.GetNearestTurn(distance, turn);
    TEST_EQUAL(turn, kTestTurns[currentTurnIndex - 1], ());

    // nextTurn is absent.
    route.GetNextTurn(nextDistance, nextTurn);
    TEST_EQUAL(nextTurn, turns::TurnItem(), ());
  }
}

UNIT_TEST(NextTurnsTest)
{
  Route route;
  route.SetGeometry(kTestGeometry.begin(), kTestGeometry.end());
  vector<RouteSegment> routeSegments;
  GetTestRouteSegments(kTestGeometry, kTestTurns, {}, {}, routeSegments);
  route.SetRouteSegments(std::move(routeSegments));

  vector<turns::TurnItem> turns(kTestTurns);
  vector<turns::TurnItemDist> turnsDist;

  {
    // Initial point.
    auto const pos = kTestGeometry[0];

    size_t const currentTurnIndex = 2;  // Turn with m_index == 1 is None.
    size_t const nextTurnIndex = 3;
    TEST(route.GetNextTurns(turnsDist), ());
    TEST_EQUAL(turnsDist.size(), 2, ());
    double const firstSegLenM = mercator::DistanceOnEarth(pos, kTestGeometry[currentTurnIndex]);
    double const secondSegLenM =
        mercator::DistanceOnEarth(kTestGeometry[currentTurnIndex], kTestGeometry[nextTurnIndex]);
    TEST_EQUAL(turnsDist[0].m_turnItem, kTestTurns[currentTurnIndex - 1], ());
    TEST_EQUAL(turnsDist[1].m_turnItem, kTestTurns[nextTurnIndex - 1], ());
    TEST_ALMOST_EQUAL_ABS(turnsDist[0].m_distMeters, firstSegLenM, 0.1, ());
    TEST_ALMOST_EQUAL_ABS(turnsDist[1].m_distMeters, firstSegLenM + secondSegLenM, 0.1, ());
  }
  {
    // Move between points 1 and 2.
    auto const pos = (kTestGeometry[1] + kTestGeometry[2]) / 2;
    route.MoveIterator(GetGps(pos.x, pos.y));

    size_t const currentTurnIndex = 2;
    size_t const nextTurnIndex = 3;
    TEST(route.GetNextTurns(turnsDist), ());
    TEST_EQUAL(turnsDist.size(), 2, ());
    double const firstSegLenM = mercator::DistanceOnEarth(pos, kTestGeometry[currentTurnIndex]);
    double const secondSegLenM =
        mercator::DistanceOnEarth(kTestGeometry[currentTurnIndex], kTestGeometry[nextTurnIndex]);
    TEST_EQUAL(turnsDist[0].m_turnItem, kTestTurns[currentTurnIndex - 1], ());
    TEST_EQUAL(turnsDist[1].m_turnItem, kTestTurns[nextTurnIndex - 1], ());
    TEST_ALMOST_EQUAL_ABS(turnsDist[0].m_distMeters, firstSegLenM, 0.1, ());
    TEST_ALMOST_EQUAL_ABS(turnsDist[1].m_distMeters, firstSegLenM + secondSegLenM, 0.1, ());
  }
  {
    // Move between points 2 and 3.
    auto const pos = (kTestGeometry[2] + kTestGeometry[3]) / 2;
    route.MoveIterator(GetGps(pos.x, pos.y));

    size_t const currentTurnIndex = 3;
    size_t const nextTurnIndex = 5;  // Turn with m_index == 4 is None.
    TEST(route.GetNextTurns(turnsDist), ());
    TEST_EQUAL(turnsDist.size(), 2, ());
    double const firstSegLenM = mercator::DistanceOnEarth(pos, kTestGeometry[currentTurnIndex]);
    double const secondSegLenM =
        mercator::DistanceOnEarth(kTestGeometry[currentTurnIndex], kTestGeometry[nextTurnIndex]);
    TEST_EQUAL(turnsDist[0].m_turnItem, kTestTurns[currentTurnIndex - 1], ());
    TEST_EQUAL(turnsDist[1].m_turnItem, kTestTurns[nextTurnIndex - 1], ());
    TEST_ALMOST_EQUAL_ABS(turnsDist[0].m_distMeters, firstSegLenM, 0.1, ());
    TEST_ALMOST_EQUAL_ABS(turnsDist[1].m_distMeters, firstSegLenM + secondSegLenM, 0.1, ());
  }
  {
    // Move between points 3 and 4.
    auto const pos = (kTestGeometry[3] + kTestGeometry[4]) / 2;
    route.MoveIterator(GetGps(pos.x, pos.y));

    size_t const currentTurnIndex = 5;  // Turn with m_index == 4 is None.
    // nextTurn is absent.
    TEST(route.GetNextTurns(turnsDist), ());
    double const firstSegLenM = mercator::DistanceOnEarth(pos, kTestGeometry[currentTurnIndex]);
    TEST_EQUAL(turnsDist[0].m_turnItem, kTestTurns[currentTurnIndex - 1], ());
    TEST_ALMOST_EQUAL_ABS(turnsDist[0].m_distMeters, firstSegLenM, 0.1, ());
  }
}

//   0.0002          *--------*
//                   |        |
//                   |        |
//        Finish     |        |
//   0.0001  *----------------*
//                   |
//                   |
//                   |
//        0          * Start
//           0  0.0001    0.0002
//
UNIT_TEST(SelfIntersectedRouteMatchingTest)
{
  vector<m2::PointD> const kRouteGeometry = {{0.0001, 0.0},    {0.0001, 0.0},    {0.0001, 0.0002},
                                             {0.0002, 0.0002}, {0.0002, 0.0001}, {0.0, 0.0001}};
  double constexpr kRoundingErrorMeters = 0.001;

  Route route;
  route.SetGeometry(kRouteGeometry.begin(), kRouteGeometry.end());

  vector<RouteSegment> routeSegments;
  GetTestRouteSegments(kRouteGeometry, {}, {}, {}, routeSegments);
  route.SetRouteSegments(std::move(routeSegments));

  auto const testMachedPos =
      [&](location::GpsInfo const & pos, location::GpsInfo const & expectedMatchingPos, size_t expectedIndexInRoute)
  {
    location::RouteMatchingInfo routeMatchingInfo;
    route.MoveIterator(pos);
    location::GpsInfo matchedPos = pos;
    route.MatchLocationToRoute(matchedPos, routeMatchingInfo);
    TEST_LESS(mercator::DistanceOnEarth(m2::PointD(matchedPos.m_latitude, matchedPos.m_longitude),
                                        m2::PointD(expectedMatchingPos.m_latitude, expectedMatchingPos.m_longitude)),
              kRoundingErrorMeters, ());
    TEST_EQUAL(max(size_t(1), routeMatchingInfo.GetIndexInRoute()), expectedIndexInRoute, ());
  };

  // Moving along the route from start point.
  location::GpsInfo const pos1(GetGps(0.0001, 0.0));
  testMachedPos(pos1, pos1, 1 /* expectedIndexInRoute */);
  location::GpsInfo const pos2(GetGps(0.0001, 0.00005));
  testMachedPos(pos2, pos2, 1 /* expectedIndexInRoute */);

  // Moving around the self intersection and checking that position is matched to the first segment of the route.
  location::GpsInfo const selfIntersectionPos(GetGps(0.0001, 0.0001));
  location::GpsInfo const pos3(GetGps(0.00005, 0.0001));
  testMachedPos(pos3, selfIntersectionPos, 1 /* expectedIndexInRoute */);
  location::GpsInfo const pos4(GetGps(0.00015, 0.0001));
  testMachedPos(pos4, selfIntersectionPos, 1 /* expectedIndexInRoute */);

  // Continue moving along the route.
  location::GpsInfo const pos5(GetGps(0.00011, 0.0002));
  testMachedPos(pos5, pos5, 2 /* expectedIndexInRoute */);
  location::GpsInfo const pos6(GetGps(0.0002, 0.00019));
  testMachedPos(pos6, pos6, 3 /* expectedIndexInRoute */);
  location::GpsInfo const pos7(GetGps(0.00019, 0.0001));
  testMachedPos(pos7, pos7, 4 /* expectedIndexInRoute */);

  // Moving around the self intersection and checking that position is matched to the last segment of the route.
  location::GpsInfo const pos8(GetGps(0.0001, 0.00005));
  testMachedPos(pos8, selfIntersectionPos, 4 /* expectedIndexInRoute */);
  location::GpsInfo const pos9(GetGps(0.0001, 0.00015));
  testMachedPos(pos9, selfIntersectionPos, 4 /* expectedIndexInRoute */);
}

UNIT_TEST(RouteNameTest)
{
  Route route;

  route.SetGeometry(kTestGeometry.begin(), kTestGeometry.end());
  vector<RouteSegment> routeSegments;
  GetTestRouteSegments(kTestGeometry, kTestTurns, kTestNames, {}, routeSegments);
  route.SetRouteSegments(std::move(routeSegments));

  RouteSegment::RoadNameInfo roadNameInfo;
  route.GetCurrentStreetName(roadNameInfo);
  TEST_EQUAL(roadNameInfo.m_name, "Street0", (roadNameInfo.m_name));

  route.GetClosestStreetNameAfterIdx(1, roadNameInfo);
  TEST_EQUAL(roadNameInfo.m_name, "Street1", (roadNameInfo.m_name));

  route.GetClosestStreetNameAfterIdx(2, roadNameInfo);
  TEST_EQUAL(roadNameInfo.m_name, "Street2", (roadNameInfo.m_name));

  route.GetClosestStreetNameAfterIdx(3, roadNameInfo);
  TEST_EQUAL(roadNameInfo.m_name, "Street3", (roadNameInfo.m_name));

  route.GetClosestStreetNameAfterIdx(4, roadNameInfo);
  TEST_EQUAL(roadNameInfo.m_name, "Street3", (roadNameInfo.m_name));

  location::GpsInfo const pos(GetGps(1.0, 2.0));
  route.MoveIterator(pos);
  route.GetCurrentStreetName(roadNameInfo);
  TEST_EQUAL(roadNameInfo.m_name, "Street2", (roadNameInfo.m_name));
}

// Builds a Route whose junctions sit at the given path points along the equator. |path[0]| must
// equal |path[1]| per FillSegmentInfo's convention (segment 0 carries dist=0). One Segment per
// (path.size()-1).
Route MakeRoute(vector<m2::PointD> const & path, vector<Segment> const & segments)
{
  CHECK_EQUAL(path.size(), segments.size() + 1, ());
  Route r;
  vector<RouteSegment> segs;
  RouteSegmentsFrom(segments, path, {}, {}, segs);
  FillSegmentInfo(vector<double>(segments.size(), 0.0), segs);
  r.SetRouteSegments(std::move(segs));
  r.SetSubroutes(vector<Route::SubrouteAttrs>{Route::SubrouteAttrs(
      geometry::PointWithAltitude(path.front(), geometry::kDefaultAltitudeMeters),
      geometry::PointWithAltitude(path.back(), geometry::kDefaultAltitudeMeters), 0, segments.size())});
  return r;
}

UNIT_TEST(RouteBase_PromoteWithLeadingEmptySubroute)
{
  m2::PointD const oldStart = {0, 0};
  m2::PointD const routeStart = {0.01, 0};
  m2::PointD const checkpoint = {0.011, 0};
  m2::PointD const finish = {0.012, 0};
  vector<m2::PointD> const path = {routeStart, routeStart, checkpoint, checkpoint, finish};
  vector<Segment> segments;
  for (uint32_t i = 0; i < path.size() - 1; ++i)
    segments.emplace_back(0, 0, i, true);

  auto source = MakeRoute(path, segments);
  auto const withAltitude = [](m2::PointD const & point)
  { return geometry::PointWithAltitude(point, geometry::kDefaultAltitudeMeters); };
  // Rebuilds retain passed checkpoints as empty subroutes. Advancing once more changes currentIdx
  // without removing the earlier route segments, so neither front() nor currentIdx is the geometry origin.
  source.SetSubroutes(
      vector<Route::SubrouteAttrs>{{withAltitude(oldStart), withAltitude(routeStart), 0, 0},
                                   {withAltitude(routeStart), withAltitude(checkpoint), 0, 2},
                                   {withAltitude(checkpoint), withAltitude(finish), 2, segments.size()}},
      2);

  Route route(static_cast<RouteBase const &>(source));
  TEST_EQUAL(route.GetCurrentSubrouteIdx(), 2, ());
  TEST(route.IsSubroutePassed(0), ());
  TEST(route.MoveIterator(GetGps(checkpoint.x, checkpoint.y)), ());
  TEST(!route.IsSubroutePassed(2), ());
  TEST_EQUAL(route.GetPoly().GetPoints(), path, (route.GetPoly().GetPoints()));

  vector<m2::PointD> points;
  source.ForEachPoint([&points](geometry::PointWithAltitude const & point) { points.push_back(point.GetPoint()); });
  TEST_EQUAL(points, path, (points));
  auto const midpoint = source.GetMidpoint(0, 0);
  TEST_EQUAL(midpoint, routeStart, (midpoint));
}

// 10 unit-length segments along the equator with junctions at (0..9, 0). The first FillSegmentInfo
// segment carries dist=0 (the path convention duplicates path[0]==path[1]) so the total geodesic
// length is 9 deg of longitude. The midpoint by distance lands at the (4.5, 0) interpolation
// between junctions (4, 0) and (5, 0).
UNIT_TEST(RouteBase_GetMidpoint_Whole)
{
  vector<m2::PointD> path = {{0, 0}, {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0}, {8, 0}, {9, 0}};
  vector<Segment> segs;
  for (uint32_t i = 0; i < 10; ++i)
    segs.emplace_back(0, 0, i, true);

  auto const route = MakeRoute(path, segs);
  auto const mid = route.GetMidpoint();
  TEST_ALMOST_EQUAL_ABS(mid.x, 4.5, 1e-6, (mid));
  TEST_ALMOST_EQUAL_ABS(mid.y, 0.0, 1e-6, (mid));
}

// Subrange [3, 6] covers segments whose junctions span x = 3..6 (with the run start at segment 3's
// "previous junction" = (2, 0)). Midpoint by distance falls at (4, 0).
UNIT_TEST(RouteBase_GetMidpoint_Subrange)
{
  vector<m2::PointD> path = {{0, 0}, {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 0}, {7, 0}, {8, 0}, {9, 0}};
  vector<Segment> segs;
  for (uint32_t i = 0; i < 10; ++i)
    segs.emplace_back(0, 0, i, true);

  auto const route = MakeRoute(path, segs);
  auto const mid = route.GetMidpoint(3, 6);
  TEST_ALMOST_EQUAL_ABS(mid.x, 4.0, 1e-6, (mid));
  TEST_ALMOST_EQUAL_ABS(mid.y, 0.0, 1e-6, (mid));
}

// Same featureId set on both sides → every segment matches → no divergence → nullopt.
UNIT_TEST(RouteBase_FindMaxDiffMidpoint_NoDiff)
{
  vector<m2::PointD> path = {{0, 0}, {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}};
  vector<Segment> segs;
  for (uint32_t i = 0; i < 5; ++i)
    segs.emplace_back(0, 0, i, true);

  auto const route = MakeRoute(path, segs);
  TEST(!route.FindMaxDiffMidpoint(route).has_value(), ());
}

// 60-segment route; only segments [30, 31] genuinely diverge (a detour via (30, 0.5) on another
// feature) → ~2.2/59 ≈ 3.8% of total length, below the 5% gate that FindMaxDiffMidpoint
// applies. The diverging segments are real (not fake), so the rejection is purely on the
// threshold.
UNIT_TEST(RouteBase_FindMaxDiffMidpoint_BelowThreshold)
{
  size_t constexpr kN = 60;
  vector<m2::PointD> originPath;
  originPath.reserve(kN + 1);
  originPath.push_back({0, 0});
  for (size_t i = 0; i < kN; ++i)
    originPath.push_back({static_cast<double>(i), 0});
  vector<m2::PointD> altPath = originPath;
  altPath[kN / 2 + 1] = {static_cast<double>(kN / 2), 0.5};
  vector<Segment> originSegs;
  vector<Segment> altSegs;
  for (uint32_t i = 0; i < kN; ++i)
  {
    originSegs.emplace_back(0, 0, i, true);
    altSegs.emplace_back(0, (i == kN / 2 || i == kN / 2 + 1) ? 1 : 0, i, true);
  }
  auto const altRoute = MakeRoute(altPath, altSegs);
  auto const originRoute = MakeRoute(originPath, originSegs);

  TEST(!altRoute.FindMaxDiffMidpoint(originRoute).has_value(), ());
}

// 10 segments; segments [3..6] form a genuine detour via y = 1 on featureId 1 instead of
// following the origin along y = 0. Diff fraction ≈ 4.8/9.8 ≈ 49%, well above the 5% gate. The
// single diff run is [3, 6], whose midpoint by distance lands at (4, 1).
UNIT_TEST(RouteBase_FindMaxDiffMidpoint_AboveThreshold)
{
  vector<m2::PointD> originPath = {{0, 0}, {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0},
                                   {5, 0}, {6, 0}, {7, 0}, {8, 0}, {9, 0}};
  vector<m2::PointD> altPath = {{0, 0}, {0, 0}, {1, 0}, {2, 0}, {3, 1}, {4, 1}, {5, 1}, {6, 0}, {7, 0}, {8, 0}, {9, 0}};
  vector<Segment> originSegs;
  vector<Segment> altSegs;
  for (uint32_t i = 0; i < 10; ++i)
  {
    originSegs.emplace_back(0, 0, i, true);
    altSegs.emplace_back(0, (i >= 3 && i <= 6) ? 1 : 0, i, true);
  }
  auto const altRoute = MakeRoute(altPath, altSegs);
  auto const originRoute = MakeRoute(originPath, originSegs);

  auto const mid = altRoute.FindMaxDiffMidpoint(originRoute);
  TEST(mid.has_value(), ());
  TEST_ALMOST_EQUAL_ABS(mid->x, 4.0, 1e-2, (*mid));
  TEST_ALMOST_EQUAL_ABS(mid->y, 1.0, 1e-2, (*mid));
}

// A road on the border of two adjacent maps is stored in both .mwm files: segments [0..3] of the
// alternative are the same geometry as the origin's, but under another mwmId/featureId (with its
// own segment indices). They must count as shared — in both comparison directions — even though
// they cover ~3/9 of the route, well above the 5% gate. Segment 0 is included so the route
// start point takes part in the geometry match.
UNIT_TEST(RouteBase_FindMaxDiffMidpoint_CrossMwmTwins)
{
  vector<m2::PointD> path = {{10, 5}, {10, 5}, {11, 5}, {12, 5}, {13, 5}, {14, 5},
                             {15, 5}, {16, 5}, {17, 5}, {18, 5}, {19, 5}};
  vector<Segment> originSegs;
  vector<Segment> altSegs;
  for (uint32_t i = 0; i < 10; ++i)
  {
    originSegs.emplace_back(0, 0, i, true);
    if (i <= 3)
      altSegs.emplace_back(1, 7, i, true);
    else
      altSegs.emplace_back(0, 0, i, true);
  }
  auto const altRoute = MakeRoute(path, altSegs);
  auto const originRoute = MakeRoute(path, originSegs);

  TEST(!altRoute.FindMaxDiffMidpoint(originRoute).has_value(), ());
  TEST(!originRoute.FindMaxDiffMidpoint(altRoute).has_value(), ());
}

// Cross-map twins [2..4] plus a genuine detour [6..8]: the 5% gate applies to the detour alone
// and the midpoint lands on the detour, not on the shared border stretch.
UNIT_TEST(RouteBase_FindMaxDiffMidpoint_CrossMwmTwinsPlusDetour)
{
  vector<m2::PointD> originPath = {{0, 0}, {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0},
                                   {5, 0}, {6, 0}, {7, 0}, {8, 0}, {9, 0}};
  vector<m2::PointD> altPath = {{0, 0}, {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}, {5, 0}, {6, 1}, {7, 1}, {8, 0}, {9, 0}};
  vector<Segment> originSegs;
  vector<Segment> altSegs;
  for (uint32_t i = 0; i < 10; ++i)
  {
    originSegs.emplace_back(0, 0, i, true);
    if (i >= 2 && i <= 4)
      altSegs.emplace_back(1, 7, i - 2, true);
    else if (i >= 6 && i <= 8)
      altSegs.emplace_back(0, 1, i, true);
    else
      altSegs.emplace_back(0, 0, i, true);
  }
  auto const altRoute = MakeRoute(altPath, altSegs);
  auto const originRoute = MakeRoute(originPath, originSegs);

  auto const mid = altRoute.FindMaxDiffMidpoint(originRoute);
  TEST(mid.has_value(), ());
  TEST_ALMOST_EQUAL_ABS(mid->x, 6.5, 1e-2, (*mid));
  TEST_ALMOST_EQUAL_ABS(mid->y, 1.0, 1e-2, (*mid));

  auto const originMid = originRoute.FindMaxDiffMidpoint(altRoute);
  TEST(originMid.has_value(), ());
  TEST_ALMOST_EQUAL_ABS(originMid->x, 6.5, 1e-2, (*originMid));
  TEST_ALMOST_EQUAL_ABS(originMid->y, 0.0, 1e-2, (*originMid));
}

// A distinct parallel road ~100 m away (0.001 mercator units) must stay distinguishable: exact
// endpoint matching is not a proximity tolerance.
UNIT_TEST(RouteBase_FindMaxDiffMidpoint_ParallelRoad)
{
  vector<m2::PointD> originPath = {{0, 0}, {0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0},
                                   {5, 0}, {6, 0}, {7, 0}, {8, 0}, {9, 0}};
  vector<m2::PointD> altPath = {{0, 0},     {0, 0},     {1, 0}, {2, 0}, {3, 0.001}, {4, 0.001},
                                {5, 0.001}, {6, 0.001}, {7, 0}, {8, 0}, {9, 0}};
  vector<Segment> originSegs;
  vector<Segment> altSegs;
  for (uint32_t i = 0; i < 10; ++i)
  {
    originSegs.emplace_back(0, 0, i, true);
    altSegs.emplace_back(0, (i >= 3 && i <= 6) ? 1 : 0, i, true);
  }
  auto const altRoute = MakeRoute(altPath, altSegs);
  auto const originRoute = MakeRoute(originPath, originSegs);

  auto const mid = altRoute.FindMaxDiffMidpoint(originRoute);
  TEST(mid.has_value(), ());
  TEST_ALMOST_EQUAL_ABS(mid->y, 0.001, 1e-4, (*mid));
}
}  // namespace route_tests
