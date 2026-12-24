#include "routing/index_router.hpp"

#include "routing/base/astar_progress.hpp"

#include "routing/car_directions.hpp"
#include "routing/fake_ending.hpp"
#include "routing/index_graph.hpp"
#include "routing/index_graph_loader.hpp"
#include "routing/index_graph_starter.hpp"
#include "routing/index_graph_starter_joints.hpp"
#include "routing/index_road_graph.hpp"
#include "routing/junction_visitor.hpp"
#include "routing/leaps_graph.hpp"
#include "routing/mwm_hierarchy_handler.hpp"
#include "routing/pedestrian_directions.hpp"
#include "routing/route.hpp"
#include "routing/routing_helpers.hpp"
#include "routing/routing_options.hpp"
#include "routing/single_vehicle_world_graph.hpp"
#include "routing/speed_camera_prohibition.hpp"
#include "routing/traffic_stash.hpp"
#include "routing/transit_world_graph.hpp"
#include "routing/vehicle_mask.hpp"

#include "routing_common/bicycle_model.hpp"
#include "routing_common/car_model.hpp"
#include "routing_common/num_mwm_tree.hpp"
#include "routing_common/pedestrian_model.hpp"

#include "indexer/classificator.hpp"
#include "indexer/data_source.hpp"
#include "indexer/feature.hpp"
#include "indexer/feature_covering.hpp"
#include "indexer/feature_data.hpp"
#include "indexer/scales.hpp"

#include "platform/settings.hpp"

#include "geometry/distance_on_sphere.hpp"
#include "geometry/mercator.hpp"
#include "geometry/parametrized_segment.hpp"
#include "geometry/polyline2d.hpp"
#include "geometry/segment2d.hpp"

#include "base/assert.hpp"
#include "base/exception.hpp"
#include "base/logging.hpp"
#include "base/scope_guard.hpp"
#include "base/stl_helpers.hpp"

#include "defines.hpp"

#include <algorithm>
#include <deque>
#include <iterator>
#include <list>
#include <map>
#include <optional>
#include <span>

namespace routing
{
namespace
{
size_t constexpr kMaxRoadCandidates = 10;
// Minimum number of start/finish snapping candidates to feed A* before it picks the best one. If the
// closest search radius yields fewer, the radius is widened. More valid projections never make the
// route worse (A* still minimizes the total cost); it only trades a bit of search time for the chance
// to snap onto a better segment than the single nearest road.
size_t constexpr kMinRoadCandidates = 2;
// Number of snapping variants of a subroute to try when an ending is in an isolated graph cluster,
// see ExcludeIsolatedEndings().
size_t constexpr kMaxSnappingVariants = 3;
uint32_t constexpr kVisitPeriodForLeaps = 10;
uint32_t constexpr kVisitPeriod = 40;
// The search by joints has two waves, each one works in so many threads. More than one thread takes the vertices
// with equal distances in another order than one thread, so it can give another route if there are several ones
// with exactly the same weight. All numbers above 1 give the same route.
size_t constexpr kThreadsPerWave = 2;

double constexpr kLeapsStageContribution = 0.15;
double constexpr kCandidatesStageContribution = 0.55;
double constexpr kAlmostZeroContribution = 1e-7;
// A* heuristic speed bound for transit; deliberately ignores high-speed rail.
double constexpr kTransitMaxSpeedKMpH = 60.0;

// Distance-biased alternatives must not trade a small distance saving for an excessive ETA.
// Transit alternatives are exempt because they intentionally trade time for less walking.
double constexpr kMaxAltEtaRatio = 1.5;

// Transit has no distance-biased road model: its alternative biases walking legs and boardings
// instead (e.g. a direct bus instead of subway + walk). The boarding penalty is a fixed amount per
// boarding rather than a multiple of the line's expected wait: scaling the wait penalises
// low-frequency lines (900 s default bus interval) instead of the number of transfers and hides a
// direct bus behind a subway + bus combination.
double constexpr kTransitAltWalkFactor = 3.0;
double constexpr kTransitAltBoardingPenaltyS = 5 * 60.0;

bool IsAlternativeEtaAcceptable(VehicleType vehicleType, double activeEtaSec, double alternativeEtaSec)
{
  return vehicleType == VehicleType::Transit || alternativeEtaSec <= kMaxAltEtaRatio * activeEtaSec;
}

// The route to follow is built with one strategy and its alternative with the other one. More
// alternatives would need a list of strategies here and an adjust-cache per route in IndexRouter.
RoadRoutingStrategy OtherStrategy(RoadRoutingStrategy strategy)
{
  return strategy == RoadRoutingStrategy::Normal ? RoadRoutingStrategy::DistanceBiased : RoadRoutingStrategy::Normal;
}

// If user left the route within this range(meters), adjust the route. Else full rebuild.
double constexpr kAdjustRangeM = 5000.0;
// Full rebuild if distance(meters) is less.
double constexpr kMinDistanceToFinishM = 10000;
// Near MWMs criteria when choosing routing mode.
double constexpr kCloseMwmPointsDistanceM = 300000;

double CalcMaxSpeed(NumMwmIds const & numMwmIds, VehicleModelFactoryInterface const & vehicleModelFactory,
                    VehicleType vehicleType)
{
  if (vehicleType == VehicleType::Transit)
    return kTransitMaxSpeedKMpH;

  double maxSpeed = 0.0;
  numMwmIds.ForEachId([&](NumMwmId id)
  {
    std::string const & country = numMwmIds.GetFile(id).GetName();
    double const mwmMaxSpeed = vehicleModelFactory.GetVehicleModelForCountry(country)->GetMaxWeightSpeed();
    maxSpeed = std::max(maxSpeed, mwmMaxSpeed);
  });
  CHECK_GREATER(maxSpeed, 0.0, ("Most likely |numMwmIds| is empty."));
  return maxSpeed;
}

SpeedKMpH const & CalcOffroadSpeed(VehicleModelFactoryInterface const & vehicleModelFactory)
{
  return vehicleModelFactory.GetVehicleModel()->GetOffroadSpeed();
}

std::shared_ptr<VehicleModelFactoryInterface> CreateVehicleModelFactory(
    VehicleType vehicleType, CountryParentNameGetterFn const & countryParentNameGetterFn)
{
  switch (vehicleType)
  {
  case VehicleType::Pedestrian:
  case VehicleType::Transit: return std::make_shared<PedestrianModelFactory>(countryParentNameGetterFn);
  case VehicleType::Bicycle: return std::make_shared<BicycleModelFactory>(countryParentNameGetterFn);
  case VehicleType::Car: return std::make_shared<CarModelFactory>(countryParentNameGetterFn);
  case VehicleType::Count: CHECK(false, ("Can't create VehicleModelFactoryInterface for", vehicleType)); return nullptr;
  }
  UNREACHABLE();
}

std::unique_ptr<DirectionsEngine> CreateDirectionsEngine(VehicleType vehicleType, std::shared_ptr<NumMwmIds> numMwmIds,
                                                         MwmDataSource & dataSource)
{
  switch (vehicleType)
  {
  case VehicleType::Pedestrian:
  case VehicleType::Transit: return std::make_unique<PedestrianDirectionsEngine>(dataSource, numMwmIds);
  case VehicleType::Bicycle:
  case VehicleType::Car: return std::make_unique<CarDirectionsEngine>(dataSource, numMwmIds);
  case VehicleType::Count: CHECK(false, ("Can't create DirectionsEngine for", vehicleType)); return nullptr;
  }
  UNREACHABLE();
}

std::shared_ptr<TrafficStash> CreateTrafficStash(VehicleType, std::shared_ptr<NumMwmIds>, traffic::TrafficCache const &)
{
  return nullptr;
  // return (vehicleType == VehicleType::Car ? make_shared<TrafficStash>(trafficCache, numMwmIds) : nullptr);
}

void PushPassedSubroutes(Checkpoints const & checkpoints, std::vector<Route::SubrouteAttrs> & subroutes)
{
  for (size_t i = 0; i < checkpoints.GetPassedIdx(); ++i)
  {
    subroutes.emplace_back(geometry::PointWithAltitude(checkpoints.GetPoint(i), geometry::kInvalidAltitude),
                           geometry::PointWithAltitude(checkpoints.GetPoint(i + 1), geometry::kInvalidAltitude),
                           0 /* beginSegmentIdx */, 0 /* endSegmentIdx */);
  }
}

geometry::PointWithAltitude WithProjectionAltitude(LatLonWithAltitude const & checkpoint,
                                                   LatLonWithAltitude const & projection)
{
  return {mercator::FromLatLon(checkpoint.GetLatLon()), projection.GetRouteAltitude()};
}

bool GetLastRealOrPart(IndexGraphStarter const & starter, std::vector<Segment> const & route, Segment & real)
{
  for (auto rit = route.rbegin(); rit != route.rend(); ++rit)
  {
    real = *rit;
    if (starter.ConvertToReal(real))
      return true;
  }
  return false;
}

// Returns true if seg1 and seg2 have the same geometry.
bool IsTheSameSegments(m2::PointD const & seg1From, m2::PointD const & seg1To, m2::PointD const & seg2From,
                       m2::PointD const & seg2To)
{
  return (seg1From == seg2From && seg1To == seg2To) || (seg1From == seg2To && seg1To == seg2From);
}

bool IsDeadEnd(Segment const & segment, bool isOutgoing, bool useRoutingOptions, WorldGraph & worldGraph,
               std::set<Segment> & visitedSegments)
{
  // Maximum size (in Segment) of an island in road graph which may be found by the method.
  size_t constexpr kDeadEndTestLimit = 250;

  return !CheckGraphConnectivity(segment, isOutgoing, useRoutingOptions, kDeadEndTestLimit, worldGraph,
                                 visitedSegments);
}

/// \returns true if |segment| is in a graph cluster smaller than kDeadEndTestLimit, and the route can't go
/// from (to) |segment| inside it: the cluster has no |otherEnding| segments.
/// \param deadEnds the clusters without |otherEnding| found before: their segments are dead ends too, because the
/// cluster of a segment in them is a part of them.
bool IsDeadEndCached(Segment const & segment, bool isOutgoing, bool useRoutingOptions, WorldGraph & worldGraph,
                     std::set<Segment> const & otherEnding, std::set<Segment> & deadEnds)
{
  if (deadEnds.count(segment) != 0)
    return true;

  std::set<Segment> visitedSegments;
  if (!IsDeadEnd(segment, isOutgoing, useRoutingOptions, worldGraph, visitedSegments))
    return false;

  if (std::ranges::any_of(otherEnding, [&visitedSegments](Segment const & s) { return visitedSegments.contains(s); }))
  {
    // The search doesn't check the options for |segment| itself. A segment, which they avoid, is taken only if the
    // other ending is on it too, e.g. a walk to the exit of an avoided trail.
    return useRoutingOptions && !worldGraph.IsRoutingOptionsGood(segment) && !otherEnding.contains(segment);
  }

  deadEnds.insert(visitedSegments.begin(), visitedSegments.end());
  return true;
}

/// \returns true if the |ending| segments belong to a graph cluster (island), which is smaller than
/// kIsolatedClusterLimit and has no |other| ending segments, and fills |cluster| with it.
/// \note Routing options are not used: an ending, which is isolated by them, is not moved, and the route is not found.
bool IsIsolatedEnding(FakeEnding const & ending, FakeEnding const & other, bool isOutgoing, WorldGraph & worldGraph,
                      std::set<Segment> & cluster)
{
  // Maximum size (in Segment) of a cluster to move a route ending out of. It bounds the time spent
  // on a route which is really not found.
  size_t constexpr kIsolatedClusterLimit = 10000;

  for (auto const & projection : ending.m_projections)
  {
    if (!cluster.contains(projection.m_segment) &&
        CheckGraphConnectivity(projection.m_segment, isOutgoing, false /* useRoutingOptions */, kIsolatedClusterLimit,
                               worldGraph, cluster))
    {
      return false;
    }
  }

  return std::ranges::none_of(other.m_projections, [&cluster](Projection const & projection)
  { return cluster.contains(projection.m_segment); });
}

// Finds point-like barrier features (barrier=gate / barrier=lift_gate / ...) sitting exactly on a
// route vertex and returns them as RouteWarning-s. Runs on the routing worker thread (once per route),
// so the feature reads don't block the GUI thread. The UI layer decides which barrier types to show.
std::vector<RouteWarning> CollectRouteWarnings(std::vector<Segment> const & segments, RouteJunctions const & junctions,
                                               MwmDataSource & dataSource)
{
  ASSERT_EQUAL(junctions.size(), segments.size() + 1, ());

  // Group route vertices by the MWM they belong to, so each MWM is scanned once.
  // Fake segments have no real MWM id, so they are skipped.
  std::map<MwmSet::MwmId, std::vector<m2::PointD>> verticesByMwm;
  for (size_t i = 0; i < segments.size(); ++i)
  {
    if (!segments[i].IsRealSegment())
      continue;
    auto const mwmId = dataSource.GetMwmId(segments[i].GetMwmId());
    if (!mwmId.IsAlive())
      continue;
    auto & vertices = verticesByMwm[mwmId];
    vertices.push_back(junctions[i].GetPoint());
    vertices.push_back(junctions[i + 1].GetPoint());
  }

  if (verticesByMwm.empty())
    return {};

  uint32_t const barrierRoot = classif().GetTypeByPath({"barrier"});

  std::vector<RouteWarning> warnings;
  for (auto const & [mwmId, vertices] : verticesByMwm)
  {
    covering::AggCovering covering(scales::GetUpperScale());
    for (auto const & v : vertices)
      covering.Add(m2::RectD(v, mercator::kPointEqualityEps, mercator::kPointEqualityEps));

    dataSource.ForEachInCovering([&](FeatureType & ft)
    {
      if (ft.GetGeomType() != feature::GeomType::Point)
        return;

      // Keep only barrier nodes; the UI layer maps the concrete type (gate/lift_gate/...) to an icon.
      uint32_t barrierType = 0;
      for (uint32_t const t : feature::TypesHolder(ft))
        if (ftype::Trunc(t, 1) == barrierRoot)
        {
          barrierType = t;
          break;
        }

      if (barrierType == 0)
        return;

      // The barrier feature must sit exactly on one of the route vertices.
      auto const center = ft.GetCenter();
      if (!base::AnyOf(vertices,
                       [&center](m2::PointD const & v) { return center.EqualDxDy(v, mercator::kPointEqualityEps); }))
        return;

      warnings.emplace_back(center, ft.GetID(), barrierType);
    }, covering, mwmId);
  }

  return warnings;
}
}  // namespace

// IndexRouter::BestEdgeComparator ----------------------------------------------------------------
IndexRouter::BestEdgeComparator::BestEdgeComparator(m2::PointD const & point, m2::PointD const & direction)
  : m_point(point)
  , m_direction(direction)
{}

int IndexRouter::BestEdgeComparator::Compare(Edge const & edge1, Edge const & edge2) const
{
  if (IsDirectionValid())
  {
    bool const isEdge1Codirectional = IsAlmostCodirectional(edge1);
    if (isEdge1Codirectional != IsAlmostCodirectional(edge2))
      return isEdge1Codirectional ? -1 : 1;
  }

  double const squaredDistFromEdge1 = GetSquaredDist(edge1);
  double const squaredDistFromEdge2 = GetSquaredDist(edge2);
  if (squaredDistFromEdge1 == squaredDistFromEdge2)
    return 0;

  return squaredDistFromEdge1 < squaredDistFromEdge2 ? -1 : 1;
}

bool IndexRouter::BestEdgeComparator::IsAlmostCodirectional(Edge const & edge) const
{
  CHECK(IsDirectionValid(), ());

  auto const edgeDirection = edge.GetDirection();
  if (edgeDirection.IsAlmostZero())
    return false;

  double const cosAng = m2::DotProduct(m_direction.Normalize(), edgeDirection.Normalize());
  // Note. acos(0.97) ≈ 14 degrees.
  double constexpr kMinCosAngForAlmostCodirectionalVectors = 0.97;
  return cosAng >= kMinCosAngForAlmostCodirectionalVectors;
}

double IndexRouter::BestEdgeComparator::GetSquaredDist(Edge const & edge) const
{
  m2::ParametrizedSegment<m2::PointD> const segment(edge.GetStartJunction().GetPoint(),
                                                    edge.GetEndJunction().GetPoint());
  return segment.SquaredDistanceToPoint(m_point);
}

// IndexRouter ------------------------------------------------------------------------------------
IndexRouter::IndexRouter(VehicleType vehicleType, bool loadAltitudes,
                         CountryParentNameGetterFn const & countryParentNameGetterFn,
                         TCountryFileFn const & countryFileFn, CountryRectFn const & countryRectFn,
                         std::shared_ptr<NumMwmIds> numMwmIds, std::shared_ptr<m4::Tree<NumMwmId>> numMwmTree,
                         traffic::TrafficCache const & trafficCache, DataSource & dataSource)
  : m_vehicleType(vehicleType)
  , m_loadAltitudes(loadAltitudes)
  , m_name("astar-bidirectional-" + ToString(m_vehicleType))
  , m_dataSource(dataSource, numMwmIds)
  , m_vehicleModelFactory(CreateVehicleModelFactory(m_vehicleType, countryParentNameGetterFn))
  , m_countryFileFn(countryFileFn)
  , m_countryRectFn(countryRectFn)
  , m_numMwmIds(std::move(numMwmIds))
  , m_numMwmTree(std::move(numMwmTree))
  , m_trafficStash(CreateTrafficStash(m_vehicleType, m_numMwmIds, trafficCache))
  , m_roadGraph(m_dataSource,
                vehicleType == VehicleType::Pedestrian || vehicleType == VehicleType::Transit
                    ? IRoadGraph::Mode::IgnoreOnewayTag
                    : IRoadGraph::Mode::ObeyOnewayTag,
                m_vehicleModelFactory)
  , m_estimator(EdgeEstimator::Create(m_vehicleType, CalcMaxSpeed(*m_numMwmIds, *m_vehicleModelFactory, m_vehicleType),
                                      CalcOffroadSpeed(*m_vehicleModelFactory), m_trafficStash, &dataSource,
                                      m_numMwmIds))
  , m_directionsEngine(CreateDirectionsEngine(m_vehicleType, m_numMwmIds, m_dataSource))
  , m_countryParentNameGetterFn(countryParentNameGetterFn)
{
  CHECK(!m_name.empty(), ());
  CHECK(m_numMwmIds, ());
  CHECK(m_numMwmTree, ());
  CHECK(m_estimator, ());
  CHECK(m_directionsEngine, ());
}

struct IndexRouter::ThreadGraph
{
  ThreadGraph(IndexRouter & router, SharedIndexGraphData & sharedData)
    : m_dataSource(router.m_dataSource.MakeForThread())
    , m_graph(router.MakeWorldGraph(router.m_routingOptions, m_dataSource, &sharedData))
  {}

  MwmDataSource m_dataSource;
  std::unique_ptr<WorldGraph> m_graph;
};

std::unique_ptr<WorldGraph> IndexRouter::MakeSingleMwmWorldGraph(RoutingOptions routingOptions)
{
  auto worldGraph = MakeWorldGraph(routingOptions);
  worldGraph->SetMode(WorldGraphMode::SingleMwm);
  return worldGraph;
}

void IndexRouter::ClearRouteCalculationState()
{
  m_roadGraph.ClearState();
  m_directionsEngine->Clear();
  m_dataSource.FreeHandles();
}

void IndexRouter::ClearCachedRoutes()
{
  m_lastRoute.reset();
  m_lastFakeEdges.reset();
  m_lastAltRoute.reset();
  m_lastAltFakeEdges.reset();
}

void IndexRouter::ClearState()
{
  ClearRouteCalculationState();
  ClearCachedRoutes();
  m_activeStrategy = RoadRoutingStrategy::Normal;
}

void IndexRouter::SwapAltRouteToActive()
{
  std::swap(m_lastRoute, m_lastAltRoute);
  std::swap(m_lastFakeEdges, m_lastAltFakeEdges);
  // Keep rebuilding the variant the user follows instead of the fastest one (issue #13205). Transit
  // keeps the default weights: its alternative also scales the walking weights that
  // TransitWorldGraph::CheckLength budgets, so a rebuild with them could find no route at all.
  if (m_vehicleType != VehicleType::Transit)
    m_activeStrategy = OtherStrategy(m_activeStrategy);
}

bool IndexRouter::FindClosestProjectionToRoad(m2::PointD const & point, m2::PointD const & direction, double radius,
                                              EdgeProj & proj)
{
  auto const rect = mercator::RectByCenterXYAndSizeInMeters(point, radius);
  std::vector<EdgeProjectionT> candidates;

  uint32_t const count = direction.IsAlmostZero() ? 1 : 4;
  m_roadGraph.FindClosestEdges(rect, count, candidates);

  if (candidates.empty())
    return false;

  if (direction.IsAlmostZero())
  {
    // We have no direction so return the first closest edge.
    proj.m_edge = candidates[0].first;
    proj.m_point = candidates[0].second.GetPoint();
    return true;
  }

  // We have direction so we can find the closest codirectional edge.
  Edge codirectionalEdge;
  if (!PointsOnEdgesSnapping::FindClosestCodirectionalEdge(point, direction, candidates, codirectionalEdge))
    return false;

  for (auto const & [edge, projection] : candidates)
  {
    if (edge == codirectionalEdge)
    {
      proj.m_edge = edge;
      proj.m_point = projection.GetPoint();
      break;
    }
  }

  return true;
}

void IndexRouter::SetGuides(GuidesTracks && guides)
{
  m_guides = GuidesConnections(std::move(guides));
}

RouterResultCode IndexRouter::CalculateRoute(Checkpoints const & checkpoints, m2::PointD const & startDirection,
                                             bool adjustToPrevRoute, bool needAlternatives,
                                             RouterDelegate const & delegate, RoutesResult & result)
{
  auto const & startPoint = checkpoints.GetStart();
  auto const & finalPoint = checkpoints.GetFinish();

  Route route;
  Route altRoute;
  RouterResultCode code;
  RouterResultCode altCode = RouterResultCode::RouteNotFound;

  try
  {
    auto const submitted = delegate.GetRoutingOptions();
    auto const options = submitted ? *submitted : RoutingOptions::LoadFromSettings(m_vehicleType);
    if (m_routingOptions.GetOptions() != options.GetOptions())
    {
      ClearCachedRoutes();
      m_routingOptions = options;
    }
    SCOPE_GUARD(clearCalculationState, [this] { ClearRouteCalculationState(); });
    m_dataSource.SetCancellable(delegate.GetCancellable());

    // Both the adjustment and the full build below keep the strategy of the route the user follows.
    // Guides edges are priced at max speed (see SetGuidesGraphParams), above the DistanceBiased cap,
    // so the tighter heuristic is only valid without them. They are not attached to the graph yet,
    // hence IsActive() and not IsAttached().
    m_estimator->SetStrategy(m_activeStrategy, !m_guides.IsActive() /* tightHeuristicAllowed */);

    bool doCalculate = true;
    if (adjustToPrevRoute && m_lastRoute && m_lastFakeEdges && finalPoint == m_lastRoute->GetFinish())
    {
      double const distanceToRoute = m_lastRoute->CalcDistance(startPoint);
      double const distanceToFinish = mercator::DistanceOnEarth(startPoint, finalPoint);
      if (distanceToRoute <= kAdjustRangeM && distanceToFinish >= kMinDistanceToFinishM)
      {
        // AdjustLengthChecker limits routing weight, not ETA. DistanceBiased weights cover less
        // distance on fast roads within that budget, so adjustments can need a full rebuild sooner.
        code = AdjustRoute(checkpoints, startDirection, delegate, route);
        if (code != RouterResultCode::RouteNotFound)
          doCalculate = false;
        else
          LOG(LWARNING,
              ("Can't adjust route, do full rebuild, prev start:", mercator::ToLatLon(m_lastRoute->GetStart()),
               "start:", mercator::ToLatLon(startPoint), "finish:", mercator::ToLatLon(finalPoint)));
      }
    }

    if (doCalculate)
    {
      // Compute an alternative alongside the active route. Only on a full (non-adjust) build and only
      // within a reasonable distance budget — the alternative search costs about 0.5-1x of the
      // normal one (measured; the tight DistanceBiased heuristic keeps it cheap, see
      // EdgeEstimator::CalcHeuristic). Non-transit profiles get the route of the other strategy;
      // transit gets a less-walking / fewer-transfers alternative (e.g. a direct bus instead of
      // subway + walk).
      double const altMaxDistanceM = m_vehicleType == VehicleType::Car ? 300'000.0 : 100'000.0;
      if (mercator::DistanceOnEarth(startPoint, finalPoint) > altMaxDistanceM)
        needAlternatives = false;

      // Both routes share the progress.
      double const activeEnd = needAlternatives ? AStarProgress::kMaxPercent / 2 : AStarProgress::kMaxPercent;
      code = DoCalculateRoute(checkpoints, startDirection, delegate,
                              std::make_shared<AStarProgress>(0.0 /* begin */, activeEnd), route);

      if (needAlternatives && (code == RouterResultCode::NoError || code == RouterResultCode::HasWarnings) &&
          !delegate.IsCancelled())
      {
        // Save the active route's adjust-cache; the alternative computation would overwrite it.
        auto savedLastRoute = std::move(m_lastRoute);
        auto savedLastFakeEdges = std::move(m_lastFakeEdges);
        SCOPE_GUARD(restoreActive, [&]
        {
          m_estimator->SetStrategy(RoadRoutingStrategy::Normal);
          m_estimator->SetTransitAltFactors(1.0, 0.0);
          // Save the alternative route's adjust-cache.
          m_lastAltRoute = std::move(m_lastRoute);
          m_lastAltFakeEdges = std::move(m_lastFakeEdges);
          // Restore the active one.
          m_lastRoute = std::move(savedLastRoute);
          m_lastFakeEdges = std::move(savedLastFakeEdges);
        });

        if (m_vehicleType == VehicleType::Transit)
        {
          // Rewrite walking weights and add a boarding penalty for the alternative route.
          m_estimator->SetTransitAltFactors(kTransitAltWalkFactor, kTransitAltBoardingPenaltyS);
        }
        else
        {
          // Guides edges are priced at max speed (see SetGuidesGraphParams call below), above the
          // DistanceBiased cap, so the tighter heuristic is only valid without attached guides.
          m_estimator->SetStrategy(OtherStrategy(m_activeStrategy), !m_guides.IsAttached() /* tightHeuristicAllowed */);
        }
        altCode = DoCalculateRoute(checkpoints, startDirection, delegate,
                                   std::make_shared<AStarProgress>(activeEnd /* begin */), altRoute);
      }
    }
  }
  catch (RootException const & e)
  {
    // A map update cancels the calculation, then MwmDataSource throws on the new version.
    if (delegate.IsCancelled())
      return RouterResultCode::Cancelled;

    LOG(LERROR, ("Can't find path from", mercator::ToLatLon(startPoint), "to", mercator::ToLatLon(finalPoint), ":\n ",
                 e.what()));
    return RouterResultCode::InternalError;
  }

  // A cancelled calculation can have another code, e.g. if only its alternative route or the next checkpoint is not
  // found because of the cancellation.
  if (delegate.IsCancelled())
    return RouterResultCode::Cancelled;

  if (code == RouterResultCode::NoError || code == RouterResultCode::HasWarnings)
  {
    // Calculate middle point of the longest length-diff part. nullopt if routes are equal.
    // Transit is distinguished by fake transit (subway/bus) segments, so compare by geometry;
    // road vehicles compare by real-road feature identity.
    std::optional<m2::PointD> diffMidpoint;
    if ((altCode == RouterResultCode::NoError || altCode == RouterResultCode::HasWarnings) && altRoute.IsValid() &&
        IsAlternativeEtaAcceptable(m_vehicleType, route.GetTotalTimeSec(), altRoute.GetTotalTimeSec()))
    {
      diffMidpoint = m_vehicleType == VehicleType::Transit
                       ? altRoute.FindMaxDiffMidpointByGeometry(route.GetRouteSegments())
                       : altRoute.FindMaxDiffMidpoint(route.GetRouteSegments());
    }

    result.MakeFrom(GetName(), std::move(route));
    if (diffMidpoint)
    {
      // Set mid-points for both routes.
      altRoute.SetDiffMidpoint(*diffMidpoint);

      auto & active = result.GetActive();
      diffMidpoint = m_vehicleType == VehicleType::Transit
                       ? active.FindMaxDiffMidpointByGeometry(altRoute.GetRouteSegments())
                       : active.FindMaxDiffMidpoint(altRoute.GetRouteSegments());
      if (diffMidpoint)
        active.SetDiffMidpoint(*diffMidpoint);

      result.m_routes.emplace_back(std::move(static_cast<RouteBase &>(altRoute)));
    }
    else
    {
      // Alt isn't surfaced to the user — drop its adjust-cache so a stale state can't be
      // promoted by a stray SwapAltRouteToActive.
      m_lastAltRoute.reset();
      m_lastAltFakeEdges.reset();
    }
  }

  return code;
}

std::vector<Segment> IndexRouter::GetBestOutgoingSegments(m2::PointD const & checkpoint, WorldGraph & graph)
{
  bool dummy = false;
  std::vector<Segment> segments;

  PointsOnEdgesSnapping snapping(*this, graph);
  snapping.FindBestSegments(checkpoint, m2::PointD::Zero() /* startDirection */, true /* isOutgoing */, segments,
                            dummy);

  return segments;
}

bool IndexRouter::GetBestOutgoingEdges(m2::PointD const & checkpoint, WorldGraph & graph, std::vector<Edge> & edges)
{
  bool dummy = false;
  PointsOnEdgesSnapping snapping(*this, graph);
  return snapping.FindBestEdges(checkpoint, m2::PointD::Zero() /* startDirection */, true /* isOutgoing */,
                                FeaturesRoadGraph::kClosestEdgesRadiusM, edges, dummy);
}

void IndexRouter::AppendPartsOfReal(LatLonWithAltitude const & point1, LatLonWithAltitude const & point2,
                                    uint32_t & startIdx, ConnectionToOsm & link)
{
  uint32_t const fakeFeatureId = FakeFeatureIds::kIndexGraphStarterId;

  FakeVertex vertexForward(m_guides.GetMwmId(), point1 /* from */, point2 /* to */, FakeVertex::Type::PartOfReal);

  FakeVertex vertexBackward(m_guides.GetMwmId(), point2 /* from */, point1 /* to */, FakeVertex::Type::PartOfReal);

  link.m_partsOfReal.emplace_back(vertexForward, Segment(kFakeNumMwmId, fakeFeatureId, startIdx++, true /* forward */));
  link.m_partsOfReal.emplace_back(vertexBackward,
                                  Segment(kFakeNumMwmId, fakeFeatureId, startIdx++, true /* forward */));
}

void IndexRouter::ConnectCheckpointsOnGuidesToOsm(CheckpointsGeometry const & checkpoints, WorldGraph & graph)
{
  for (size_t checkpointIdx = 0; checkpointIdx < checkpoints.size(); ++checkpointIdx)
  {
    if (!m_guides.IsCheckpointAttached(checkpointIdx))
      continue;

    if (m_guides.FitsForDirectLinkToGuide(checkpointIdx, checkpoints.size()))
      continue;

    // Projection of this checkpoint is not connected to OSM.
    if (m_guides.GetOsmConnections(checkpointIdx).empty())
      continue;

    auto const & checkpoint = checkpoints[checkpointIdx];
    auto const & bestSegmentsOsm = GetBestOutgoingSegments(checkpoint, graph);
    if (bestSegmentsOsm.empty())
      continue;

    m_guides.OverwriteFakeEnding(checkpointIdx, MakeFakeEnding(bestSegmentsOsm, checkpoint, graph));
  }
}

uint32_t IndexRouter::ConnectTracksOnGuidesToOsm(CheckpointsGeometry const & checkpoints, WorldGraph & graph)
{
  uint32_t segmentIdx = 0;

  for (size_t checkpointIdx = 0; checkpointIdx < checkpoints.size(); ++checkpointIdx)
  {
    auto osmConnections = m_guides.GetOsmConnections(checkpointIdx);

    if (osmConnections.empty())
      continue;

    bool foundSegmentsForProjection = false;
    for (auto & link : osmConnections)
    {
      geometry::PointWithAltitude const & proj = link.m_projectedPoint;

      auto const & segmentsProj = GetBestOutgoingSegments(proj.GetPoint(), graph);
      if (segmentsProj.empty())
        continue;

      if (link.m_fromCheckpoint)
        foundSegmentsForProjection = true;

      auto newFakeEndingProj = MakeFakeEnding(segmentsProj, proj.GetPoint(), graph);

      if (link.m_fakeEnding.m_projections.empty())
        link.m_fakeEnding = newFakeEndingProj;
      else
        GuidesConnections::ExtendFakeEndingProjections(newFakeEndingProj, link.m_fakeEnding);

      LatLonWithAltitude const loopPoint = link.m_loopVertex.GetJunctionTo();

      if (!(loopPoint == link.m_realFrom))
        AppendPartsOfReal(link.m_realFrom, loopPoint, segmentIdx, link);

      if (!(loopPoint == link.m_realTo))
        AppendPartsOfReal(loopPoint, link.m_realTo, segmentIdx, link);
    }
    if (foundSegmentsForProjection)
      m_guides.UpdateOsmConnections(checkpointIdx, osmConnections);
    else
      m_guides.UpdateOsmConnections(checkpointIdx, {});
  }
  return segmentIdx;
}

void IndexRouter::AddGuidesOsmConnectionsToGraphStarter(size_t checkpointIdxFrom, size_t checkpointIdxTo,
                                                        IndexGraphStarter & starter)
{
  auto linksFrom = m_guides.GetOsmConnections(checkpointIdxFrom);
  auto linksTo = m_guides.GetOsmConnections(checkpointIdxTo);
  for (auto const & link : linksTo)
  {
    auto it = std::find_if(linksFrom.begin(), linksFrom.end(), [&link](ConnectionToOsm const & cur)
    {
      return link.m_fakeEnding.m_originJunction == cur.m_fakeEnding.m_originJunction &&
             link.m_fakeEnding.m_projections == cur.m_fakeEnding.m_projections &&
             link.m_realSegment == cur.m_realSegment && link.m_realTo == cur.m_realTo;
    });

    if (it == linksFrom.end())
      linksFrom.push_back(link);
  }

  for (auto & connOsm : linksFrom)
  {
    if (connOsm.m_fakeEnding.m_projections.empty())
      continue;

    starter.AddEnding(connOsm.m_fakeEnding);

    starter.ConnectLoopToGuideSegments(connOsm.m_loopVertex, connOsm.m_realSegment, connOsm.m_realFrom,
                                       connOsm.m_realTo, connOsm.m_partsOfReal);
  }
}

RouterResultCode IndexRouter::DoCalculateRoute(Checkpoints const & checkpoints, m2::PointD const & startDirection,
                                               RouterDelegate const & delegate,
                                               std::shared_ptr<AStarProgress> const & progress, Route & route)
{
  m_lastRoute.reset();

  TrafficStash::Guard guard(m_trafficStash);
  // It is declared before the graphs, because they use its data.
  SharedIndexGraphData sharedData;
  auto graph = MakeWorldGraph(m_routingOptions, m_dataSource, &sharedData);
  ThreadGraphsT threadGraphs;
  for (size_t i = 1; i < 2 * kThreadsPerWave; ++i)
    threadGraphs.push_back(std::make_unique<ThreadGraph>(*this, sharedData));

  std::vector<Segment> segments;

  // MwmId used for guides segments in RedressRoute().
  {
    NumMwmId guidesMwmId = kFakeNumMwmId;
    platform::CountryFile const country(m_countryFileFn(checkpoints.GetStart()));
    if (!country.IsEmpty())
      guidesMwmId = m_numMwmIds->GetId(country);

    m_guides.SetGuidesGraphParams(guidesMwmId, m_estimator->GetMaxWeightSpeedMpS());
    m_guides.ConnectToGuidesGraph(checkpoints.GetPoints());
  }

  uint32_t const startIdx = ConnectTracksOnGuidesToOsm(checkpoints.GetPoints(), *graph);
  ConnectCheckpointsOnGuidesToOsm(checkpoints.GetPoints(), *graph);

  size_t subrouteSegmentsBegin = 0;
  std::vector<Route::SubrouteAttrs> subroutes;
  PushPassedSubroutes(checkpoints, subroutes);

  std::unique_ptr<IndexGraphStarter> starter;

  double const checkpointsLength = checkpoints.GetSummaryLengthBetweenPointsMeters();

  PointsOnEdgesSnapping snapping(*this, *graph);
  size_t snappingVariants = 1;
  size_t const subroutesCount = checkpoints.GetNumSubroutes();
  // |i| is incremented when the subroute is built, see the snapping variants below.
  for (size_t i = checkpoints.GetPassedIdx(); i < subroutesCount;)
  {
    auto const & startCheckpoint = checkpoints.GetPoint(i);
    auto const & finishCheckpoint = checkpoints.GetPoint(i + 1);

    FakeEnding startFakeEnding = m_guides.GetFakeEnding(i);
    FakeEnding finishFakeEnding = m_guides.GetFakeEnding(i + 1);

    // The next subroutes start from the last segment of the previous one, so only the first start may be moved.
    bool const isFirstSubroute = (i == checkpoints.GetPassedIdx());
    bool const canMoveStart = isFirstSubroute && startFakeEnding.m_projections.empty();
    bool const canMoveFinish = finishFakeEnding.m_projections.empty();

    bool isStartSegmentStrictForward = (m_vehicleType == VehicleType::Car);
    if (startFakeEnding.m_projections.empty() || finishFakeEnding.m_projections.empty())
    {
      bool const isLastSubroute = (i == subroutesCount - 1);

      bool startIsCodirectional = false;
      int const snapResult = snapping.Snap(startCheckpoint, finishCheckpoint, startDirection, startFakeEnding,
                                           finishFakeEnding, startIsCodirectional);
      // Another snapping variant may find no ending, but the route is not found anyway.
      if (snapResult != 0 && snappingVariants > 1)
        return RouterResultCode::RouteNotFound;

      switch (snapResult)
      {
      case 1: return RouterResultCode::StartPointNotFound;
      case 2: return isLastSubroute ? RouterResultCode::EndPointNotFound : RouterResultCode::IntermediatePointNotFound;
      case 3: return RouterResultCode::RouteNotFound;
      }

      if (isFirstSubroute)
        isStartSegmentStrictForward = startIsCodirectional;
    }

    GateAccessesT startGateAccesses;
    GateAccessesT finishGateAccesses;
    if (m_vehicleType == VehicleType::Transit)
    {
      if (auto * transitGraph = dynamic_cast<TransitWorldGraph *>(graph.get()))
      {
        double constexpr kGateConnectRadiusM = 150.0;
        auto const collect =
            [&](FakeEnding & ending, m2::PointD const & checkpoint, bool isStart, GateAccessesT & gates)
        {
          if (ending.m_projections.empty())
            return;
          auto const mwmId = ending.m_projections.front().m_segment.GetMwmId();
          transitGraph->GetGatesNear(mwmId, checkpoint, kGateConnectRadiusM, isStart /* isEnter */, gates);
          for (auto const & gate : gates)
          {
            auto const & projection = gate.m_projection;
            if (!base::IsExist(ending.m_projections, projection))
              ending.m_projections.push_back(projection);
          }
        };
        collect(startFakeEnding, startCheckpoint, true /* isStart / entrance gates */, startGateAccesses);
        collect(finishFakeEnding, finishCheckpoint, false /* finish / exit gates */, finishGateAccesses);
      }
    }

    SetServiceEndings(startFakeEnding, &finishFakeEnding, *graph);

    uint32_t const fakeNumerationStart = starter ? starter->GetNumFakeSegments() + startIdx : startIdx;
    IndexGraphStarter subrouteStarter(startFakeEnding, finishFakeEnding, fakeNumerationStart,
                                      isStartSegmentStrictForward, *graph);

    if (m_guides.IsAttached())
    {
      subrouteStarter.SetGuides(m_guides.GetGuidesGraph());
      AddGuidesOsmConnectionsToGraphStarter(i, i + 1, subrouteStarter);
    }

    // Nearby gates are normal start/finish snapping candidates now; connect those candidate
    // projections to their transit board/alight segments.
    subrouteStarter.ConnectGateAccessesToTransit(startGateAccesses, true /* isStart */);
    subrouteStarter.ConnectGateAccessesToTransit(finishGateAccesses, false /* isStart */);

    std::vector<Segment> subroute;
    double contributionCoef = kAlmostZeroContribution;
    if (!AlmostEqualAbs(checkpointsLength, 0.0, 1e-5))
      contributionCoef = mercator::DistanceOnEarth(startCheckpoint, finishCheckpoint) / checkpointsLength;

    AStarSubProgress subProgress(mercator::ToLatLon(startCheckpoint), mercator::ToLatLon(finishCheckpoint),
                                 contributionCoef);
    AStarProgress const progressBefore = *progress;
    progress->AppendSubProgress(subProgress);
    SCOPE_GUARD(eraseProgress, [&progress]() { progress->PushAndDropLastSubProgress(); });

    auto const result = CalculateSubroute(checkpoints, i, delegate, progress, subrouteStarter, threadGraphs, subroute,
                                          m_guides.IsAttached());

    // An ending may be snapped into an isolated graph cluster (island) which is too big for the dead-end check.
    // Calculate the subroute again with another snapping variant out of it.
    if (result == RouterResultCode::RouteNotFound && snappingVariants < kMaxSnappingVariants)
    {
      if (delegate.IsCancelled())
        return RouterResultCode::Cancelled;
      bool const isExcluded =
          snapping.ExcludeIsolatedEndings(startFakeEnding, canMoveStart, finishFakeEnding, canMoveFinish);
      if (delegate.IsCancelled())
        return RouterResultCode::Cancelled;
      if (!isExcluded)
        return result;

      ++snappingVariants;
      LOG(LINFO, ("Route not found from/to an isolated graph cluster, snapping variant", snappingVariants));
      // The subroute is not passed, so don't count its progress. The next variant starts it again.
      eraseProgress.release();
      *progress = progressBefore;
      continue;
    }

    if (result != RouterResultCode::NoError)
      return result;

    IndexGraphStarter::CheckValidRoute(subroute);

    segments.insert(segments.end(), subroute.begin(), subroute.end());

    size_t const subrouteSegmentsEnd = segments.size();
    // The edges adjacent to the two synthetic endpoints carry the selected projections.
    auto const routeStart = WithProjectionAltitude(subrouteStarter.GetStartJunction(),
                                                   subrouteStarter.GetJunction(subroute[1], true /* front */));
    auto const routeFinish =
        WithProjectionAltitude(subrouteStarter.GetFinishJunction(),
                               subrouteStarter.GetJunction(subroute[subroute.size() - 2], false /* front */));
    subroutes.emplace_back(routeStart, routeFinish, subrouteSegmentsBegin, subrouteSegmentsEnd);
    subrouteSegmentsBegin = subrouteSegmentsEnd;

    // For every subroute except for the first one the last real segment is used as a next start segment.
    // It's implemented this way to prevent jumping from one road to another one using a via point.
    Segment nextSegment;
    CHECK(GetLastRealOrPart(subrouteStarter, subroute, nextSegment), ("No real or part of real segments in route."));
    snapping.SetNextStartSegment(nextSegment);

    if (!starter)
      starter = std::make_unique<IndexGraphStarter>(std::move(subrouteStarter));
    else
      starter->Append(FakeEdgesContainer(std::move(subrouteStarter)));

    ++i;
    snappingVariants = 1;
  }

  route.SetSubroutes(std::move(subroutes), checkpoints.GetPassedIdx());

  IndexGraphStarter::CheckValidRoute(segments);

  // TODO (@gmoryes) https://jira.mail.ru/browse/MAPSME-10694
  //  We should do RedressRoute for each subroute separately.
  auto redressResult = RedressRoute(segments, delegate.GetCancellable(), *starter, route);
  if (redressResult != RouterResultCode::NoError)
    return redressResult;

  LOG(LINFO, ("Route length:", route.GetTotalDistanceMeters(), "meters. ETA:", route.GetTotalTimeSec(), "seconds."));

  m_lastRoute = std::make_unique<SegmentedRoute>(checkpoints.GetStart(), checkpoints.GetFinish(), route.GetSubroutes());
  for (Segment const & segment : segments)
    m_lastRoute->AddStep(segment, mercator::FromLatLon(starter->GetPoint(segment, true /* front */)));

  m_lastFakeEdges = std::make_unique<FakeEdgesContainer>(std::move(*starter));

  return RouterResultCode::NoError;
}

RouterResultCode IndexRouter::CalculateSubroute(Checkpoints const & checkpoints, size_t subrouteIdx,
                                                RouterDelegate const & delegate,
                                                std::shared_ptr<AStarProgress> const & progress,
                                                IndexGraphStarter & starter, ThreadGraphsT const & threadGraphs,
                                                std::vector<Segment> & subroute, bool guidesActive /* = false */)
{
  subroute.clear();

  SetupAlgorithmMode(starter, guidesActive);

  WorldGraphMode const mode = starter.GetGraph().GetMode();
  LOG(LINFO, ("Routing in mode:", mode));

  // The graphs of the other search threads.
  std::vector<WorldGraph *> graphs;
  for (auto const & graph : threadGraphs)
    graphs.push_back(graph->m_graph.get());

  base::ScopedTimerWithLog timer("Route build");
  switch (mode)
  {
  case WorldGraphMode::Joints: return CalculateSubrouteJointsMode(starter, graphs, delegate, progress, subroute);
  case WorldGraphMode::NoLeaps: return CalculateSubrouteNoLeapsMode(starter, delegate, progress, subroute);
  case WorldGraphMode::LeapsOnly:
    return CalculateSubrouteLeapsOnlyMode(checkpoints, subrouteIdx, starter, graphs, delegate, progress, subroute);
  default: CHECK(false, ("Wrong WorldGraphMode here:", mode));
  }
  UNREACHABLE();
}

namespace
{
using JointsAlgorithm = AStarAlgorithm<JointSegment, JointEdge, RouteWeight>;

/// \note There is no length limit, because only the transit has it, see SetupAlgorithmMode().
/// @param[in] threadGraphs The graphs of the other search threads: each one has its own map handles, readers and
/// caches, the threads share only the loaded road graphs.
JointsAlgorithm::Result FindJointPath(IndexGraphStarter & starter, Segment const & beg, Segment const & end,
                                      std::span<WorldGraph * const> threadGraphs, RouterDelegate const & delegate,
                                      std::shared_ptr<AStarProgress> const & progress,
                                      RoutingResult<Segment, RouteWeight> & result)
{
  using JointsStarter = IndexGraphStarterJoints<IndexGraphStarter>;
  JointsStarter jointStarter(starter, beg, end);

  // The starters of the other threads.
  std::list<IndexGraphStarter> threadStarters;
  std::list<JointsStarter> threadJointStarters;
  for (auto * graph : threadGraphs)
  {
    graph->SetMode(starter.GetMode());
    threadJointStarters.emplace_back(jointStarter, threadStarters.emplace_back(starter, *graph));
  }

  // The search in several threads calls the visitor once in many steps.
  using Visitor = JunctionVisitor<JointsStarter>;
  JointsAlgorithm::Params<Visitor> params(jointStarter, jointStarter.GetStartJoint(), jointStarter.GetFinishJoint(),
                                          delegate.GetCancellable(),
                                          Visitor(jointStarter, delegate, 1 /* visitPeriod */, progress));
  params.m_forwardGraphs = {&jointStarter};
  for (auto & threadStarter : threadJointStarters)
  {
    bool const isForward = params.m_forwardGraphs.size() < params.m_backwardGraphs.size();
    (isForward ? params.m_forwardGraphs : params.m_backwardGraphs).push_back(&threadStarter);
  }

  RoutingResult<JointSegment, RouteWeight> route;
  auto const code = JointsAlgorithm().FindPathBidirectional(params, route);
  if (code == JointsAlgorithm::Result::OK)
  {
    result.m_path = jointStarter.ReconstructPath(route.m_path);
    result.m_distance = route.m_distance;
  }
  return code;
}
}  // namespace

RouterResultCode IndexRouter::CalculateSubrouteJointsMode(IndexGraphStarter & starter,
                                                          std::span<WorldGraph * const> threadGraphs,
                                                          RouterDelegate const & delegate,
                                                          std::shared_ptr<AStarProgress> const & progress,
                                                          std::vector<Segment> & subroute)
{
  RoutingResultT routingResult;
  auto const result = ConvertResult<JointSegment, JointEdge, RouteWeight>(FindJointPath(
      starter, starter.GetStartSegment(), starter.GetFinishSegment(), threadGraphs, delegate, progress, routingResult));
  if (result != RouterResultCode::NoError)
    return result;

  LOG(LINFO, ("Result route weight:", routingResult.m_distance));
  subroute = std::move(routingResult.m_path);
  return result;
}

RouterResultCode IndexRouter::CalculateSubrouteNoLeapsMode(IndexGraphStarter & starter, RouterDelegate const & delegate,
                                                           std::shared_ptr<AStarProgress> const & progress,
                                                           std::vector<Segment> & subroute)
{
  using Vertex = IndexGraphStarter::Vertex;
  using Edge = IndexGraphStarter::Edge;
  using Weight = IndexGraphStarter::Weight;

  using Visitor = JunctionVisitor<IndexGraphStarter>;
  Visitor visitor(starter, delegate, kVisitPeriod, progress);

  AStarAlgorithm<Vertex, Edge, Weight>::Params<Visitor, AStarLengthChecker> params(
      starter, starter.GetStartSegment(), starter.GetFinishSegment(), delegate.GetCancellable(), std::move(visitor),
      AStarLengthChecker(starter));

  RoutingResult<Vertex, Weight> routingResult;
  std::set<NumMwmId> const mwmIds = starter.GetMwms();
  RouterResultCode const result = FindPath<Vertex, Edge, Weight>(params, mwmIds, routingResult);

  if (result != RouterResultCode::NoError)
    return result;

  LOG(LDEBUG, ("Result route weight:", routingResult.m_distance));
  subroute = std::move(routingResult.m_path);
  return result;
}

namespace
{
void CollapseForward_ReverseLoops(std::vector<Segment> & path)
{
  ASSERT_GREATER(path.size(), 1, ());  // was checked on empty beforehand
  for (size_t i = 1; i < path.size() - 2;)
  {
    auto const beg = path.begin() + i;
    auto const end = path.end() - 1;
    auto j = std::find(beg + 1, end, path[i].GetReversed());
    if (j != end)
      path.erase(beg, j + 1);
    else
      ++i;
  }
}

struct LeapsCandidate
{
  std::vector<Segment> m_path;
  RouteWeight m_distance;
  // Without the legs from the start and to the finish.
  RouteWeight m_midWeight;
};

/// Heuristic to reduce the number of candidates: moves the best of |routes|. A route is taken if it has a new border
/// road at the start or at the finish, and this road is one of the first *2* ones of its highway category at this end.
/// https://github.com/organicmaps/organicmaps/issues/2998
/// https://github.com/organicmaps/organicmaps/issues/3625
/// @param[in,out] routes Sorted by weight. The first one is always taken.
std::vector<LeapsCandidate> TakeCandidates(IndexGraphStarter const & starter, std::vector<LeapsCandidate> & routes)
{
  // Check Germany_Italy_Malcesine test when changing this constant.
  static size_t constexpr kMaxRoadsOfCategory = 2;

  // Use Feature's index as a key: 0 - end vertex of the first edge; 1 - beg vertex of the last edge.
  std::set<uint32_t> keys[2];
  std::array<size_t, static_cast<size_t>(HighwayCategory::Count)> counts[2]{};

  std::vector<LeapsCandidate> candidates, others;
  for (auto & r : routes)
  {
    Segment const * be[] = {&r.m_path[1], &r.m_path[r.m_path.size() - 2]};
    // Both ends are checked always: a border road is counted once in its category at its end.
    bool isCandidate = false;
    for (uint8_t idx = 0; idx < 2; ++idx)
      if (keys[idx].insert(be[idx]->GetFeatureId()).second &&
          ++counts[idx][static_cast<size_t>(starter.GetHighwayCategory(*be[idx]))] <= kMaxRoadsOfCategory)
        isCandidate = true;
    (isCandidate ? candidates : others).push_back(std::move(r));
  }
  routes = std::move(others);

  LOG(LINFO, ("Filtered candidates count =", candidates.size()));
  return candidates;
}
}  // namespace

RouterResultCode IndexRouter::CalculateSubrouteLeapsOnlyMode(Checkpoints const & checkpoints, size_t subrouteIdx,
                                                             IndexGraphStarter & starter,
                                                             std::span<WorldGraph * const> threadGraphs,
                                                             RouterDelegate const & delegate,
                                                             std::shared_ptr<AStarProgress> const & progress,
                                                             std::vector<Segment> & subroute)
{
  using Vertex = LeapsGraph::Vertex;
  using Edge = LeapsGraph::Edge;
  using Weight = LeapsGraph::Weight;

  // Get cross-mwm routes-candidates.
  // |routes| are the other ones, in case all the candidates are rejected.
  std::vector<LeapsCandidate> candidates, routes;

  {
    LeapsGraph leapsGraph(starter, MwmHierarchyHandler(m_numMwmIds, m_countryParentNameGetterFn));

    AStarSubProgress leapsProgress(mercator::ToLatLon(checkpoints.GetPoint(subrouteIdx)),
                                   mercator::ToLatLon(checkpoints.GetPoint(subrouteIdx + 1)), kLeapsStageContribution);
    SCOPE_GUARD(progressGuard, [&progress]() { progress->PushAndDropLastSubProgress(); });
    progress->AppendSubProgress(leapsProgress);

    using Visitor = JunctionVisitor<LeapsGraph>;
    AStarAlgorithm<Vertex, Edge, Weight>::Params<Visitor> params(
        leapsGraph, leapsGraph.GetStartSegment(), leapsGraph.GetFinishSegment(), delegate.GetCancellable(),
        Visitor(leapsGraph, delegate, kVisitPeriodForLeaps, progress));

    params.m_badReducedWeight = [](Weight const &, Weight const &)
    {
      /// @see CrossMwmConnector::GetTransition comment.
      /// Unfortunately, reduced weight invariant in LeapsOnly mode doesn't work with the workaround above.
      return false;
    };
    // LeapsGraph connects the finish with the enters of its map in the ingoing edges only.
    params.m_onlyBackwardReachesFinal = true;

    // Use Feature's index as a key to avoid multiple vertices with the same feature but a bit different segment.
    std::set<uint32_t> keys[2];  // 0 - end vertex of the first edge; 1 - beg vertex of the last edge
    // But keep the routes through all these segments: a road can cross the border several times, and maybe only one of
    // its crossings is connected with the start or with the finish.
    std::set<std::pair<Segment, Segment>> edges;

    /// @todo Looks like there is no big deal in this constant due to the bidirectional search.
    /// But still Zalau -> Tiburg lasts 2 minutes, so set some reasonable timeout.
    size_t constexpr kMaxVertices = 15;
    uint64_t constexpr kTimeoutMilliS = 30 * 1000;
    base::Timer timer;

    using AlgoT = AStarAlgorithm<Vertex, Edge, Weight>;
    auto const result = AlgoT().FindPathBidirectionalEx(params, [&](RoutingResultT && route)
    {
      size_t const pathSize = route.m_path.size();
      ASSERT_GREATER(pathSize, 2, ());
      Segment const & beg = route.m_path[1];
      Segment const & end = route.m_path[pathSize - 2];
      if (edges.emplace(beg, end).second)
      {
        keys[0].insert(beg.GetFeatureId());
        keys[1].insert(end.GetFeatureId());
        routes.push_back({std::move(route.m_path), route.m_distance, {}});
      }

      // Stop if got needed number of vertices.
      if (keys[0].size() >= kMaxVertices && keys[1].size() >= kMaxVertices)
        return true;

      // Stop if have some routes and reached timeout.
      return (!routes.empty() && timer.ElapsedMilliseconds() > kTimeoutMilliS);
    });

    if (routes.empty() || result == AlgoT::Result::Cancelled)
      return ConvertResult<Vertex, Edge, Weight>(result);

    std::sort(routes.begin(), routes.end(),
              [](LeapsCandidate const & l, LeapsCandidate const & r) { return l.m_distance < r.m_distance; });

    candidates = TakeCandidates(starter, routes);

    // The weights are taken from the cross-mwm graph before the purge below.
    for (auto * container : {&candidates, &routes})
    {
      for (auto & c : *container)
      {
        CollapseForward_ReverseLoops(c.m_path);
        c.m_midWeight = leapsGraph.CalcMiddleCrossMwmWeight(c.m_path);
      }
    }
  }

  // Purge cross-mwm-graph cache memory before calculating subroutes for each MWM.
  // CrossMwmConnector takes a lot of memory with its weights matrix now.
  starter.GetGraph().GetCrossMwmGraph().Purge();

  // The visitor of a short leaps search reports nothing, e.g. when a few roads cross the borders.
  if (auto const percent = progress->GetPercentToReport())
    delegate.OnProgress(*percent);

  RoutesCalculator calculator(starter, threadGraphs, delegate);

  // The border segments, which are not connected with the start or with the finish.
  std::set<Segment> unreachable;
  auto const isUnreachable = [&unreachable](LeapsCandidate const & c)
  { return unreachable.contains(c.m_path[1]) || unreachable.contains(c.m_path[c.m_path.size() - 2]); };

  ASSERT(!candidates.empty(), ());
  for (bool isFirstBatch = true; !candidates.empty(); isFirstBatch = false)
  {
    // The candidates which are connected with the start and with the finish, and the weights of their routes.
    std::vector<std::pair<RouteWeight, LeapsCandidate const *>> connected;

    {
      // The first batch takes the whole share of the stage, so the next ones don't count their progress.
      progress->AppendSubProgress(
          AStarSubProgress(isFirstBatch ? kCandidatesStageContribution : kAlmostZeroContribution));
      SCOPE_GUARD(progressGuard, [&]()
      {
        if (isFirstBatch)
          progress->PushAndDropLastSubProgress();
        else
          progress->DropLastSubProgress();
      });
      // Relative to the stage: 2 legs (from the start and to the finish) for each candidate.
      double const legContribution = 0.5 / candidates.size();

      // Select best candidate by calculating start/end sub-routes and using their middle weights.
      for (auto const & c : candidates)
      {
        LOG(LDEBUG, ("Process leaps:", c.m_distance, c.m_path));

        // Several candidates of a batch can have the same border segment.
        if (isUnreachable(c))
        {
          calculator.TakeProgressShare(progress, 2 * legContribution);
          continue;
        }

        size_t const sz = c.m_path.size();
        auto const * r1 = calculator.Calc2Times(c.m_path[0], c.m_path[1], progress, legContribution);
        if (!r1)
        {
          unreachable.insert(c.m_path[1]);
          calculator.TakeProgressShare(progress, legContribution);
          continue;
        }

        auto const * r2 = calculator.Calc2Times(c.m_path[sz - 2], c.m_path[sz - 1], progress, legContribution);
        if (!r2)
        {
          unreachable.insert(c.m_path[sz - 2]);
          continue;
        }

        connected.emplace_back(r1->m_distance + c.m_midWeight + r2->m_distance, &c);
      }
    }

    // The candidates may be not found because of the cancellation.
    if (delegate.IsCancelled())
      return RouterResultCode::Cancelled;

    std::stable_sort(connected.begin(), connected.end(),
                     [](auto const & l, auto const & r) { return l.first < r.first; });

    // Calculate route for the best candidate. The middle of a candidate may be not found, because the leaps search
    // doesn't know about the avoided roads inside the maps, then try the next one.
    for (auto const & [weight, candidate] : connected)
    {
      // A failed candidate doesn't take the share of the stage, the next one starts it again.
      progress->AppendSubProgress(AStarSubProgress(1 - kLeapsStageContribution - kCandidatesStageContribution));
      SCOPE_GUARD(dropProgress, [&progress]() { progress->DropLastSubProgress(); });

      RoutingResultT result;
      auto const code = ProcessLeapsJoints(candidate->m_path, starter, progress, calculator, result);
      // The progress report of the last leg can cancel the calculation too.
      if (code == RouterResultCode::Cancelled || delegate.IsCancelled())
        return RouterResultCode::Cancelled;
      if (code == RouterResultCode::NoError)
      {
        dropProgress.release();
        progress->PushAndDropLastSubProgress();

        LOG(LDEBUG, ("Result route weight:", result.m_distance));
        subroute = std::move(result.m_path);
        return code;
      }
    }

    // No route through these candidates: try the next ones through the other border segments.
    std::erase_if(routes, isUnreachable);
    candidates = TakeCandidates(starter, routes);
  }

  return RouterResultCode::RouteNotFound;
}

void IndexRouter::SetServiceEndings(FakeEnding const & start, FakeEnding const * finish, WorldGraph & graph)
{
  // Only the car routing has the turn penalty, see EdgeEstimator::GetTurnPenaltyFactor().
  if (m_vehicleType != VehicleType::Car)
    return;

  auto const getServiceEnding = [&graph](FakeEnding const * ending) -> std::optional<ms::LatLon>
  {
    if (!ending || ending->m_projections.empty())
      return {};

    // The projections are sorted by the distance to the ending.
    auto const & segment = ending->m_projections.front().m_segment;
    if (IndexGraphStarter::IsGuidesSegment(segment))
      return {};

    auto const type = graph.GetIndexGraph(segment.GetMwmId()).GetRoadGeometry(segment.GetFeatureId()).GetHighwayType();
    if (!type || !IsServiceOrLivingStreet(*type))
      return {};
    return ending->m_originJunction.GetLatLon();
  };
  m_estimator->SetServiceEndings({getServiceEnding(&start), getServiceEnding(finish)});
}

RouterResultCode IndexRouter::AdjustRoute(Checkpoints const & checkpoints, m2::PointD const & startDirection,
                                          RouterDelegate const & delegate, Route & route)
{
  base::Timer timer;
  TrafficStash::Guard guard(m_trafficStash);
  auto graph = MakeWorldGraph(m_routingOptions);
  graph->SetMode(WorldGraphMode::NoLeaps);

  std::vector<Segment> startSegments;
  m2::PointD const & pointFrom = checkpoints.GetPointFrom();
  bool bestSegmentIsAlmostCodirectional = false;
  PointsOnEdgesSnapping snapping(*this, *graph);
  if (!snapping.FindBestSegments(pointFrom, startDirection, true /* isOutgoing */, startSegments,
                                 bestSegmentIsAlmostCodirectional))
  {
    return RouterResultCode::StartPointNotFound;
  }

  auto const & lastSubroutes = m_lastRoute->GetSubroutes();
  CHECK(!lastSubroutes.empty(), ());
  auto const & rebuiltSubroute = m_lastRoute->GetSubroute(checkpoints.GetPassedIdx());

  auto const & steps = m_lastRoute->GetSteps();
  CHECK(!steps.empty(), ());

  FakeEnding dummy{};
  auto const startEnding = MakeFakeEnding(startSegments, pointFrom, *graph);
  SetServiceEndings(startEnding, nullptr /* finish */, *graph);
  IndexGraphStarter starter(startEnding, dummy, m_lastFakeEdges->GetNumFakeEdges(), bestSegmentIsAlmostCodirectional,
                            *graph);

  starter.Append(*m_lastFakeEdges);

  // The wave looks for a way to the previous route near the new start, and its edges have the transition
  // penalties. So the previous route edges get them too, but only in the mwm of the start: the wave doesn't
  // go far, and the edges of the other mwms would load their graphs.
  NumMwmId const startMwmId = startSegments.front().GetMwmId();
  std::vector<SegmentEdge> prevEdges;
  CHECK_LESS_OR_EQUAL(rebuiltSubroute.GetEndSegmentIdx(), steps.size(), ());
  for (size_t i = rebuiltSubroute.GetBeginSegmentIdx(); i < rebuiltSubroute.GetEndSegmentIdx(); ++i)
  {
    auto const & segment = steps[i].GetSegment();
    bool const withPenalties = i > rebuiltSubroute.GetBeginSegmentIdx() && segment.GetMwmId() == startMwmId;
    prevEdges.emplace_back(segment, withPenalties ? starter.CalcRouteEdgeWeight(steps[i - 1].GetSegment(), segment)
                                                  : starter.CalcSegmentWeight(segment, EdgeEstimator::Purpose::Weight));
  }

  using Visitor = JunctionVisitor<IndexGraphStarter>;
  Visitor visitor(starter, delegate, kVisitPeriod);

  using Vertex = IndexGraphStarter::Vertex;
  using Edge = IndexGraphStarter::Edge;
  using Weight = IndexGraphStarter::Weight;

  AStarAlgorithm<Vertex, Edge, Weight> algorithm;
  AStarAlgorithm<Vertex, Edge, Weight>::Params<Visitor, AdjustLengthChecker> params(
      starter, starter.GetStartSegment(), {} /* finalVertex */, delegate.GetCancellable(), std::move(visitor),
      AdjustLengthChecker(starter));

  RoutingResult<Segment, RouteWeight> result;
  auto const resultCode = ConvertResult<Vertex, Edge, Weight>(algorithm.AdjustRoute(params, prevEdges, result));
  if (resultCode != RouterResultCode::NoError)
    return resultCode;

  CHECK_GREATER_OR_EQUAL(result.m_path.size(), 2, ());
  CHECK(IndexGraphStarter::IsFakeSegment(result.m_path.front()), ());
  CHECK(IndexGraphStarter::IsFakeSegment(result.m_path.back()), ());

  std::vector<Route::SubrouteAttrs> subroutes;
  PushPassedSubroutes(checkpoints, subroutes);

  size_t subrouteOffset = result.m_path.size();
  // Append() above copied starter's finish ending from m_lastFakeEdges: it is the whole route's final
  // destination, which differs from this leg's finish while an intermediate checkpoint is pending.
  auto const & startProjection = starter.GetJunction(result.m_path[1], true /* front */);
  subroutes.emplace_back(WithProjectionAltitude(starter.GetStartJunction(), startProjection),
                         rebuiltSubroute.GetFinish(), 0 /* beginSegmentIdx */, subrouteOffset);

  for (size_t i = checkpoints.GetPassedIdx() + 1; i < lastSubroutes.size(); ++i)
  {
    auto const & subroute = lastSubroutes[i];

    for (size_t j = subroute.GetBeginSegmentIdx(); j < subroute.GetEndSegmentIdx(); ++j)
      result.m_path.push_back(steps[j].GetSegment());

    subroutes.emplace_back(subroute, subrouteOffset);
    subrouteOffset = subroutes.back().GetEndSegmentIdx();
  }

  CHECK_EQUAL(result.m_path.size(), subrouteOffset, ());

  route.SetSubroutes(std::move(subroutes), checkpoints.GetPassedIdx());

  auto const redressResult = RedressRoute(result.m_path, delegate.GetCancellable(), starter, route);
  if (redressResult != RouterResultCode::NoError)
    return redressResult;

  LOG(LINFO, ("Adjust route, elapsed:", timer.ElapsedSeconds(), ", prev start:", checkpoints,
              ", prev route:", steps.size(), ", new route:", result.m_path.size()));

  return RouterResultCode::NoError;
}

std::unique_ptr<WorldGraph> IndexRouter::MakeWorldGraph(RoutingOptions graphAvoids)
{
  return MakeWorldGraph(graphAvoids, m_dataSource, nullptr /* sharedData */);
}

std::unique_ptr<WorldGraph> IndexRouter::MakeWorldGraph(RoutingOptions graphAvoids, MwmDataSource & dataSource,
                                                        SharedIndexGraphData * sharedData)
{
  // The walking setting covers both grades, which stay distinct on road segments for warnings.
  if (graphAvoids.Has(RoutingOptions::DifficultTrail))
    graphAvoids.Add(RoutingOptions::ExpertTrail);
  // The graphs of the other search threads avoid the same roads.
  if (&dataSource == &m_dataSource)
    LOG(LINFO, ("Avoid next roads:", graphAvoids));

  auto crossMwmGraph = std::make_unique<CrossMwmGraph>(
      m_numMwmIds, m_numMwmTree, m_vehicleType == VehicleType::Transit ? VehicleType::Pedestrian : m_vehicleType,
      m_countryRectFn, dataSource);

  auto indexGraphLoader = IndexGraphLoader::Create(
      m_vehicleType == VehicleType::Transit ? VehicleType::Pedestrian : m_vehicleType, m_loadAltitudes,
      m_vehicleModelFactory, m_estimator, dataSource, graphAvoids, m_currentTimeGetter, sharedData);

  if (m_vehicleType != VehicleType::Transit)
  {
    auto graph =
        std::make_unique<SingleVehicleWorldGraph>(std::move(crossMwmGraph), std::move(indexGraphLoader), m_estimator,
                                                  MwmHierarchyHandler(m_numMwmIds, m_countryParentNameGetterFn));
    graph->SetRoutingOptions(graphAvoids);
    return graph;
  }

  auto transitGraphLoader = TransitGraphLoader::Create(dataSource, m_estimator);
  return std::make_unique<TransitWorldGraph>(std::move(crossMwmGraph), std::move(indexGraphLoader),
                                             std::move(transitGraphLoader), m_estimator);
}

int IndexRouter::PointsOnEdgesSnapping::Snap(m2::PointD const & start, m2::PointD const & finish,
                                             m2::PointD const & direction, FakeEnding & startEnding,
                                             FakeEnding & finishEnding, bool & startIsCodirectional)
{
  if (m_startSegments.empty())  // A first call for the first starting point
  {
    FillFinishSegments(finish);

    if (!FindBestSegments(start, direction, true /* isOutgoing */, m_startSegments, startIsCodirectional))
      return m_hasOnlyDeadEnds ? 3 : 1;
  }

  std::vector<Segment> finishSegments;
  bool dummy;
  if (!FindBestSegments(finish, {} /* direction */, false /* isOutgoing */, finishSegments, dummy))
    return m_hasOnlyDeadEnds ? 3 : 2;

  // One of startEnding or finishEnding will be empty here.
  if (startEnding.m_projections.empty())
    startEnding = MakeFakeEnding(m_startSegments, start, m_graph);

  if (finishEnding.m_projections.empty())
    finishEnding = MakeFakeEnding(finishSegments, finish, m_graph);

  return 0;
}

void IndexRouter::PointsOnEdgesSnapping::FillFinishSegments(m2::PointD const & finish)
{
  auto const rect = mercator::RectByCenterXYAndSizeInMeters(finish, kFirstSearchDistanceM);
  auto const closestRoads = m_router.m_roadGraph.FindRoads(rect, [this](FeatureID const & fid)
  {
    auto const & info = fid.m_mwmId.GetInfo();
    return m_router.m_numMwmIds->ContainsFile(info->GetLocalFile().GetCountryFile());
  });

  // These roads aren't checked for dead ends: take their handles before any Edge is made, see EraseIfDeadEnd().
  for (auto const & road : closestRoads)
    m_router.m_dataSource.GetNumMwmId(road.m_featureId.m_mwmId);

  std::vector<EdgeProjectionT> edges;
  RoadsToNearestEdges(finish, closestRoads, nullptr /* isGood */, edges);

  m_finishSegments.clear();
  for (auto const & edge : edges)
    m_finishSegments.insert(ConvertEdgeToSegment(*m_router.m_numMwmIds, edge.first));
}

void IndexRouter::PointsOnEdgesSnapping::EraseIfDeadEnd(m2::PointD const & checkpoint, bool isOutgoing,
                                                        std::vector<RoadInfoT> & roads,
                                                        std::set<Segment> & deadEnds) const
{
  // |deadEnds| cache is necessary to minimize number of calls a time consumption IsDeadEnd() method.
  base::EraseIf(roads, [&](RoadInfoT const & fullRoadInfo)
  {
    auto const & junctions = fullRoadInfo.m_roadInfo.m_junctions;
    CHECK_GREATER_OR_EQUAL(junctions.size(), 2, ());
    auto const squaredDistAndIndex = m2::CalcMinSquaredDistance(junctions.begin(), junctions.end(), checkpoint);

    // Note. Checking if an edge goes to a dead end is a time consumption process.
    // So the number of checked edges should be minimized as possible.
    // Below a heuristic is used. If the closest to |checkpoint| segment of a feature
    // in forward direction is a dead end all segments of the feature is considered as dead ends.
    // The scan doesn't keep the mwm alive, and a map update during it deregisters the scanned version:
    // take the handle (it throws if the versions differ) before any Edge is made of the retained roads.
    auto const & featureId = fullRoadInfo.m_featureId;
    Segment const segment(m_router.m_dataSource.GetNumMwmId(featureId.m_mwmId), featureId.m_index,
                          squaredDistAndIndex.second, true /* forward */);
    return m_isolated.contains(segment) || IsDeadEndCached(segment, isOutgoing, false /* useRoutingOptions */, m_graph,
                                                           GetOtherEnding(isOutgoing), deadEnds);
  });
}

bool IndexRouter::PointsOnEdgesSnapping::ExcludeIsolatedEndings(FakeEnding const & start, bool canMoveStart,
                                                                FakeEnding const & finish, bool canMoveFinish)
{
  // Snapping needs edges without leaps, while a failed search may leave the graph in the LeapsOnly mode.
  m_graph.SetMode(WorldGraphMode::NoLeaps);

  auto const exclude = [&](FakeEnding const & ending, FakeEnding const & other, bool isOutgoing)
  {
    std::set<Segment> cluster;
    if (!IsIsolatedEnding(ending, other, isOutgoing, m_graph, cluster))
      return false;
    m_isolated.merge(cluster);
    return true;
  };

  bool const isStartIsolated = canMoveStart && exclude(start, finish, true /* isOutgoing */);
  bool const isFinishIsolated = canMoveFinish && exclude(finish, start, false /* isOutgoing */);
  if (!isStartIsolated && !isFinishIsolated)
    return false;

  m_isStartIsolated |= isStartIsolated;
  m_isFinishIsolated |= isFinishIsolated;

  // Snap the next variant from scratch.
  if (canMoveStart)
    m_startSegments.clear();
  return true;
}

// static
bool IndexRouter::PointsOnEdgesSnapping::IsFencedOff(m2::PointD const & point, EdgeProjectionT const & edgeProjection,
                                                     std::vector<RoadInfoT> const & fences)
{
  auto const & edge = edgeProjection.first;
  auto const & projPoint = edgeProjection.second.GetPoint();

  for (auto const & fence : fences)
  {
    auto const & featureGeom = fence.m_roadInfo.m_junctions;
    for (size_t i = 1; i < featureGeom.size(); ++i)
    {
      auto const & fencePointFrom = featureGeom[i - 1];
      auto const & fencePointTo = featureGeom[i];
      if (IsTheSameSegments(fencePointFrom.GetPoint(), fencePointTo.GetPoint(), edge.GetStartPoint(),
                            edge.GetEndPoint()))
      {
        continue;
      }

      // If two segment are connected with its ends it's also considered as an
      // intersection according to m2::SegmentsIntersect(). On the other hand
      // it's possible that |projPoint| is an end point of |edge| and |edge|
      // is connected with other edges. To prevent fencing off such edges with their
      // neighboring edges the condition !m2::IsPointOnSegment() is added.
      if (m2::SegmentsIntersect(point, projPoint, fencePointFrom.GetPoint(), fencePointTo.GetPoint()) &&
          !m2::IsPointOnSegment(projPoint, fencePointFrom.GetPoint(), fencePointTo.GetPoint()))
      {
        return true;
      }
    }
  }
  return false;
}

// static
void IndexRouter::PointsOnEdgesSnapping::RoadsToNearestEdges(m2::PointD const & point,
                                                             std::vector<RoadInfoT> const & roads,
                                                             IsEdgeProjGood const & isGood,
                                                             std::vector<EdgeProjectionT> & edgeProj)
{
  NearestEdgeFinder finder(point, isGood);
  for (auto const & road : roads)
    finder.AddInformationSource(road);

  finder.MakeResult(edgeProj, kMaxRoadCandidates);
}

// static
bool IndexRouter::PointsOnEdgesSnapping::FindClosestCodirectionalEdge(m2::PointD const & point,
                                                                      m2::PointD const & direction,
                                                                      std::vector<EdgeProjectionT> const & candidates,
                                                                      Edge & closestCodirectionalEdge)
{
  double constexpr kInvalidDist = std::numeric_limits<double>::max();
  double squareDistToClosestCodirectionalEdgeM = kInvalidDist;

  IndexRouter::BestEdgeComparator bestEdgeComparator(point, direction);
  if (!bestEdgeComparator.IsDirectionValid())
    return false;

  for (auto const & c : candidates)
  {
    auto const & edge = c.first;
    if (!bestEdgeComparator.IsAlmostCodirectional(edge))
      continue;

    double const distM = bestEdgeComparator.GetSquaredDist(edge);
    if (distM >= squareDistToClosestCodirectionalEdgeM)
      continue;

    closestCodirectionalEdge = edge;
    squareDistToClosestCodirectionalEdgeM = distM;
  }

  return squareDistToClosestCodirectionalEdgeM != kInvalidDist;
}

bool IndexRouter::PointsOnEdgesSnapping::FindBestSegments(m2::PointD const & checkpoint, m2::PointD const & direction,
                                                          bool isOutgoing, std::vector<Segment> & bestSegments,
                                                          bool & bestSegmentIsAlmostCodirectional)
{
  double constexpr kDeadEndSearchDistanceM = 500.0;

  std::vector<Edge> bestEdges;
  double bestEdgesRadiusM = 0.0;

  // Snap to the closest segments first, but keep widening the search radius while we have too few
  // candidates, so A* can choose the best start/finish segment among several alternatives instead of
  // being locked onto the first (often not the best) nearby road. The intentional single codirectional
  // pick (a car starting in a known direction) short-circuits and is never widened.
  // An ending, which is snapped again out of an isolated cluster (see ExcludeIsolatedEndings()), takes the roads
  // within the first radius only. This distance limit is important: the cluster may be a real island (a village
  // or a gated area without a mapped connection), where RouteNotFound is right, and widening to 2 km would build
  // a long, slow route far from the point. A cluster cut off by a mapping gap has the streets within the first radius.
  // An ending, whose roads within the first radius are all dead ends (small clusters), takes the roads within
  // kDeadEndSearchDistanceM for the same reason. It is enough to leave service roads, which cars reach via
  // private streets only, for a parking nearby (#14034).
  bool const isIsolated = isOutgoing ? m_isStartIsolated : m_isFinishIsolated;
  double maxRadiusM = isIsolated ? kFirstSearchDistanceM : std::numeric_limits<double>::max();
  for (double const radiusM : {double(kFirstSearchDistanceM), kDeadEndSearchDistanceM, 2000.0})
  {
    if (radiusM > maxRadiusM)
      break;
    if (!FindBestEdges(checkpoint, direction, isOutgoing, radiusM, bestEdges, bestSegmentIsAlmostCodirectional))
    {
      if (radiusM == kFirstSearchDistanceM && m_hasOnlyDeadEnds)
        maxRadiusM = std::min(maxRadiusM, kDeadEndSearchDistanceM);
      continue;
    }
    bestEdgesRadiusM = radiusM;
    if (bestSegmentIsAlmostCodirectional || bestEdges.size() >= kMinRoadCandidates)
      break;
  }

  if (bestEdges.empty())
    return false;

  bestSegments.clear();
  for (auto const & edge : bestEdges)
    bestSegments.emplace_back(ConvertEdgeToSegment(*m_router.m_numMwmIds, edge));

  if (isOutgoing)
  {
    // Fill |m_startSegmentsNear|: the candidates are sorted by distance.
    m_startSegmentsNear.clear();
    for (auto const & segment : bestSegments)
      if (bestEdgesRadiusM == kFirstSearchDistanceM || segment == bestSegments[0] || segment.IsInverse(bestSegments[0]))
        m_startSegmentsNear.insert(segment);
  }

  return true;
}

bool IndexRouter::PointsOnEdgesSnapping::FindBestEdges(m2::PointD const & checkpoint, m2::PointD const & direction,
                                                       bool isOutgoing, double closestEdgesRadiusM,
                                                       std::vector<Edge> & bestEdges,
                                                       bool & bestSegmentIsAlmostCodirectional)
{
  auto const rect = mercator::RectByCenterXYAndSizeInMeters(checkpoint, closestEdgesRadiusM);
  auto closestRoads = m_router.m_roadGraph.FindRoads(rect, [this](FeatureID const & fid)
  {
    auto const & info = fid.m_mwmId.GetInfo();
    return m_router.m_numMwmIds->ContainsFile(info->GetLocalFile().GetCountryFile());
  });

  std::set<Segment> deadEnds[2];
  // Removing all dead ends from |closestRoads|. Then some candidates will be taken from |closestRoads|.
  // It's necessary to remove all dead ends for all |closestRoads| before IsFencedOff().
  // If to remove all fenced off by other features from |checkpoint| candidates at first,
  // only dead ends candidates may be left. And then the dead end candidates will be removed
  // as well as dead ends. It often happens near airports.
  bool const hasRoads = !closestRoads.empty();
  EraseIfDeadEnd(checkpoint, isOutgoing, closestRoads, deadEnds[0]);
  m_hasOnlyDeadEnds = hasRoads && closestRoads.empty();

  // Sorting from the closest features to the further ones. The idea is the closer
  // a feature to a |checkpoint| the more chances that it crosses the segment
  // |checkpoint|, projections of |checkpoint| on feature edges. It confirmed with benchmarks.
  std::sort(closestRoads.begin(), closestRoads.end(), [&checkpoint](RoadInfoT const & lhs, RoadInfoT const & rhs)
  {
    auto const & lj = lhs.m_roadInfo.m_junctions;
    auto const & rj = rhs.m_roadInfo.m_junctions;
    ASSERT(!lj.empty() && !rj.empty(), ());

    return checkpoint.SquaredLength(lj[0].GetPoint()) < checkpoint.SquaredLength(rj[0].GetPoint());
  });

  // Note about necessity of removing dead ends twice.
  // At first, only real dead ends and roads which are not correct according to |worldGraph|
  // are removed in EraseIfDeadEnd() function. It's necessary to prepare correct road network
  // (|closestRoads|) which will be used in IsFencedOff() method later and |closestRoads|
  // should contain all roads independently of routing options to prevent crossing roads
  // which are switched off in RoutingOptions.
  // Then in |IsDeadEndCached(..., true /* useRoutingOptions */, ...)| below we ignore
  // candidates that become dead ends with the routing options applied.
  auto const isGood = [&](EdgeProjectionT const & edgeProj)
  {
    auto const segment = ConvertEdgeToSegment(*m_router.m_numMwmIds, edgeProj.first);
    if (IsDeadEndCached(segment, isOutgoing, true /* useRoutingOptions */, m_graph, GetOtherEnding(isOutgoing),
                        deadEnds[1]))
    {
      return false;
    }

    // Removing all candidates which are fenced off by the road graph (|closestRoads|) from |checkpoint|.
    return !IsFencedOff(checkpoint, edgeProj, closestRoads);
  };

  // Getting closest edges from |closestRoads| if they are correct according to isGood() function.
  std::vector<EdgeProjectionT> candidates;
  RoadsToNearestEdges(checkpoint, closestRoads, isGood, candidates);

  if (candidates.empty())
    return false;

  // Looking for the closest codirectional edge. If it's not found add all good candidates.
  Edge closestCodirectionalEdge;
  bestSegmentIsAlmostCodirectional =
      FindClosestCodirectionalEdge(checkpoint, direction, candidates, closestCodirectionalEdge);

  if (bestSegmentIsAlmostCodirectional)
  {
    bestEdges = {closestCodirectionalEdge};
  }
  else
  {
    bestEdges.clear();
    for (auto const & c : candidates)
      bestEdges.emplace_back(c.first);
  }

  return true;
}

void IndexRouter::RoutesCalculator::PushAndReportProgress(ProgressPtrT const & progress) const
{
  progress->PushAndDropLastSubProgress();
  if (auto const percent = progress->GetPercentToReport())
    m_delegate.OnProgress(*percent);
}

void IndexRouter::RoutesCalculator::TakeProgressShare(ProgressPtrT const & progress, double progressCoef) const
{
  progress->AppendSubProgress(AStarSubProgress(progressCoef));
  PushAndReportProgress(progress);
}

IndexRouter::RoutingResultT const * IndexRouter::RoutesCalculator::Calc(Segment const & beg, Segment const & end,
                                                                        ProgressPtrT const & progress,
                                                                        double progressCoef)
{
  // Don't start a new search after the cancellation. The callers tell it from a not found route by IsCancelled().
  if (m_delegate.IsCancelled())
    return nullptr;

  // The route from the cache takes its share of the progress too.
  std::pair const key(beg, end);
  if (auto const it = m_cache.find(key); it != m_cache.end())
  {
    TakeProgressShare(progress, progressCoef);
    return &it->second;
  }

  // The other variants and candidates of the route ask for a not found leg again, and its search is the longest
  // one: it visits everything reachable.
  std::tuple const failedKey(beg, end, m_starter.GetMode());
  if (m_failed.contains(failedKey))
    return nullptr;

  progress->AppendSubProgress({m_starter.GetPoint(beg, true), m_starter.GetPoint(end, true), progressCoef});
  // The calculation can throw, e.g. MwmDataSource does it when the route build is cancelled.
  SCOPE_GUARD(dropProgress, [&progress]() { progress->DropLastSubProgress(); });

  LOG(LDEBUG, ("Calculating sub-route:", beg, end));
  RoutingResultT res;
  auto const code = FindJointPath(m_starter, beg, end, m_threadGraphs, m_delegate, progress, res);
  if (code != JointsAlgorithm::Result::OK)
  {
    // A cancelled search says nothing about the leg.
    if (code == JointsAlgorithm::Result::NoPath)
      m_failed.insert(failedKey);
    return nullptr;
  }
  LOG(LDEBUG, ("Sub-route weight:", res.m_distance));
  CHECK(!res.Empty(), ());

  dropProgress.release();
  PushAndReportProgress(progress);
  return &m_cache.emplace(key, std::move(res)).first->second;
}

IndexRouter::RoutingResultT const * IndexRouter::RoutesCalculator::Calc2Times(Segment const & beg, Segment const & end,
                                                                              ProgressPtrT const & progress,
                                                                              double progressCoef)
{
  /// @see RussiaMoscow_ItalySienaCenter_SplittedMotorway
  /// Enter Tuscany motorway (43.5016115, 11.1872607) is splitted by MWM boundaries many times.

  m_starter.GetGraph().SetMode(WorldGraphMode::JointSingleMwm);
  auto const * r = Calc(beg, end, progress, progressCoef);
  if (r == nullptr)
  {
    m_starter.GetGraph().SetMode(WorldGraphMode::Joints);
    r = Calc(beg, end, progress, progressCoef);
    if (r == nullptr)
      TakeProgressShare(progress, progressCoef);
  }
  return r;
}

RouterResultCode IndexRouter::ProcessLeapsJoints(std::vector<Segment> const & input, IndexGraphStarter & starter,
                                                 std::shared_ptr<AStarProgress> const & progress,
                                                 RoutesCalculator & calculator, RoutingResultT & result)
{
  LOG(LDEBUG, ("Process input:", input));

  // { fake, mwmId1, mwmId2, mwmId2, mwmId3, .. pairs of ids .. , fake }.
  ASSERT_GREATER_OR_EQUAL(input.size(), 4, ());
  ASSERT(input.size() % 2 == 0, ());

  WorldGraph & worldGraph = starter.GetGraph();

  // While route building in LeapOnly mode we estimate start to mwm exit distance. This estimation may
  // be incorrect and it causes appearance of unneeded loops: route goes from start to wrongly selected mwm exit,
  // then we have small unneeded leap in other mwm which returns us to start mwm, then we have leap in start mwm
  // to the correct start mwm exit and then we have normal route.
  // |input| mwm ids for such case look like
  // { fake, startId, otherId, otherId, startId, startId, .. pairs of ids for other leaps .. , finishId, fake }.

  // Stable solution here is to calculate all routes with and without loops, and choose the best one.
  // https://github.com/organicmaps/organicmaps/issues/821
  // https://github.com/organicmaps/organicmaps/issues/2085
  // https://github.com/organicmaps/organicmaps/issues/5069

  buffer_vector<size_t, 4> arrBeg, arrEnd;
  size_t const begIdx = 1;
  size_t const endIdx = input.size() - 2;

  auto const firstMwmId = input[begIdx].GetMwmId();
  for (size_t i = begIdx; i < endIdx; ++i)
    if (input[i].GetMwmId() == firstMwmId && (i % 2 == 1))
      arrBeg.push_back(i);

  auto const lastMwmId = input[endIdx].GetMwmId();
  for (size_t i = endIdx; i > begIdx; --i)
    if (input[i].GetMwmId() == lastMwmId && (i % 2 == 0))
      arrEnd.push_back(i);

  size_t const variantsCount = arrBeg.size() * arrEnd.size();
  ASSERT(variantsCount > 0, ());

  for (size_t startLeapEnd : arrBeg)
    for (size_t finishLeapStart : arrEnd)
    {
      size_t maxStart = 0;

      auto const runAStarAlgorithm = [&](size_t start, size_t end, WorldGraphMode mode)
      {
        ASSERT_LESS(start, input.size(), ());
        ASSERT_LESS(end, input.size(), ());

        maxStart = std::max(maxStart, start);
        auto const contribCoef = static_cast<double>(end - maxStart + 1) / input.size() / variantsCount;

        // VNG: I don't like this strategy with clearing previous caches, taking into account
        // that all MWMs were quite likely already loaded before in calculating Leaps path.
        // Clear previous loaded graphs to not spend too much memory at one time.
        // worldGraph.ClearCachedGraphs();
        worldGraph.SetMode(mode);

        return calculator.Calc(input[start], input[end], progress, contribCoef);
      };

      // The views of the cached legs, |calculator| keeps them.
      std::vector<std::span<Segment const>> paths;
      auto const tryBuildRoute = [&](size_t start, size_t end, WorldGraphMode mode)
      {
        auto const * res = runAStarAlgorithm(start, end, mode);
        if (res)
        {
          std::span<Segment const> path = res->m_path;
          if (start > 0)
          {
            // The enter is the twin of the exit from the previous mwm, or an adjacent segment of the same road, see
            // CrossMwmConnector::GetTransition().
            Segment const & exit = input[start - 1];
            Segment const & enter = input[start];
            if (enter.GetSegmentIdx() == exit.GetSegmentIdx())
            {
              path = path.subspan(1);
            }
            else if (enter.IsForward() == (enter.GetSegmentIdx() < exit.GetSegmentIdx()))
            {
              // The enter is passed before the exit, so the legs overlap. Join them at the point between these two
              // segments: the next leg can turn away there.
              ASSERT(!paths.empty(), ());
              path = path.subspan(1);
              Segment const exitCopy(enter.GetMwmId(), enter.GetFeatureId(), exit.GetSegmentIdx(), exit.IsForward());
              if (auto & prev = paths.back(); !prev.empty() && prev.back() == exit)
              {
                prev = prev.first(prev.size() - 1);
              }
              else if (!path.empty() && path[0] == exitCopy)
              {
                // The start is projected on the exit, so the previous leg ends with its part. Keep this part and drop
                // the whole exit from the next leg.
                path = path.subspan(1);
              }
            }
            // Otherwise the enter is the next segment after the exit: nothing to drop.
          }
          paths.push_back(path);
        }
        else if (!calculator.IsCancelled())
        {
          // This may happen when "Avoid roads option" is enabled.
          // Cross-mwm LeapsGraph returns paths regardless of this option.
          LOG(LINFO, ("Can not find path from:", starter.GetPoint(input[start], input[start].IsForward()),
                      "to:", starter.GetPoint(input[end], input[end].IsForward())));
        }

        return res;
      };

      bool isFound = true;
      size_t lastPrev = 0;
      RouteWeight currentWeight = GetAStarWeightZero<RouteWeight>();
      RouteWeight lastWeight = currentWeight;

      for (size_t i = startLeapEnd; i <= finishLeapStart; ++i)
      {
        size_t prev, next;
        if (i == startLeapEnd)
        {
          prev = 0;
          next = i;
        }
        else if (i == finishLeapStart)
        {
          prev = i;
          next = input.size() - 1;
        }
        else
        {
          prev = i;
          next = i + 1;
        }

        RoutingResultT const * res = nullptr;
        if (res = tryBuildRoute(prev, next, WorldGraphMode::JointSingleMwm); !res)
        {
          if (calculator.IsCancelled())
            return RouterResultCode::Cancelled;

          // As written above, it may happen when "Avoid option" is enabled.
          // Possibile recover here is to shift |prev| and |next| to skip this "bad" MWM, and build a new
          // (mode = Joints) route (via several MWMs).
          // https://github.com/organicmaps/organicmaps/issues/5695

          /// @todo Anyway, this _recovering_ is a crutch. Should compare result.m_distance on caller side
          /// and call ProcessLeapsJoints for the next candidates also when the "best" one is found.
          /// "Cross MWMs" together with "Avoid options" doesn't guarantee a best route, because
          /// cross-mwm graph keeps only _clean_ (no any avoids) weights.

          if (prev > 0)
          {
            // Replace the previous leg.
            prev = lastPrev;
            currentWeight = lastWeight;
            paths.pop_back();
          }

          if (next + 2 > finishLeapStart)
            next = input.size() - 1;
          else
            next += 2;

          if (res = tryBuildRoute(prev, next, WorldGraphMode::Joints); !res)
          {
            if (calculator.IsCancelled())
              return RouterResultCode::Cancelled;

            // Another variant may skip the bad leg.
            isFound = false;
            break;
          }
        }

        lastPrev = prev;
        lastWeight = currentWeight;
        i = next;

        currentWeight += res->m_distance;
      }

      if (!isFound)
        continue;

      // Update final result if new route is better.
      LOG(LDEBUG, ("Got a route:", startLeapEnd, finishLeapStart, currentWeight));
      if (result.Empty() || currentWeight < result.m_distance)
      {
        if (!result.Empty())
        {
          LOG(LDEBUG, ("Found better route, old weight =", result.m_distance, "new weight =", currentWeight));
          result.Clear();
        }

        for (auto const & e : paths)
          result.m_path.insert(result.m_path.end(), e.begin(), e.end());

        result.m_distance = currentWeight;
      }
    }

  return result.Empty() ? RouterResultCode::RouteNotFound : RouterResultCode::NoError;
}

RouterResultCode IndexRouter::RedressRoute(std::vector<Segment> const & segments, base::Cancellable const & cancellable,
                                           IndexGraphStarter & starter, Route & route)
{
  CHECK(!segments.empty(), ());
  IndexGraphStarter::CheckValidRoute(segments);

  size_t const segsCount = segments.size();
  RouteJunctions junctions;
  junctions.reserve(segsCount + 1);
  geometry::Altitudes routeAltitudes;
  routeAltitudes.reserve(segsCount + 1);

  for (size_t i = 0; i <= segsCount; ++i)
  {
    auto const & junction = starter.GetRouteJunction(segments, i);
    junctions.push_back(junction.ToPointWithAltitude());
    routeAltitudes.push_back(junction.GetRouteAltitude());
  }

  // The graph's endpoint altitudes average its snap candidates. Only the selected projection
  // supplies the height of an endpoint in the finished route, including its duplicated junctions.
  for (auto const & subroute : route.GetSubroutes())
  {
    if (subroute.GetSize() == 0)
      continue;
    auto const begin = subroute.GetBeginSegmentIdx();
    auto const end = subroute.GetEndSegmentIdx();
    ASSERT_GREATER_OR_EQUAL(subroute.GetSize(), 2, (begin, end));
    ASSERT_LESS_OR_EQUAL(end, segsCount, (begin, end));
    routeAltitudes[begin] = routeAltitudes[begin + 1] = subroute.GetStart().GetAltitude();
    routeAltitudes[end - 1] = subroute.GetFinish().GetAltitude();
  }
  routeAltitudes.back() = route.GetSubroutes().back().GetFinish().GetAltitude();

  IndexRoadGraph roadGraph(starter, segments, junctions, m_dataSource);
  starter.GetGraph().SetMode(WorldGraphMode::NoLeaps);

  std::vector<double> times;
  times.reserve(segments.size());

  // Time at first route point - weight of first segment.
  double time = starter.CalculateETAWithoutPenalty(segments.front());
  times.emplace_back(time);

  for (size_t i = 1; i < segments.size(); ++i)
  {
    time += starter.CalculateETA(segments[i - 1], segments[i], static_cast<time_t>(time));
    times.emplace_back(time);
  }

  m_directionsEngine->SetVehicleType(m_vehicleType);
  ReconstructRoute(*m_directionsEngine, roadGraph, cancellable, junctions, routeAltitudes, times, route);

  if (cancellable.IsCancelled())
    return RouterResultCode::Cancelled;

  if (!route.IsValid())
  {
    LOG(LERROR, ("RedressRoute failed, segmenst count =", segments.size()));
    return RouterResultCode::RouteNotFoundRedressRouteError;
  }

  auto & worldGraph = starter.GetGraph();

  /// @todo I suspect that we can avoid calculating segments inside ReconstructRoute
  /// and use original |segments| (IndexRoadGraph::GetRouteSegments).
#ifdef DEBUG
  if (!m_guides.IsActive())
  {
    auto const & rSegments = route.GetRouteSegments();
    ASSERT_EQUAL(segsCount, rSegments.size(), ());
    for (size_t i = 0; i < segsCount; ++i)
      if (segments[i].IsRealSegment())
        ASSERT_EQUAL(segments[i], rSegments[i].GetSegment(), ());
  }
#endif

  for (auto & routeSegment : route.GetRouteSegments())
  {
    auto & segment = routeSegment.GetSegment();
    routeSegment.SetTransitInfo(worldGraph.GetTransitInfo(segment));

    if (!m_guides.IsActive())
      routeSegment.SetRoadTypes(starter.GetRoutingOptions(segment));

    if (m_vehicleType == VehicleType::Car)
    {
      if (segment.IsRealSegment())
      {
        if (!AreSpeedCamerasProhibited(segment.GetMwmId()))
          routeSegment.SetSpeedCameraInfo(worldGraph.GetSpeedCamInfo(segment));

        if (m_trafficStash)
          routeSegment.SetTraffic(m_trafficStash->GetSpeedGroup(segment));

        routeSegment.SetSpeedLimit(worldGraph.GetSpeedLimit(segment));
      }
    }

    /// @todo By VNG: I suspect that we should convert the |segment| to a real one first, and fetch
    /// MaxSpeed, SpeedCamera, SpeedGroup, RoadTypes then, but current speed camera tests fail:
    /// speed_camera_notifications_tests.cpp
    if (!segment.IsRealSegment())
      starter.ConvertToReal(segment);
  }

  std::vector<platform::CountryFile> speedCamProhibited;
  FillSpeedCamProhibitedMwms(segments, speedCamProhibited);
  route.SetMwmsPartlyProhibitedForSpeedCams(std::move(speedCamProhibited));

  route.SetWarnings(CollectRouteWarnings(segments, junctions, m_dataSource));
  if (m_vehicleType != VehicleType::Transit)
    route.SetRoadRoutingPreferences({m_vehicleType, m_routingOptions, m_estimator->GetStrategy()});

  return RouterResultCode::NoError;
}

bool IndexRouter::AreSpeedCamerasProhibited(NumMwmId mwmID) const
{
  if (routing::AreSpeedCamerasProhibited(m_numMwmIds->GetFile(mwmID)))
  {
    // Not a big overhead here, but can cache flag in IndexRouter and reset it via
    // Framework -> RoutingSession -> IndexRouter.
    bool enabled = false;
    settings::TryGet(kDebugSpeedCamSetting, enabled);
    return !enabled;
  }
  return false;
}

bool IndexRouter::AreMwmsNear(IndexGraphStarter const & starter) const
{
  auto const & startMwmIds = starter.GetStartMwms();
  auto const & finishMwmIds = starter.GetFinishMwms();
  for (auto const startMwmId : startMwmIds)
  {
    m2::RectD const & rect = m_countryRectFn(m_numMwmIds->GetFile(startMwmId).GetName());
    if (ForAnyNumMwmInRect(*m_numMwmTree, rect, [&finishMwmIds](NumMwmId id) { return finishMwmIds.contains(id); }))
      return true;
  }

  return ms::DistanceOnEarth(starter.GetStartJunction().GetLatLon(), starter.GetFinishJunction().GetLatLon()) <
         kCloseMwmPointsDistanceM;
}

bool IndexRouter::DoesTransitSectionExist(NumMwmId numMwmId)
{
  return m_dataSource.GetSectionStatus(numMwmId, TRANSIT_FILE_TAG) == MwmDataSource::SectionExists;
}

RouterResultCode IndexRouter::ConvertTransitResult(std::set<NumMwmId> const & mwmIds, RouterResultCode resultCode)
{
  if (m_vehicleType != VehicleType::Transit || resultCode != RouterResultCode::RouteNotFound)
    return resultCode;

  for (auto const mwmId : mwmIds)
  {
    CHECK_NOT_EQUAL(mwmId, kFakeNumMwmId, ());
    if (!DoesTransitSectionExist(mwmId))
      return RouterResultCode::TransitRouteNotFoundNoNetwork;
  }

  return RouterResultCode::TransitRouteNotFoundTooLongPedestrian;
}

void IndexRouter::FillSpeedCamProhibitedMwms(std::vector<Segment> const & segments,
                                             std::vector<platform::CountryFile> & speedCamProhibitedMwms) const
{
  CHECK(m_numMwmIds, ());

  std::set<NumMwmId> mwmIds;
  for (auto const & s : segments)
    mwmIds.emplace(s.GetMwmId());

  for (auto const id : mwmIds)
  {
    if (id == kFakeNumMwmId)
      continue;

    auto const & country = m_numMwmIds->GetFile(id);
    if (AreSpeedCamerasPartlyProhibited(country))
      speedCamProhibitedMwms.emplace_back(country);
  }
}

void IndexRouter::SetupAlgorithmMode(IndexGraphStarter & starter, bool guidesActive) const
{
  // We use NoLeaps for pedestrians and bicycles with route points near to the Guides tracks
  // because it is much easier to implement. Otherwise for pedestrians and bicycles we use Joints.
  if (guidesActive)
  {
    starter.GetGraph().SetMode(WorldGraphMode::NoLeaps);
    return;
  }

  // We use leaps for cars only. Other vehicle types do not have weights in their cross-mwm sections.
  switch (m_vehicleType)
  {
  case VehicleType::Pedestrian:
  case VehicleType::Bicycle: starter.GetGraph().SetMode(WorldGraphMode::Joints); break;
  case VehicleType::Transit: starter.GetGraph().SetMode(WorldGraphMode::NoLeaps); break;
  case VehicleType::Car:
    starter.GetGraph().SetMode(AreMwmsNear(starter) ? WorldGraphMode::Joints : WorldGraphMode::LeapsOnly);
    break;
  case VehicleType::Count: CHECK(false, ("Unknown vehicle type:", m_vehicleType)); break;
  }
}
}  // namespace routing
