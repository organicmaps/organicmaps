#include "routing/routing_helpers.hpp"

#include "routing/directions_engine.hpp"
#include "routing/fake_feature_ids.hpp"
#include "routing/index_graph_starter.hpp"
#include "routing/route.hpp"
#include "routing/segment.hpp"
#include "routing/world_graph.hpp"

#include "geometry/mercator.hpp"

#include <algorithm>
#include <queue>

namespace routing
{
using namespace traffic;

void FillSegmentInfo(std::vector<double> const & times, std::vector<RouteSegment> & routeSegments)
{
  CHECK_EQUAL(times.size(), routeSegments.size(), ());
  ASSERT(std::is_sorted(times.cbegin(), times.cend()), ());

  if (routeSegments.empty())
    return;

  double routeLengthMeters = 0.0;
  double routeLengthMerc = 0.0;
  for (size_t i = 0; i < routeSegments.size(); ++i)
  {
    if (i > 0)
    {
      auto const & junction = routeSegments[i].GetJunction();
      auto const & prevJunction = routeSegments[i - 1].GetJunction();
      routeLengthMeters += mercator::DistanceOnEarth(junction.GetPoint(), prevJunction.GetPoint());
      routeLengthMerc += junction.GetPoint().Length(prevJunction.GetPoint());
    }

    routeSegments[i].SetDistancesAndTime(routeLengthMeters, routeLengthMerc, times[i]);
  }
}

void ReconstructRoute(DirectionsEngine & engine, IndexRoadGraph const & graph, base::Cancellable const & cancellable,
                      RouteJunctions const & path, geometry::Altitudes const & routeAltitudes,
                      std::vector<double> const & times, Route & route)
{
  if (path.empty())
  {
    LOG(LERROR, ("Can't reconstruct route from an empty list of positions."));
    return;
  }

  CHECK_EQUAL(path.size(), times.size() + 1, ());
  ASSERT_EQUAL(path.size(), routeAltitudes.size(), ());

  std::vector<RouteSegment> routeSegments;
  if (!engine.Generate(graph, path, cancellable, routeSegments))
    return;

  if (cancellable.IsCancelled())
    return;

  FillSegmentInfo(times, routeSegments);
  // The directions engine uses numeric junctions as graph keys. Apply the finished route heights to its output.
  for (size_t i = 0; i < routeSegments.size(); ++i)
    routeSegments[i].SetAltitude(routeAltitudes[i + 1]);
  route.SetRouteSegments(std::move(routeSegments));

  std::vector<m2::PointD> routeGeometry;
  JunctionsToPoints(path, routeGeometry);

  route.SetGeometry(routeGeometry.begin(), routeGeometry.end());

  LOG(LDEBUG, (route.DebugPrintTurns()));
}

Segment ConvertEdgeToSegment(NumMwmIds const & numMwmIds, Edge const & edge)
{
  if (edge.IsFake())
  {
    if (edge.HasRealPart())
      return Segment(kFakeNumMwmId, FakeFeatureIds::kIndexGraphStarterId, edge.GetFakeSegmentId(), true /* forward */);

    return Segment();
  }

  auto const & fID = edge.GetFeatureId();
  NumMwmId const numMwmId = numMwmIds.GetId(fID.m_mwmId.GetInfo()->GetLocalFile().GetCountryFile());

  return Segment(numMwmId, fID.m_index, edge.GetSegId(), edge.IsForward());
}

bool SegmentCrossesRect(m2::Segment2D const & segment, m2::RectD const & rect)
{
  return IsIntersect(segment, rect, 1.0E-6);
}

bool RectCoversPolyline(IRoadGraph::PointWithAltitudeVec const & junctions, m2::RectD const & rect)
{
  if (junctions.empty())
    return false;

  if (junctions.size() == 1)
    return rect.IsPointInside(junctions.front().GetPoint());

  for (auto const & junction : junctions)
    if (rect.IsPointInside(junction.GetPoint()))
      return true;

  // No point of polyline |junctions| lays inside |rect| but may be segments of the polyline
  // cross |rect| borders.
  for (size_t i = 1; i < junctions.size(); ++i)
  {
    m2::Segment2D const polylineSegment(junctions[i - 1].GetPoint(), junctions[i].GetPoint());
    if (SegmentCrossesRect(polylineSegment, rect))
      return true;
  }

  return false;
}

// TODO(AB): Consider using std::unordered_set instead of std::set for better performance.
bool CheckGraphConnectivity(Segment const & start, bool isOutgoing, bool useRoutingOptions, RouteWeight const & time,
                            size_t limit, WorldGraph & graph, std::set<Segment> & marked)
{
  std::queue<Segment> q;
  q.push(start);

  marked.insert(start);

  WorldGraph::SegmentEdgeListT edges;
  while (!q.empty() && marked.size() < limit)
  {
    auto const u = q.front();
    q.pop();

    edges.clear();

    // Note. If |isOutgoing| == true outgoing edges are looked for.
    // If |isOutgoing| == false it's the finish. So ingoing edges are looked for.
    graph.GetEdgeList({u, time}, isOutgoing, useRoutingOptions, true /* useAccessConditional */, edges);
    for (auto const & edge : edges)
    {
      auto const & v = edge.GetTarget();
      if (marked.count(v) == 0)
      {
        q.push(v);
        marked.insert(v);
      }
    }
  }

  return marked.size() >= limit;
}

// AStarLengthChecker ------------------------------------------------------------------------------

AStarLengthChecker::AStarLengthChecker(IndexGraphStarter & starter) : m_starter(starter) {}

bool AStarLengthChecker::operator()(RouteWeight const & weight) const
{
  return m_starter.CheckLength(weight);
}

// AdjustLengthChecker -----------------------------------------------------------------------------

AdjustLengthChecker::AdjustLengthChecker(IndexGraphStarter & starter) : m_starter(starter) {}

bool AdjustLengthChecker::operator()(RouteWeight const & weight) const
{
  // Limit of adjust in seconds.
  double constexpr kAdjustLimitSec = 5 * 60;
  return weight <= RouteWeight(kAdjustLimitSec) && m_starter.CheckLength(weight);
}
}  // namespace routing
