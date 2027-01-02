#include "routing/index_graph_starter.hpp"

#include "routing/fake_edges_container.hpp"
#include "routing/regions_sparse_graph.hpp"
#include "routing/transit_world_graph.hpp"

#include "routing_common/num_mwm_id.hpp"

#include "coding/point_coding.hpp"

#include "geometry/distance_on_sphere.hpp"

#include <algorithm>
#include <map>

namespace routing
{
// static
void IndexGraphStarter::CheckValidRoute(std::vector<Segment> const & segments)
{
  // Valid route contains at least 3 segments:
  // start fake, finish fake and at least one normal nearest segment.
  CHECK_GREATER_OR_EQUAL(segments.size(), 3, ());
  CHECK(IsFakeSegment(segments.front()), ());
  CHECK(IsFakeSegment(segments.back()), ());
}

IndexGraphStarter::IndexGraphStarter(FakeEnding const & startEnding, FakeEnding const & finishEnding,
                                     uint32_t fakeNumerationStart, bool strictForward, WorldGraph & graph)
  : m_graph(graph)
  , m_fakeNumerationStart(fakeNumerationStart)
{
  AddEnding(startEnding, finishEnding, true /* isStart */, strictForward);
  AddEnding(finishEnding, startEnding, false /* isStart */, false /* strictForward */);
  m_otherEndings.reserve(2);
  m_otherEndings.push_back(startEnding);
  m_otherEndings.push_back(finishEnding);

  auto const startPoint = GetPoint(GetStartSegment(), false /* front */);
  auto const finishPoint = GetPoint(GetFinishSegment(), true /* front */);
  m_startToFinishDistanceM = ms::DistanceOnEarth(startPoint, finishPoint);
}

void IndexGraphStarter::Append(FakeEdgesContainer const & container)
{
  m_finish = container.m_finish;
  m_fake.Append(container.m_fake);

  // It's important to calculate distance after m_fake.Append() because
  // we don't have finish segment in fake graph before m_fake.Append().
  auto const startPoint = GetPoint(GetStartSegment(), false /* front */);
  auto const finishPoint = GetPoint(GetFinishSegment(), true /* front */);
  m_startToFinishDistanceM = ms::DistanceOnEarth(startPoint, finishPoint);
  m_fakeNumerationStart += container.m_fake.GetSize();
}

void IndexGraphStarter::SetGuides(GuidesGraph const & guides)
{
  m_guides = guides;
}

void IndexGraphStarter::SetRegionsGraphMode(std::shared_ptr<RegionsSparseGraph> regionsSparseGraph)
{
  m_regionsGraph = std::move(regionsSparseGraph);
  m_graph.SetRegionsGraphMode(true);
}

LatLonWithAltitude const & IndexGraphStarter::GetStartJunction() const
{
  auto const & startSegment = GetStartSegment();
  return m_fake.GetVertex(startSegment).GetJunctionFrom();
}

LatLonWithAltitude const & IndexGraphStarter::GetFinishJunction() const
{
  auto const & finishSegment = GetFinishSegment();
  return m_fake.GetVertex(finishSegment).GetJunctionTo();
}

bool IndexGraphStarter::ConvertToReal(Segment & segment) const
{
  return IsFakeSegment(segment) ? m_fake.FindReal(segment, segment) : true;
}

LatLonWithAltitude const & IndexGraphStarter::GetJunction(Segment const & segment, bool front) const
{
  if (IsRegionsGraphMode() && !IsFakeSegment(segment))
    return m_regionsGraph->GetJunction(segment, front);

  if (IsGuidesSegment(segment))
    return m_guides.GetJunction(segment, front);

  if (!IsFakeSegment(segment))
    return m_graph.GetJunction(segment, front);

  auto const & vertex = m_fake.GetVertex(segment);
  return front ? vertex.GetJunctionTo() : vertex.GetJunctionFrom();
}

LatLonWithAltitude const & IndexGraphStarter::GetRouteJunction(std::vector<Segment> const & segments,
                                                               size_t pointIndex) const
{
  CHECK(!segments.empty(), ());
  CHECK_LESS_OR_EQUAL(pointIndex, segments.size(),
                      ("Point with index", pointIndex, "does not exist in route with size", segments.size()));
  if (pointIndex == segments.size())
    return GetJunction(segments[pointIndex - 1], true /* front */);
  return GetJunction(segments[pointIndex], false);
}

ms::LatLon IndexGraphStarter::GetPoint(Segment const & segment, bool front) const
{
  return GetJunction(segment, front).GetLatLon();
}

bool IndexGraphStarter::IsRoutingOptionsGood(Segment const & segment) const
{
  return m_graph.IsRoutingOptionsGood(segment);
}

RoutingOptions IndexGraphStarter::GetRoutingOptions(Segment const & segment) const
{
  if (segment.IsRealSegment())
    return m_graph.GetRoutingOptions(segment);

  Segment real;
  if (!m_fake.FindReal(segment, real))
    return {};

  return m_graph.GetRoutingOptions(real);
}

std::set<NumMwmId> IndexGraphStarter::GetMwms() const
{
  std::set<NumMwmId> mwms;
  mwms.insert(m_start.m_mwmIds.begin(), m_start.m_mwmIds.end());
  mwms.insert(m_finish.m_mwmIds.begin(), m_finish.m_mwmIds.end());
  return mwms;
}

bool IndexGraphStarter::CheckLength(RouteWeight const & weight)
{
  return m_graph.CheckLength(weight, m_startToFinishDistanceM);
}

void IndexGraphStarter::GetEdgesList(astar::VertexData<Vertex, Weight> const & vertexData, bool isOutgoing,
                                     bool useAccessConditional, EdgeListT & edges) const
{
  edges.clear();
  CHECK_NOT_EQUAL(m_graph.GetMode(), WorldGraphMode::LeapsOnly, ());

  auto const & segment = vertexData.m_vertex;
  // Weight used only when isOutgoing = false for passing to m_guides and placing to |edges|.
  RouteWeight ingoingSegmentWeight;
  if (!isOutgoing)
    ingoingSegmentWeight = CalcSegmentWeight(segment, EdgeEstimator::Purpose::Weight);

  bool const isFake = IsFakeSegment(segment);
  if (isFake)
  {
    Segment real;
    // A road part can continue onto the network only at the end reached by this search.
    if (m_fake.FindReal(segment, real) && GetJunction(segment, isOutgoing) == GetJunction(real, isOutgoing))
    {
      if (IsGuidesSegment(real))
      {
        m_guides.GetEdgeList(real, isOutgoing, edges, ingoingSegmentWeight);
      }
      else if (IsRegionsGraphMode())
      {
        m_regionsGraph->GetEdgeList(real, isOutgoing, edges, GetJunction(segment, true /* front */).GetLatLon());
      }
      else
      {
        astar::VertexData const replacedFakeSegment(real, vertexData.m_realDistance);
        m_graph.GetEdgeList(replacedFakeSegment, isOutgoing, true /* useRoutingOptions */, useAccessConditional, edges);
        if (!isOutgoing)
        {
          // Each edge has priced the whole segment or its border twin.
          double const fraction = GetSegmentLengthFraction(*this, segment, real);
          for (auto & edge : edges)
            edge = SegmentEdge(edge.GetTarget(), edge.GetWeightComponents().ForSegmentFraction(fraction));
        }
      }
    }
  }
  else if (IsGuidesSegment(segment))
  {
    m_guides.GetEdgeList(segment, isOutgoing, edges, ingoingSegmentWeight);
  }
  else if (IsRegionsGraphMode())
  {
    m_regionsGraph->GetEdgeList(segment, isOutgoing, edges, GetJunction(segment, true /* front */).GetLatLon());
  }
  else
  {
    m_graph.GetEdgeList(vertexData, isOutgoing, true /* useRoutingOptions */, useAccessConditional, edges);
  }

  // A direct gate connection has one endpoint in each graph. Both search directions must see it.
  if (isFake || FakeFeatureIds::IsTransitFeature(segment.GetFeatureId()))
    for (auto const & s : m_fake.GetEdges(segment, isOutgoing))
      edges.emplace_back(s, isOutgoing ? CalcSegmentWeight(s, EdgeEstimator::Purpose::Weight) : ingoingSegmentWeight);

  AddFakeEdges(segment, isOutgoing, edges);
}

RouteWeight IndexGraphStarter::CalcGuidesSegmentWeight(Segment const & segment, EdgeEstimator::Purpose purpose) const
{
  if (purpose == EdgeEstimator::Purpose::Weight)
    return m_guides.CalcSegmentWeight(segment);

  auto [from, to] = m_guides.GetFromTo(segment);
  return m_graph.CalcOffroadWeight(from.GetLatLon(), to.GetLatLon(), purpose);
}

RouteWeight IndexGraphStarter::CalcSegmentWeight(Segment const & segment, EdgeEstimator::Purpose purpose) const
{
  if (IsGuidesSegment(segment))
    return CalcGuidesSegmentWeight(segment, purpose);

  if (IsRegionsGraphMode() && !IsFakeSegment(segment))
    return m_regionsGraph->CalcSegmentWeight(segment);

  if (!IsFakeSegment(segment))
    return m_graph.CalcSegmentWeight(segment, purpose);

  auto const & vertex = m_fake.GetVertex(segment);
  Segment real;
  if (m_fake.FindReal(segment, real))
  {
    if (IsRegionsGraphMode())
      return RouteWeight(ms::DistanceOnEarth(vertex.GetPointFrom(), vertex.GetPointTo()));

    auto const weight =
        IsGuidesSegment(real) ? CalcGuidesSegmentWeight(real, purpose) : m_graph.CalcSegmentWeight(real, purpose);
    return GetSegmentLengthFraction(*this, segment, real) * weight;
  }

  return m_graph.CalcOffroadWeight(vertex.GetPointFrom(), vertex.GetPointTo(), purpose);
}

RouteWeight IndexGraphStarter::CalcRouteEdgeWeight(Segment const & from, Segment const & to) const
{
  EdgeListT edges;
  GetEdgesList(from, true /* isOutgoing */, edges);
  for (auto const & edge : edges)
    if (edge.GetTarget() == to)
      return edge.GetWeight();

  return CalcSegmentWeight(to, EdgeEstimator::Purpose::Weight);
}

double IndexGraphStarter::CalculateETA(Segment const & from, Segment const & to, time_t arrivalTime) const
{
  if (IsFakeSegment(from) || IsFakeSegment(to))
    return CalculateETAWithoutPenalty(to);

  if (IsGuidesSegment(from) || IsGuidesSegment(to))
  {
    double res = 0.0;
    if (IsGuidesSegment(from))
      res += CalcGuidesSegmentWeight(from, EdgeEstimator::Purpose::ETA).GetWeight();
    else
      res += CalculateETAWithoutPenalty(from);

    if (IsGuidesSegment(to))
      res += CalcGuidesSegmentWeight(to, EdgeEstimator::Purpose::ETA).GetWeight();
    else
      res += CalculateETAWithoutPenalty(to);

    return res;
  }

  if (IsRegionsGraphMode())
    return m_regionsGraph->CalcSegmentWeight(from).GetWeight() + m_regionsGraph->CalcSegmentWeight(to).GetWeight();

  return m_graph.CalculateETA(from, to, arrivalTime);
}

double IndexGraphStarter::CalculateETAWithoutPenalty(Segment const & segment) const
{
  if (IsFakeSegment(segment))
    return CalcSegmentWeight(segment, EdgeEstimator::Purpose::ETA).GetWeight();

  if (IsGuidesSegment(segment))
    return CalcGuidesSegmentWeight(segment, EdgeEstimator::Purpose::ETA).GetWeight();

  if (IsRegionsGraphMode())
    return m_regionsGraph->CalcSegmentWeight(segment).GetWeight();

  return m_graph.CalculateETAWithoutPenalty(segment);
}

void IndexGraphStarter::AddEnding(FakeEnding const & thisEnding)
{
  std::map<Segment, std::vector<LatLonWithAltitude>> otherSegments;
  for (auto const & ending : m_otherEndings)
  {
    for (auto const & p : ending.m_projections)
    {
      otherSegments[p.m_segment].push_back(p.m_junction);
      otherSegments[p.m_segment.GetReversed()].push_back(p.m_junction);
    }
  }

  // Add pure fake vertex
  auto const fakeSegment = GetFakeSegmentAndIncr();
  FakeVertex fakeVertex(kFakeNumMwmId, thisEnding.m_originJunction, thisEnding.m_originJunction,
                        FakeVertex::Type::PureFake);
  m_fake.AddStandaloneVertex(fakeSegment, fakeVertex);
  for (auto const & projection : thisEnding.m_projections)
  {
    // Several guide connections can share the same road. Split it at the first projection from the back.
    LatLonWithAltitude const * other = nullptr;
    if (auto const it = otherSegments.find(projection.m_segment); it != otherSegments.end())
    {
      auto const & back = projection.m_segmentBack.GetLatLon();
      other = &*std::ranges::min_element(
          it->second, {}, [&](auto const & junction) { return ms::DistanceOnEarth(back, junction.GetLatLon()); });
    }

    for (bool const isStart : {true, false})
      AddProjection(fakeSegment, projection, other, isStart, !projection.m_isOneWay);
  }

  m_otherEndings.push_back(thisEnding);
}

Segment IndexGraphStarter::AddProjection(Segment const & endpoint, Projection const & projection,
                                         LatLonWithAltitude const * other, bool isStart, bool allowBackward)
{
  auto const & origin = m_fake.GetVertex(endpoint).GetJunctionFrom();
  auto const & road = projection.m_segment;
  auto const & point = projection.m_junction;
  auto const segment = GetFakeSegmentAndIncr();
  FakeVertex const vertex(road.GetMwmId(), isStart ? origin : point, isStart ? point : origin,
                          FakeVertex::Type::PureFake);
  m_fake.AddVertex(endpoint, segment, vertex, isStart /* isOutgoing */, false /* isPartOfReal */, {} /* realSegment */);

  // Two projections on the same segment can connect directly without visiting a junction.
  auto const * front = &projection.m_segmentFront;
  auto const * back = &projection.m_segmentBack;
  if (other)
  {
    auto const toPoint = ms::DistanceOnEarth(back->GetLatLon(), point.GetLatLon());
    auto const toOther = ms::DistanceOnEarth(back->GetLatLon(), other->GetLatLon());
    if (toPoint <= toOther)
      front = other;
    if (toOther <= toPoint)
      back = other;
  }

  AddPartOfReal(segment, road, point, isStart ? *front : *back, isStart);
  if (allowBackward)
    AddPartOfReal(segment, road.GetReversed(), point, isStart ? *back : *front, isStart);
  return segment;
}

Segment IndexGraphStarter::AddPartOfReal(Segment const & projectionSegment, Segment const & road,
                                         LatLonWithAltitude const & projection, LatLonWithAltitude const & other,
                                         bool isStart)
{
  FakeVertex const part(road.GetMwmId(), isStart ? projection : other, isStart ? other : projection,
                        FakeVertex::Type::PartOfReal);
  // At a gate on a bend, both directions can have the same zero-length geometry.
  for (auto const & segment : m_fake.GetFake(road))
  {
    if (m_fake.GetVertex(segment) == part)
    {
      m_fake.AddConnection(isStart ? projectionSegment : segment, isStart ? segment : projectionSegment);
      return segment;
    }
  }
  auto const segment = GetFakeSegmentAndIncr();
  m_fake.AddVertex(projectionSegment, segment, part, isStart /* isOutgoing */, true /* isPartOfReal */, road);
  return segment;
}

void IndexGraphStarter::AddEnding(FakeEnding const & thisEnding, FakeEnding const & otherEnding, bool isStart,
                                  bool strictForward)
{
  std::map<Segment, LatLonWithAltitude> otherSegments;
  for (auto const & p : otherEnding.m_projections)
  {
    otherSegments[p.m_segment] = p.m_junction;
    otherSegments[p.m_segment.GetReversed()] = p.m_junction;
  }

  auto & ending = isStart ? m_start : m_finish;
  auto const fakeSegment = GetFakeSegmentAndIncr();
  ending.m_id = fakeSegment.GetSegmentIdx();
  FakeVertex fakeVertex(kFakeNumMwmId, thisEnding.m_originJunction, thisEnding.m_originJunction,
                        FakeVertex::Type::PureFake);
  m_fake.AddStandaloneVertex(fakeSegment, fakeVertex);
  auto * const transitWorld = dynamic_cast<TransitWorldGraph *>(&m_graph);
  for (auto const & projection : thisEnding.m_projections)
  {
    auto const & road = projection.m_segment;
    auto const & point = projection.m_junction;
    ending.m_mwmIds.insert(road.GetMwmId());

    auto const it = otherSegments.find(road);
    auto const * other = it == otherSegments.end() ? nullptr : &it->second;
    bool const allowBackward = !strictForward && !projection.m_isOneWay;
    auto const projectionSegment = AddProjection(fakeSegment, projection, other, isStart, allowBackward);

    if (!transitWorld || IsGuidesSegment(road))
      continue;

    // A gate between junctions is reached along the road from the checkpoint's own projection.
    auto const & transit = transitWorld->GetTransitGraph(road.GetMwmId());
    for (auto const & gate : transit.GetGateProjections(road, isStart /* isEnter */))
    {
      auto const & gatePoint = transit.GetJunction(gate, !isStart /* front */);
      auto const & back = projection.m_segmentBack.GetLatLon();
      auto const toPoint = ms::DistanceOnEarth(back, point.GetLatLon());
      auto const toGate = ms::DistanceOnEarth(back, gatePoint.GetLatLon());
      bool const forward = isStart ? toPoint <= toGate : toGate <= toPoint;
      if (!forward && !allowBackward)
        continue;

      auto const part =
          AddPartOfReal(projectionSegment, forward ? road : road.GetReversed(), point, gatePoint, isStart);
      m_fake.AddOuterConnection(isStart ? part : gate, isStart ? gate : part);
    }
  }
}

void IndexGraphStarter::ConnectLoopToGuideSegments(FakeVertex const & loop, Segment const & realSegment,
                                                   LatLonWithAltitude realFrom, LatLonWithAltitude realTo,
                                                   std::vector<std::pair<FakeVertex, Segment>> const & partsOfReal)
{
  m_fake.ConnectLoopToGuideSegments(loop, realSegment, realFrom, realTo, partsOfReal);
}

HighwayCategory IndexGraphStarter::GetHighwayCategory(Segment const & seg) const
{
  ASSERT(!IsFakeSegment(seg), (seg));

  auto const hwType = m_graph.GetIndexGraph(seg.GetMwmId()).GetRoadGeometry(seg.GetFeatureId()).GetHighwayType();
  // E.g. highway=path with motorcar=yes.
  if (!hwType)
    return HighwayCategory::Minor;

  switch (*hwType)
  {
  case HighwayType::HighwayMotorway:
  case HighwayType::HighwayMotorwayLink:
  case HighwayType::HighwayTrunk:
  case HighwayType::HighwayTrunkLink: return HighwayCategory::Major;
  case HighwayType::HighwayPrimary:
  case HighwayType::HighwayPrimaryLink: return HighwayCategory::Primary;
  case HighwayType::HighwaySecondary:
  case HighwayType::HighwaySecondaryLink:
  case HighwayType::HighwayTertiary:
  case HighwayType::HighwayTertiaryLink: return HighwayCategory::Usual;
  case HighwayType::RouteFerry:
  case HighwayType::RouteShuttleTrain: return HighwayCategory::Transit;
  default: return HighwayCategory::Minor;
  }
}

void IndexGraphStarter::AddFakeEdges(Segment const & segment, bool isOutgoing, EdgeListT & edges) const
{
  EdgeListT fakeEdges;
  for (auto const & edge : edges)
  {
    for (auto const & s : m_fake.GetFake(edge.GetTarget()))
    {
      if (isOutgoing)
      {
        if (GetJunction(segment, true /* front */) != GetJunction(s, false /* front */))
          continue;

        // The regions graph uses distance weights independent of the edges it connects.
        if (IsRegionsGraphMode())
          fakeEdges.emplace_back(s, CalcSegmentWeight(s, EdgeEstimator::Purpose::Weight));
        else
          fakeEdges.emplace_back(
              s, edge.GetWeightComponents().ForSegmentFraction(GetSegmentLengthFraction(*this, s, edge.GetTarget())));
      }
      else if (GetJunction(s, true /* front */) == GetJunction(segment, false /* front */))
      {
        // The edge already prices the segment entered in the forward direction.
        fakeEdges.emplace_back(s, edge.GetWeightComponents());
      }
    }
  }
  edges.append(fakeEdges.begin(), fakeEdges.end());
}

Segment IndexGraphStarter::GetFakeSegmentAndIncr()
{
  CHECK_LESS(m_fakeNumerationStart, std::numeric_limits<uint32_t>::max(), ());
  return GetFakeSegment(m_fakeNumerationStart++);
}

RouteWeight IndexGraphStarter::GetAStarWeightEpsilon()
{
  // Epsilon for double calculations.
  auto constexpr kEps = RouteWeight(1e-6);
  // We store points with |kMwmPointAccuracy|. In case of cross mwm routing we couldn't
  // distinguish the point geometry changing in |kMwmPointAccuracy| radius of the same segments from
  // mwms with different versions. So let's use such epsilon to maintain the A* invariant.
  return kEps + m_graph.HeuristicCostEstimate(ms::LatLon(0.0, 0.0), ms::LatLon(0.0, kMwmPointAccuracy));
}
}  // namespace routing
