#include "routing/index_router.hpp"

#include "routing/index_graph_starter.hpp"
#include "routing/junction_visitor.hpp"
#include "routing/router_delegate.hpp"

#include "geometry/distance_on_sphere.hpp"

#include "base/scope_guard.hpp"

#include <algorithm>
#include <queue>
#include <tuple>

namespace routing
{
namespace
{
using Parents = IndexGraphStarter::Parents<Segment>;

std::vector<Segment> PathTo(Segment s, Segment const & start, Parents const & parents)
{
  std::vector<Segment> path{s};
  while (s != start)
  {
    s = parents.at(s);
    path.push_back(s);
  }
  std::reverse(path.begin(), path.end());
  return path;
}

// Check the join with its actual incoming turns and arrival time. A route from the exit in
// isolation can start with a prohibited maneuver or use a private road to reach the finish.
std::optional<double> PublicSuffixCost(IndexGraphStarter & starter, std::vector<Segment> const & prefix,
                                       std::vector<Segment> const & suffix, RouteWeight weight, RoutingOptions avoid,
                                       RouterDelegate const & delegate)
{
  CHECK(!suffix.empty(), ());
  CHECK_EQUAL(prefix.back(), suffix.front(), ());
  Parents parents;
  for (size_t i = 1; i < prefix.size(); ++i)
    parents.emplace(prefix[i], prefix[i - 1]);
  starter.SetAStarParents(true, parents);
  SCOPE_GUARD(dropParents, [&] { starter.DropAStarParents(); });
  IndexGraphStarter::EdgeListT edges;
  for (size_t i = 1; i < suffix.size(); ++i)
  {
    if (delegate.IsCancelled())
      return {};
    auto const & next = suffix[i];
    starter.GetOutgoingEdgesList({suffix[i - 1], weight}, edges);
    auto const it = std::ranges::find(edges, next, &SegmentEdge::GetTarget);
    if (it == edges.end() || it->GetWeight().GetAccessPenalty() ||
        (starter.GetRoutingOptions(next).GetOptions() & avoid.GetOptions()) ||
        !parents.emplace(next, suffix[i - 1]).second)
      return {};
    weight += it->GetWeight();
  }
  return weight.GetWeight();
}
}  // namespace

RouterResultCode IndexRouter::FindRouteFromAvoidedRoad(IndexGraphStarter & starter, RouterDelegate const & delegate,
                                                       std::shared_ptr<AStarProgress> const & progress,
                                                       std::vector<Segment> & path)
{
  // Keep access restrictions ahead of distance: a private maintenance road can be the first turn off a motorway.
  // Among equally accessible routes, minimize distance on avoided roads, then the usual routing cost.
  using Cost = std::tuple<int, double, double>;
  struct Visit
  {
    Cost m_estimate;
    Segment m_segment;
    RouteWeight m_weight;
    bool operator>(Visit const & other) const { return m_estimate > other.m_estimate; }
  };

  auto const avoid = *m_requestRoutingOptions;
  auto const start = starter.GetStartSegment();
  auto const finish = starter.GetFinishSegment();
  starter.GetGraph().SetMode(WorldGraphMode::NoLeaps);
  Parents parents;
  starter.SetAStarParents(true, parents);
  SCOPE_GUARD(dropParents, [&] { starter.DropAStarParents(); });
  JunctionVisitor<IndexGraphStarter> visitor(starter, delegate, 40, progress);

  std::optional<Cost> complete;
  ska::bytell_hash_map<Segment, Cost> best;
  std::priority_queue<Visit, std::vector<Visit>, std::greater<>> queue;
  best[start] = {};
  queue.push({{}, start, {}});
  IndexGraphStarter::EdgeListT edges;
  while (!queue.empty())
  {
    if (delegate.IsCancelled())
      return RouterResultCode::Cancelled;
    auto const [estimate, segment, weight] = queue.top();
    queue.pop();
    if (complete && *complete <= estimate)
      return RouterResultCode::NoError;
    if (estimate != best.at(segment))
      continue;
    if (segment == finish)
    {
      path = PathTo(finish, start, parents);
      return RouterResultCode::NoError;
    }
    visitor(segment, finish);

    // Pure fake start/projection edges precede the first partial road segment. After that,
    // a transition can drop avoidance flags but cannot introduce or re-enter one.
    Segment real = segment;
    auto const flags = starter.ConvertToReal(real) ? starter.GetRoutingOptions(real).GetOptions() & avoid.GetOptions()
                                                   : avoid.GetOptions();
    if (segment.IsRealSegment() && flags == 0 &&
        (starter.GetRoutingOptions(parents.at(segment)).GetOptions() & avoid.GetOptions()))
    {
      // The queue has reached a cheapest exit. Let the ordinary bidirectional junction router
      // finish a long trip. If the suffix needs extra access privileges or conflicts with the
      // prefix, the segment search below still considers other continuations.
      SCOPE_GUARD(restoreParents, [&] { starter.SetAStarParents(true, parents); });
      std::vector<Segment> suffix;
      starter.GetGraph().SetMode(WorldGraphMode::Joints);
      auto const code = CalculateSubrouteJointsMode(starter, segment, delegate, progress, suffix);
      starter.GetGraph().SetMode(WorldGraphMode::NoLeaps);
      if (code == RouterResultCode::Cancelled)
        return code;
      if (code == RouterResultCode::NoError)
      {
        auto prefix = PathTo(segment, start, parents);
        if (auto seconds = PublicSuffixCost(starter, prefix, suffix, weight, avoid, delegate))
        {
          Cost cost{weight.GetAccessPenalty(), std::get<1>(estimate), *seconds};
          if (!complete || cost < *complete)
          {
            complete = cost;
            prefix.insert(prefix.end(), std::next(suffix.begin()), suffix.end());
            path = std::move(prefix);
          }
          continue;
        }
      }
    }
    starter.GetEdgesList({segment, weight}, true /* isOutgoing */, true /* useAccessConditional */, edges, flags == 0);
    for (auto const & edge : edges)
    {
      auto const & next = edge.GetTarget();
      auto const nextFlags = starter.GetRoutingOptions(next).GetOptions() & avoid.GetOptions();
      if (nextFlags & ~flags)
        continue;

      auto const nextWeight = weight + edge.GetWeight();
      double meters = std::get<1>(estimate);
      if (nextFlags)
        meters += ms::DistanceOnEarth(starter.GetPoint(next, false), starter.GetPoint(next, true));
      Cost cost{nextWeight.GetAccessPenalty(), meters,
                nextWeight.GetWeight() + starter.HeuristicCostEstimate(next, finish).GetWeight()};
      auto [it, inserted] = best.emplace(next, cost);
      if (!inserted && it->second <= cost)
        continue;
      it->second = cost;
      parents[next] = segment;
      queue.push({cost, next, nextWeight});
    }
  }
  return complete ? RouterResultCode::NoError : RouterResultCode::RouteNotFound;
}
}  // namespace routing
