#pragma once

#include "routing/road_graph.hpp"
#include "routing/segment.hpp"

#include "geometry/point_with_altitude.hpp"

#include <map>
#include <vector>

namespace routing
{
class MwmDataSource;
class IndexGraphStarter;

class IndexRoadGraph
{
  using RouteJunctions = std::vector<geometry::PointWithAltitude>;

public:
  IndexRoadGraph(IndexGraphStarter & starter, std::vector<Segment> const & segments, RouteJunctions const & junctions,
                 MwmDataSource & dataSource, size_t firstFilteredJunction);

  using EdgeVector = RoadGraphBase::EdgeVector;
  using EdgeListT = RoadGraphBase::EdgeListT;

  void GetEdges(geometry::PointWithAltitude const & junction, size_t routeIndex, bool isOutgoing,
                EdgeListT & edges) const;
  void GetRouteEdges(EdgeVector & edges) const;

  std::vector<Segment> const & GetRouteSegments() const { return m_segments; }

private:
  using SegmentListT = SmallList<Segment>;
  SegmentListT const & GetSegments(geometry::PointWithAltitude const & junction, bool isOutgoing) const;

  size_t const m_firstFilteredJunction;
  MwmDataSource & m_dataSource;
  IndexGraphStarter & m_starter;
  std::vector<Segment> m_segments;
  std::map<geometry::PointWithAltitude, SegmentListT> m_beginToSegment;
  std::map<geometry::PointWithAltitude, SegmentListT> m_endToSegment;
};
}  // namespace routing
