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
  {
    Segment from = prefix[i - 1], to = prefix[i];
    starter.ConvertToReal(from);
    starter.ConvertToReal(to);
    parents.emplace(to, from);
  }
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
    if (next == suffix.front().GetReversed() || it == edges.end() || it->GetWeight().GetAccessPenalty() ||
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
    // A parking spur that must be retraced is not a through exit.
    std::optional<Segment> m_reverseExit;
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

  // Restrictions refer to real ways, including the first partially traversed segment of
  // a via-way restriction. Keep its directed road identity in the search tree and restore
  // the partial geometry when producing the route.
  std::map<Segment, Segment> startParts;
  auto const routeSegment = [&](Segment const & key)
  {
    auto const it = startParts.find(key);
    return it == startParts.end() ? key : it->second;
  };
  auto const pathTo = [&](Segment key)
  {
    std::vector<Segment> result;
    for (; key != start; key = parents.at(key))
      result.push_back(routeSegment(key));
    result.push_back(start);
    std::reverse(result.begin(), result.end());
    return result;
  };

  std::optional<Cost> complete;
  ska::bytell_hash_map<Segment, Cost> best;
  std::priority_queue<Visit, std::vector<Visit>, std::greater<>> queue;
  best[start] = {};
  queue.push({{}, start, {}, std::nullopt});
  IndexGraphStarter::EdgeListT edges;
  while (!queue.empty())
  {
    if (delegate.IsCancelled())
      return RouterResultCode::Cancelled;
    auto const [estimate, key, weight, reverseExit] = queue.top();
    queue.pop();
    if (complete && *complete <= estimate)
      return RouterResultCode::NoError;
    if (estimate != best.at(key))
      continue;
    auto const segment = routeSegment(key);
    if (segment == finish)
    {
      path = pathTo(finish);
      return RouterResultCode::NoError;
    }
    visitor(segment, finish);

    // Pure fake start/projection edges precede the first partial road segment. After that,
    // a transition can drop avoidance flags but cannot introduce or re-enter one.
    Segment real = segment;
    bool const onRoad = starter.ConvertToReal(real);
    auto const flags = onRoad ? starter.GetRoutingOptions(real).GetOptions() & avoid.GetOptions() : avoid.GetOptions();
    if (segment.IsRealSegment() && flags == 0 &&
        (starter.GetRoutingOptions(parents.at(key)).GetOptions() & avoid.GetOptions()))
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
        auto prefix = pathTo(key);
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
      if ((nextFlags & ~flags) || (reverseExit && next == *reverseExit))
        continue;

      auto const nextWeight = weight + edge.GetWeight();
      double meters = std::get<1>(estimate);
      if (nextFlags)
        meters += ms::DistanceOnEarth(starter.GetPoint(next, false), starter.GetPoint(next, true));
      Cost cost{nextWeight.GetAccessPenalty(), meters,
                nextWeight.GetWeight() + starter.HeuristicCostEstimate(next, finish).GetWeight()};
      Segment nextKey = next;
      if (!onRoad && starter.ConvertToReal(nextKey))
        startParts.emplace(nextKey, next);
      auto [it, inserted] = best.emplace(nextKey, cost);
      if (!inserted && it->second <= cost)
        continue;
      it->second = cost;
      parents[nextKey] = key;
      auto exit = reverseExit;
      if (onRoad && flags && !nextFlags && next.IsRealSegment())
        exit = next.GetReversed();
      queue.push({cost, nextKey, nextWeight, exit});
    }
  }
  return complete ? RouterResultCode::NoError : RouterResultCode::RouteNotFound;
}
}  // namespace routing
