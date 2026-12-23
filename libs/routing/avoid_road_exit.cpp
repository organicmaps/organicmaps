#include "routing/index_router.hpp"

#include "routing/index_graph_starter.hpp"
#include "routing/junction_visitor.hpp"
#include "routing/router_delegate.hpp"

#include "geometry/distance_on_sphere.hpp"

#include "base/scope_guard.hpp"

#include <algorithm>
#include <limits>
#include <queue>
#include <utility>

namespace routing
{
namespace
{
using Parents = IndexGraphStarter::Parents<Segment>;

// Check the join with the incoming turns and arrival time, retaining access penalties for exit selection.
std::optional<RouteWeight> SuffixWeight(IndexGraphStarter & starter, std::vector<Segment> const & prefix,
                                        std::vector<Segment> const & suffix, Segment const & reverseExit,
                                        RouteWeight weight, RouterDelegate const & delegate)
{
  ASSERT(!suffix.empty(), ());
  ASSERT_EQUAL(prefix.back(), suffix.front(), ());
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
    if (i % 128 == 0 && delegate.IsCancelled())
      return {};
    auto const & next = suffix[i];
    starter.GetOutgoingEdgesList({suffix[i - 1], weight}, edges);
    auto const it = std::ranges::find(edges, next, &SegmentEdge::GetTarget);
    if (next == reverseExit || it == edges.end() || !parents.emplace(next, suffix[i - 1]).second)
      return {};
    weight += it->GetWeight();
  }
  return weight;
}

}  // namespace

RouterResultCode IndexRouter::FindRouteFromAvoidedRoad(IndexGraphStarter & starter, RouterDelegate const & delegate,
                                                       std::shared_ptr<AStarProgress> const & progress,
                                                       std::vector<Segment> & path)
{
  // Use public exits, then rank routes by avoided distance and the ordinary integrated cost.
  // Access costs at the destination belong to the onward route and do not disqualify an exit.
  using Cost = std::pair<double, double>;
  struct Visit
  {
    Cost m_estimate;
    Segment m_segment;
    RouteWeight m_weight;
    // A parking spur that must be retraced is not a through exit.
    std::optional<Segment> m_reverseExit;
    bool m_retrySuffix;
    bool operator>(Visit const & other) const { return m_estimate > other.m_estimate; }
  };

  auto const avoid = m_routingOptions;
  auto const start = starter.GetStartSegment();
  auto const finish = starter.GetFinishSegment();
  starter.GetGraph().SetMode(WorldGraphMode::NoLeaps);
  Parents parents;
  starter.SetAStarParents(true, parents);
  SCOPE_GUARD(dropParents, [&] { starter.DropAStarParents(); });
  JunctionVisitor<IndexGraphStarter> visitor(starter, delegate, kVisitPeriod);
  // Bound full route calculations for one GPS fix, even when every candidate has a blocked continuation.
  size_t constexpr kMaxSuffixBuilds = 3;
  size_t suffixBuilds = 0;
  // Bound graph work per GPS fix even on a connected avoided network with no usable exit.
  size_t constexpr kMaxLocalExpansions = 4096;
  size_t expansionsLeft = kMaxLocalExpansions;
  double maxAvoidedMeters = std::numeric_limits<double>::max();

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
  queue.push({{}, start, {}, std::nullopt, false});
  IndexGraphStarter::EdgeListT edges;
  while (!queue.empty())
  {
    if (delegate.IsCancelled())
      return RouterResultCode::Cancelled;
    auto const [estimate, key, weight, reverseExit, retrySuffix] = queue.top();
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
    if (expansionsLeft == 0 || estimate.first > maxAvoidedMeters)
      break;
    --expansionsLeft;
    visitor(segment, finish);

    // Pure fake start/projection edges precede the first partial road segment. After that,
    // a transition can drop avoidance flags but cannot introduce or re-enter one.
    Segment real = segment;
    bool const onRoad = starter.ConvertToReal(real);
    auto const flags = onRoad ? starter.GetRoutingOptions(real).GetOptions() & avoid.GetOptions() : avoid.GetOptions();
    starter.GetEdgesList({segment, weight}, true /* isOutgoing */, true /* useAccessConditional */, flags == 0, edges);
    bool tryAfterTurn = false;
    if (reverseExit && segment.IsRealSegment())
    {
      // Search a short continuation locally when a restriction spans the exit. Never expand
      // an unbounded segment search across the allowed road network for a distant destination.
      auto const exit = reverseExit->GetReversed();
      double const toFinish = ms::DistanceOnEarth(starter.GetPoint(segment, true), starter.GetPoint(finish, true));
      // A nearby finish can still require a detour beyond the local search budget.
      if ((segment == exit || retrySuffix) && suffixBuilds < kMaxSuffixBuilds &&
          std::ranges::any_of(edges, [&](auto const & edge) { return edge.GetTarget() != *reverseExit; }))
      {
        if (++suffixBuilds == kMaxSuffixBuilds)
        {
          // A nearby exit may still reach the finish locally. Give it the usual local search
          // range, without following the whole avoided network after the final full build.
          maxAvoidedMeters = estimate.first + kAdjustRangeM;
        }
        auto suffixStarter = starter.WithStartAtFront(segment);
        std::vector<Segment> suffix;
        progress->AppendSubProgress(AStarSubProgress(1.0 / kMaxSuffixBuilds));
        SCOPE_GUARD(finishAttempt, [&] { progress->PushAndDropLastSubProgress(); });
        SCOPE_GUARD(restoreParents, [&] { starter.SetAStarParents(true, parents); });
        auto const code = CalculateSubroute(delegate, progress, suffixStarter, suffix);
        starter.GetGraph().SetMode(WorldGraphMode::NoLeaps);
        if (code == RouterResultCode::Cancelled)
          return code;
        if (code == RouterResultCode::NoError)
        {
          ASSERT_EQUAL(suffix.front(), suffixStarter.GetStartSegment(), ());
          suffix.front() = segment;
          auto prefix = pathTo(key);
          if (auto total = SuffixWeight(starter, prefix, suffix, *reverseExit, weight, delegate))
          {
            Cost cost{estimate.first, total->GetIntegratedWeight()};
            if (!complete || cost < *complete)
            {
              complete = cost;
              prefix.insert(prefix.end(), std::next(suffix.begin()), suffix.end());
              path = std::move(prefix);
            }
            continue;
          }
          // Let the local graph make the legal turn before handing back to the normal router.
          tryAfterTurn = true;
        }
      }
      // Allow the first legal turn before limiting local exploration, even for long mapped ways.
      if (segment != exit && !tryAfterTurn && toFinish > kAdjustRangeM &&
          ms::DistanceOnEarth(starter.GetPoint(exit, true), starter.GetPoint(segment, false)) > kAdjustRangeM)
        continue;
    }
    for (auto const & edge : edges)
    {
      auto const & next = edge.GetTarget();
      auto const nextFlags = starter.GetRoutingOptions(next).GetOptions() & avoid.GetOptions();
      if ((nextFlags & ~flags) || (reverseExit && next == *reverseExit))
        continue;

      auto exit = reverseExit;
      if (onRoad && flags && !nextFlags && next.IsRealSegment())
      {
        auto & graph = starter.GetGraph();
        if (!graph.GetIndexGraph(real.GetMwmId()).HasPublicAccess(real.GetRoadPoint(true), weight) ||
            !graph.GetIndexGraph(next.GetMwmId()).HasPublicAccess(next.GetFeatureId(), weight))
          continue;
        exit = next.GetReversed();
      }
      auto const nextWeight = weight + edge.GetWeight();
      double meters = estimate.first;
      if (nextFlags)
        meters += ms::DistanceOnEarth(starter.GetPoint(next, false), starter.GetPoint(next, true));
      Cost cost{meters, nextWeight.GetIntegratedWeight() + starter.HeuristicCostEstimate(next, finish).GetWeight()};
      Segment nextKey = next;
      if (!onRoad && starter.ConvertToReal(nextKey))
        startParts.emplace(nextKey, next);
      auto [it, inserted] = best.emplace(nextKey, cost);
      if (!inserted && it->second <= cost)
        continue;
      it->second = cost;
      parents[nextKey] = key;
      queue.push({cost, nextKey, nextWeight, exit, tryAfterTurn});
    }
  }
  return complete ? RouterResultCode::NoError : RouterResultCode::RouteNotFound;
}
}  // namespace routing
