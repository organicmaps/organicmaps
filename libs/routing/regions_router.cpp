#include "routing/regions_router.hpp"

#include "routing/base/astar_algorithm.hpp"
#include "routing/dummy_world_graph.hpp"
#include "routing/index_graph_starter.hpp"
#include "routing/junction_visitor.hpp"
#include "routing/regions_sparse_graph.hpp"

#include "geometry/mercator.hpp"

namespace routing
{
RegionsRouter::RegionsRouter(CountryFileGetterFn const & countryFileGetter, std::shared_ptr<NumMwmIds> numMwmIds,
                             DataSource & dataSource, RouterDelegate const & delegate, Checkpoints const & checkpoints)
  : m_countryFileGetterFn(countryFileGetter)
  , m_numMwmIds(std::move(numMwmIds))
  , m_dataSource(dataSource)
  , m_checkpoints(checkpoints)
  , m_delegate(delegate)
{
  CHECK(m_countryFileGetterFn, ());
}

bool RegionsRouter::CalculateSubrouteNoLeapsMode(IndexGraphStarter & starter, std::vector<Segment> & subroute)
{
  using Vertex = IndexGraphStarter::Vertex;
  using Edge = IndexGraphStarter::Edge;
  using Weight = IndexGraphStarter::Weight;

  using Visitor = JunctionVisitor<IndexGraphStarter>;
  uint32_t constexpr kVisitPeriod = 40;
  Visitor visitor(starter, m_delegate, kVisitPeriod);

  AStarAlgorithm<Vertex, Edge, Weight>::Params<Visitor> params(
      starter, starter.GetStartSegment(), starter.GetFinishSegment(), m_delegate.GetCancellable(), std::move(visitor));

  params.m_badReducedWeight = [](Weight const & reduced, Weight const & current)
  {
    // https://github.com/organicmaps/organicmaps/issues/333
    // Better to check relative error in cross-mwm regions graph, because it stores weights
    // in rounded meters, and we observe accumulated error like 5m per ~3500km.
    return fabs(reduced.GetWeight() / current.GetWeight()) > 1.0E-5;
  };

  RoutingResult<Vertex, Weight> routingResult;

  AStarAlgorithm<Vertex, Edge, Weight> algorithm;
  if (algorithm.FindPathBidirectional(params, routingResult) != AStarAlgorithm<Vertex, Edge, Weight>::Result::OK)
    return false;

  subroute = std::move(routingResult.m_path);
  return true;
}

void RegionsRouter::Do()
{
  m_mwmNames.clear();

  auto sparseGraph = std::make_shared<RegionsSparseGraph>(m_countryFileGetterFn, m_numMwmIds, m_dataSource);
  sparseGraph->LoadRegionsSparseGraph();

  DummyWorldGraph graph;

  for (size_t i = 0; i < m_checkpoints.GetNumSubroutes(); ++i)
  {
    if (m_countryFileGetterFn(m_checkpoints.GetPoint(i)) == m_countryFileGetterFn(m_checkpoints.GetPoint(i + 1)))
      continue;

    std::optional<FakeEnding> const startFakeEnding = sparseGraph->GetFakeEnding(m_checkpoints.GetPoint(i));
    if (!startFakeEnding)
      return;

    std::optional<FakeEnding> const finishFakeEnding = sparseGraph->GetFakeEnding(m_checkpoints.GetPoint(i + 1));
    if (!finishFakeEnding)
      return;

    IndexGraphStarter subrouteStarter(*startFakeEnding, *finishFakeEnding, 0 /* fakeNumerationStart */,
                                      false /* isStartSegmentStrictForward */, graph);

    subrouteStarter.SetRegionsGraphMode(sparseGraph);

    std::vector<Segment> subroute;
    if (!CalculateSubrouteNoLeapsMode(subrouteStarter, subroute))
      return;

    for (auto const & s : subroute)
    {
      for (bool front : {false, true})
      {
        auto const & ll = subrouteStarter.GetJunction(s, front).GetLatLon();

        std::string name = m_countryFileGetterFn(mercator::FromLatLon(ll));
        if (name.empty() && !IndexGraphStarter::IsFakeSegment(s))
          name = m_numMwmIds->GetFile(s.GetMwmId()).GetName();

        if (!name.empty())
          m_mwmNames.insert(std::move(name));
      }
    }
  }
}
}  // namespace routing
